#!/usr/bin/env python3
"""func_order.py -- the order of the functions in the 3DS program (tools/func_order.txt).

An Old 3DS has 16 KB of instruction cache and a frame runs some ten times as much code. This finds which functions
run in a frame and in what order, and lays those that follow each other side by side. Makefile.3ds hands the list to
the linker; no code changes. Make it again last, over the merged state:

    tools/func_order.py --work DIR trace     builds DIR/trace/turok.3dsx, which walks the places by itself, keeps every
                                             basic block of two frames at each and writes sdmc:/3ds/turok/fotrace_*.log
                                             (tools/func_order_3ds.c); run it on a console, copy the files to DIR/traces
    tools/func_order.py --work DIR list      the list, from those files, and what a model of the cache says of it: chains
                                             of functions that follow each other, then improved step by step on the model
    tools/func_order.py --work DIR ab        three programs that measure it at standing places: DIR/oA without the list,
                                             DIR/oB with it, DIR/oC with the same functions in a random order
    tools/func_order.py check MAP            how much of the list the program of this linker map holds

--romfs DIR (trace, ab): what goes into the programs' RomFS, the ROM first of all. --smdh FILE: their icon.
"""
import argparse
import bisect
import collections
import ctypes
import glob
import os
import random
import re
import shlex
import shutil
import subprocess
import sys
import time
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = ROOT + '/tools/func_order.txt'
DKP = os.environ.get('DEVKITPRO', '/opt/devkitpro')
DKA = os.environ.get('DEVKITARM', DKP + '/devkitARM') + '/bin/arm-none-eabi-'
HOOKS = ['turokConfigLoad', 'turokConfigSave', 'ndspSetOutputMode', 'turok_perf_line', 'turokGfxRun', 'turokGfxEndFrame',
         'turokGfxStartFrame', 'CScene__Construct', 'turokQaFrame']
WRAPPED = {'trace': HOOKS + ['turokAudioManagerBuild'], 'bench': HOOKS + ['turok_perf_wait_begin', 'turok_perf_wait_end']}


# ---- the programs ---------------------------------------------------------------------------------------------
def make(a, build, *args, dry=False):
    cmd = ['make', '-f', 'Makefile.3ds', '-j%d' % a.jobs, 'BUILD=' + build, 'TUROK_DEV=1', *args]
    env = dict(os.environ, DEVKITPRO=DKP, DEVKITARM=os.path.dirname(os.path.dirname(DKA)))
    if dry:
        return subprocess.run(cmd + ['-n'], cwd=ROOT, env=env, check=True, capture_output=True, text=True).stdout
    os.makedirs(build, exist_ok=True)
    with open(build + '/build.log', 'a') as log:
        if subprocess.run(cmd, cwd=ROOT, env=env, stdout=log, stderr=log).returncode:
            sys.exit('func_order: the build failed, see %s/build.log' % build)


def program(a, build, out, tag, trace=False, order=None):
    """Links tools/func_order_3ds.c into the build in `build` and packs it as out/turok.3dsx."""
    kind, hook = 'trace' if trace else 'bench', '%s/func_order_3ds_%s.o' % (build, tag)
    os.makedirs(build, exist_ok=True)
    os.makedirs(out, exist_ok=True)
    # the game's own flags for a file of the engine
    line = make(a, '/nonexistent', '/nonexistent/obj/src/PR/tengine/qa_dev.c.o', dry=True).strip().split('\n')[-1]
    cc = shlex.split(line)[:-4] + ['-DFO_TAG="%s"' % tag] + ['-DFO_TRACE'] * trace + ['-c', ROOT + '/tools/func_order_3ds.c', '-o', hook]
    subprocess.run(cc, cwd=ROOT, check=True)
    for f in ('turok.elf', 'turok.map'):                # the hooks are no prerequisite of the program
        if os.path.exists(build + '/' + f):
            os.remove(build + '/' + f)
    ld = DKA + 'g++ ' + ' '.join('-Wl,--wrap=' + w for w in WRAPPED[kind]) + ' ' + hook
    make(a, build, 'LD=' + ld, *(['VERIFY_CFLAGS=-fsanitize-coverage=trace-pc'] * trace), 'FUNC_ORDER=' + (order or ''), build + '/turok.elf')
    for f in ('turok.elf', 'turok.map'):
        if out != build:
            subprocess.run(['cp', build + '/' + f, out + '/' + f], check=True)
    subprocess.run([DKP + '/tools/bin/3dsxtool', out + '/turok.elf', out + '/turok.3dsx', '--romfs=' + os.path.abspath(a.romfs)]
                   + (['--smdh=' + a.smdh] if a.smdh else []), check=True)
    print('func_order: %s/turok.3dsx' % out, flush=True)


# ---- the traces -----------------------------------------------------------------------------------------------
def sections(mapfile):
    """[(address, size, name)] of the code in a linker map: name of .text.<name>, or library:member for a plain .text."""
    t = open(mapfile, errors='replace').read()
    out = set()
    for m in re.finditer(r'^ \.text(\.\S+)?\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) (\S+)$', t[t.index('Linker script and memory map'):], re.M):
        lib = re.search(r'([^/]+\.a)\((.+)\)$', m[4])
        name = m[1][1:] if m[1] else lib and '%s:%s' % (lib[1], lib[2])
        if name and int(m[2], 16) and int(m[3], 16):
            out.add((int(m[2], 16), int(m[3], 16), name))
    return sorted(out)


def is_hook(name):
    """a function of tools/func_order_3ds.c"""
    return name.startswith(('__sanitizer_cov', 'fo_')) or name.startswith('__wrap_') and name[7:] in WRAPPED['trace'] + WRAPPED['bench']


class Program:
    """The traced program: turns an address of the trace into the pieces of code that run from there to the next one."""
    def __init__(self, elf, mapfile):
        self.secs = sections(mapfile)
        self.at = [s[0] for s in self.secs]
        self.ins, self.sym, calls, prev = {}, {}, [], None
        p = subprocess.Popen([DKA + 'objdump', '-d', '--no-show-raw-insn', '-j', '.text', elf], stdout=subprocess.PIPE, text=True)
        for l in p.stdout:
            m = re.match(r'\s*([0-9a-f]+):\t(\S+)\s*(.*)', l)
            if m:
                a = int(m[1], 16)
                self.ins[a] = (m[2], m[3])
                if m[2] == 'bl' and m[3].endswith('<__sanitizer_cov_trace_pc>'):
                    calls.append(a)
                continue
            m = re.match(r'([0-9a-f]+) <(.*)>:', l)
            if m:
                a = int(m[1], 16)
                self.sym[a] = 0
                if prev is not None:
                    self.sym[prev] = a - prev
                prev = a
        if p.wait() or not calls:
            sys.exit('func_order: %s is no traced program' % elf)
        self.calls, self.marked = calls, {self.section(a) for a in calls}
        self.names, self.num, self.size = [], {}, []
        self.elf, self.piece, self.known = elf, {}, {}

    def section(self, a):
        i = bisect.bisect_right(self.at, a) - 1
        return i if i >= 0 and a < self.at[i] + self.secs[i][1] else -1

    def place(self, sec, a):
        """(number of the function, the address's offset in it without the calls the instrument put there)"""
        base, size, name = self.secs[sec]
        k = self.num.get(name)
        if k is None:
            k = self.num[name] = len(self.names)
            self.names.append(name)
            self.size.append(size - 4 * (bisect.bisect_left(self.calls, base + size) - bisect.bisect_left(self.calls, base)))
        return k, a - base - 4 * (bisect.bisect_left(self.calls, a) - bisect.bisect_left(self.calls, base))

    def pieces(self, pc):
        sec, out, start = self.section(pc), [], pc
        if sec < 0:
            return out
        a, end = pc, self.secs[sec][0] + self.secs[sec][1]
        def own(to):
            if to > start:
                k, o = self.place(sec, start)
                out.append((k, o, self.place(sec, to)[1]))
        while a < end and a in self.ins:
            op, arg = self.ins[a]
            m = re.match(r'([0-9a-f]+) <', arg)
            if m and op in ('bl', 'blx', 'b'):
                to = int(m[1], 16)
                if op == 'bl' and arg.endswith('<__sanitizer_cov_trace_pc>'):
                    break
                t = self.section(to)
                if t >= 0 and t != sec and t not in self.marked and not is_hook(self.secs[t][2]):     # a library's: not in the trace
                    own(a + 4)
                    start = a + 4
                    k, o = self.place(t, to)
                    out.append((k, o, min(o + max(self.sym.get(to, 0), 4), self.secs[t][1])))
            a += 4
            if op in ('b', 'bx', 'udf') or (op in ('pop', 'ldm', 'ldmfd', 'ldr') and re.search(r'\bpc\b', arg.split('[')[0])):
                break
        own(a)
        return out


def read_trace(prog, path):
    """(main, audio): each a list of the pieces that ran, in order; -1 - n where the frame's part n begins."""
    raw = open(path, 'rb').read()
    head, body = raw.split(b'\n', 1)
    h = dict(x.split('=') for x in head.decode().split()[1:])
    assert head.startswith(b'FOTRACE1'), path
    pcs = np.frombuffer(zlib.decompress(body), '<u4')
    n = int(h['main'])
    assert len(pcs) == n + int(h['audio']), path
    anchor = subprocess.run([DKA + 'nm', prog.elf], check=True, capture_output=True, text=True).stdout
    shift = int(re.search(r'^([0-9a-f]+) T __sanitizer_cov_trace_pc$', anchor, re.M)[1], 16) - int(h['anchor'], 16)
    out = []
    for part in (pcs[:n], pcs[n:]):
        uniq, inv = np.unique(part, return_inverse=True)
        lists = []
        for pc in uniq.tolist():
            if pc >= 0xF0000000:
                lists.append([-1 - (pc & 15)])
                continue
            l = prog.known.get(pc)
            if l is None:
                l = []
                for p in prog.pieces(pc + shift):
                    k = prog.piece.get(p)
                    if k is None:
                        k = prog.piece[p] = len(prog.piece)
                    l.append(k)
                prog.known[pc] = l
            lists.append(l)
        flat = np.array([k for l in lists for k in l], np.int32)
        ln = np.array([len(l) for l in lists], np.int64)
        first = np.cumsum(ln) - ln
        cnt = ln[inv]
        idx = np.repeat(first[inv] - (np.cumsum(cnt) - cnt), cnt) + np.arange(cnt.sum())
        out.append(flat[idx])
    return out


# ---- the order ------------------------------------------------------------------------------------------------
START = 0xb0                # the start code lies before them
MODEL = r"""
/* the ARM11's instruction cache: 16 KB, 4 ways, lines of 32 bytes, random replacement */
long sim(const int *ev, long n, const int *fn, const int *a, const int *b, const int *base)
{
    int tag[128][4]; long i, miss = 0; int l, e, s, w, last = -1; unsigned r = 2463534242u;
    for (s = 0; s < 128; s++) for (w = 0; w < 4; w++) tag[s][w] = -1;
    for (i = 0; i < n; i++) {
        const int p = ev[i]; if (p < 0) continue;
        l = (base[fn[p]] + a[p]) >> 5; e = (base[fn[p]] + b[p] - 1) >> 5;
        for (; l <= e; l++) {
            int *t = tag[l & 127];
            if (l == last || t[0] == l || t[1] == l || t[2] == l || t[3] == l) continue;
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            t[r & 3] = l; miss++;
        }
        last = e;
    }
    return miss;
}
/* leaves out what hits wherever the functions lie: a piece that ran less than 2 KB of code ago */
long thin(const int *ev, long n, const int *a, const int *b, long *seen, int *out)
{
    long i, m = 0, at = 1 << 20;
    for (i = 0; i < n; i++) {
        const int p = ev[i]; if (p < 0) continue;
        if (at - seen[p] > 2048) out[m++] = p;
        seen[p] = at; at += b[p] - a[p];
    }
    return m;
}
static void lay(const int *o, int m, const int *size, int *base)
{
    int i, at = START;
    for (i = 0; i < m; i++) { base[o[i]] = at; at += (size[o[i]] + 3) & ~3; }
}
/* `tries` times: takes a few neighbours out of the order o and puts them, perhaps turned round, somewhere else, most often
 * near by; keeps it when the misses do not grow. t is room for another order. */
long climb(const int *ev, long n, const int *fn, const int *a, const int *b, int *base, const int *size, int *o, int *t, int m, int tries, unsigned r)
{
    long best, s; int i, j, q;
#define RND() (r ^= r << 13, r ^= r >> 17, r ^= r << 5, r)
    lay(o, m, size, base); best = sim(ev, n, fn, a, b, base);
    while (tries-- > 0) {
        const int len = 1 + (RND() % 4 ? RND() % 3 : RND() % 24), x = RND() % (m - len), turn = RND() & 1;
        int y = RND() % 3 ? x + (int) (RND() % 61) - 30 : (int) (RND() % (m - len + 1));
        if (y < 0) y = 0;
        if (y > m - len) y = m - len;
        for (i = q = 0; q < m; ) {
            if (i == x) i += len;
            if (q == y) for (j = 0; j < len; j++) t[q++] = o[turn ? x + len - 1 - j : x + j];
            else t[q++] = o[i++];
        }
        lay(t, m, size, base); s = sim(ev, n, fn, a, b, base);
        if (s <= best) { best = s; for (i = 0; i < m; i++) o[i] = t[i]; }
    }
    return best;
}
"""


def P(x):
    return x.ctypes.data_as(ctypes.c_void_p)


class Model:
    def __init__(self, prog, work):
        c, so = work + '/model.c', work + '/model.so'
        open(c, 'w').write(MODEL.replace('START', str(START)))
        subprocess.run(['cc', '-O3', '-shared', '-fPIC', '-o', so, c], check=True)
        self.lib = ctypes.CDLL(so)
        self.lib.sim.restype = self.lib.thin.restype = self.lib.climb.restype = ctypes.c_long
        p = np.array(sorted(prog.piece, key=prog.piece.get), np.int32)
        self.fn, self.a, self.b = (p[:, i].copy() for i in range(3))
        self.size = np.array(prog.size, np.int64)

    def misses(self, traces, base):
        base = np.asarray(base, np.int32)
        return [self.lib.sim(P(t), ctypes.c_long(len(t)), P(self.fn), P(self.a), P(self.b), P(base)) for t in traces]

    def laid(self, order):
        """The functions' addresses when they lie in this order; those that are not in it come behind, in no order."""
        order = list(order)
        rest = sorted(set(range(len(self.size))) - set(order))
        base, at = np.zeros(len(self.size), np.int64), START
        for k in order + rest:
            base[k] = at
            at += (self.size[k] + 3) & ~3
        return base

    def improve(self, order, traces, minutes):
        """The order changed step by step for fewer misses, for that long."""
        ev = np.concatenate(traces).astype(np.int32)
        thin, seen = np.empty_like(ev), np.zeros(len(self.fn), np.int64)
        n = self.lib.thin(P(ev), ctypes.c_long(len(ev)), P(self.a), P(self.b), P(seen), P(thin))
        o, size, base, end, seed = np.array(order, np.int32), self.size.astype(np.int32), self.laid(order).astype(np.int32), time.time() + 60 * minutes, 1
        while time.time() < end and len(o) > 60:
            seed = (seed * 1103515245 + 12345) & 0x7fffffff
            self.lib.climb(P(thin), ctypes.c_long(n), P(self.fn), P(self.a), P(self.b), P(base), P(size), P(o), P(np.empty_like(o)), len(o), 100, seed | 1)
        return o.tolist()


def follow(traces, fn, parts):
    """Per part of the frame: how often each function is entered or returned to, and how often two follow each other."""
    ent, adj = [collections.Counter() for _ in range(parts)], [collections.Counter() for _ in range(parts)]
    for t in traces:
        marks = [0] + (np.flatnonzero(t < 0)).tolist() + [len(t)]
        for x, y in zip(marks, marks[1:]):
            part = min(-1 - int(t[x]), parts - 1) if x < len(t) and t[x] < 0 else 0
            f = fn[t[x + 1 if len(t) and t[x] < 0 else x:y]]
            if not len(f):
                continue
            f = f[np.concatenate(([True], f[1:] != f[:-1]))].astype(np.int64)
            for k, n in zip(*np.unique(f, return_counts=True)):
                ent[part][int(k)] += int(n)
            pair = np.minimum(f[1:], f[:-1]) << 32 | np.maximum(f[1:], f[:-1])
            for k, n in zip(*np.unique(pair, return_counts=True)):
                adj[part][int(k) >> 32, int(k) & 0xffffffff] += int(n)
    return ent, adj


def chains(names, weight, size):
    """Pettis and Hansen, 1990: the pairs that follow each other most are joined to chains, each joint of the four possible
    ways that bring the pair closest; the chains with the most traffic for their size come first."""
    chain, of = {n: [n] for n in names}, {n: n for n in names}
    for (a, b), _ in sorted(weight.items(), key=lambda t: (-t[1], t[0])):
        if a not in of or b not in of or of[a] == of[b]:
            continue
        x, y = chain[of[a]], chain[of[b]]
        z = min(((p, q) for p in (x, x[::-1]) for q in (y, y[::-1])), key=lambda pq: len(pq[0]) - pq[0].index(a) + pq[1].index(b))
        ka, kb = of[a], of[b]
        chain[ka] = z[0] + z[1]
        del chain[kb]
        for n in chain[ka]:
            of[n] = ka
    traffic = {k: 0 for k in chain}
    for (a, b), n in weight.items():
        if a in of and b in of and of[a] == of[b]:
            traffic[of[a]] += n
    return [chain[k] for k in sorted(chain, key=lambda k: (-traffic[k] / sum(int(size[n]) for n in chain[k]), chain[k][0]))]


def arrange(traces, model, parts, least):
    ent, adj = follow(traces, model.fn, parts)
    out, seen = [], set()
    for p in range(parts):
        mine = sorted(f for f, n in ent[p].items() if f not in seen and n == max(e[f] for e in ent) and sum(e[f] for e in ent) >= least)
        for c in chains(mine, adj[p], model.size):
            out += c
            seen.update(c)
    return out


def read_list(path):
    """[main thread's names, audio thread's names]"""
    out = [[]]
    for l in open(path).read().split('\n'):
        if l.startswith('# audio'):
            out.append([])
        elif l and l[0] != '#':
            out[-1].append(l)
    return out


def write_list(path, groups, why):
    with open(path, 'w') as f:
        f.write('# The functions of a frame, in the order in which the 3DS program holds them. %s\n' % why)
        for title, names in zip(('# main thread', '# audio thread'), groups):
            f.write(title + '\n' + ''.join(n + '\n' for n in names))


def make_list(a):
    files = sorted(glob.glob(a.work + '/traces/fotrace_*.log'))
    if not files:
        sys.exit('func_order: no %s/traces/fotrace_*.log' % a.work)
    prog = Program(a.work + '/trace/turok.elf', a.work + '/trace/turok.map')
    main, audio = zip(*(read_trace(prog, f) for f in files))
    model = Model(prog, a.work)
    first = arrange(main, model, 4, a.least)
    second = [f for f in arrange(audio, model, 1, a.least) if f not in set(first)]
    chained = first
    first, second = model.improve(first, main, a.minutes), model.improve(second, audio, a.minutes / 10)
    address = {n: x for x, _, n in prog.secs}
    linked = sorted(range(len(prog.names)), key=lambda k: address[prog.names[k]])
    old = np.array([address[n] - 0x100000 for n in prog.names])
    shuffled = chained[:]
    random.Random(1).shuffle(shuffled)
    places = [re.search(r'_(\d+)\.log', f)[1] for f in files]
    print('func_order: %d functions, %d KB on the main thread; %d, %d KB on the audio thread alone' % (
        len(first), sum(prog.size[k] for k in first) >> 10, len(second), sum(prog.size[k] for k in second) >> 10))
    print('misses of the instruction cache, by the model   ' + ' '.join('%7s' % p for p in places) + '      sum')
    for title, base in (('as the linker lays them', old), ('the same, packed', model.laid(linked)), ('in a random order', model.laid(shuffled)), ('chained', model.laid(chained)), ('in the list\'s order', model.laid(first))):
        m = model.misses(main, base)
        print('  %-44s  ' % title + ' '.join('%7d' % x for x in m) + ' %8d' % sum(m))
    write_list(a.list, [[prog.names[k] for k in g] for g in (first, second)], 'Made by tools/func_order.py: do not edit.')
    print('func_order: -> ' + a.list)


def plain(name):
    """gcc's own copies of a function (.isra.0, .part.1, .constprop.2) come and go with every change of code."""
    return re.sub(r'\.(isra|part|constprop|cold|lto_priv)(\.\d+)*', '', name)


def check(a):
    """How much of the list is in the program, and whether it lies in one piece at the program's start."""
    names = [n for g in read_list(a.list) for n in g]
    where = {}
    for x, size, n in sections(a.map):
        where.setdefault(n, (x, size))
    there = [where[n] for n in names if n in where]
    gone = [n for n in names if n not in where]
    lost = sorted({plain(n) for n in gone} - {plain(n) for n in where})
    if not there:
        print('func_order: WARNING: no function of %s is in the program' % a.list)
        return 1
    span = max(x + s for x, s in there) - min(x for x, _ in there)
    print('func_order: %d of %d listed functions placed, %d KB in one piece of %d KB; %d gone from the program%s' % (
        len(there), len(names), sum(s for _, s in there) >> 10, span >> 10, len(lost), ': ' + ' '.join(lost[:8]) if lost else ''))
    if len(gone) * 20 > len(names):
        print('func_order: WARNING: more than one in twenty listed functions is not placed; make the list again (tools/func_order.py)')
        return 1
    return 0


def ab(a):
    build, shuffled = a.work + '/ab', a.work + '/random_order.txt'
    groups = read_list(a.list)
    for g in groups:
        random.Random(1).shuffle(g)
    write_list(shuffled, groups, 'In a random order, to measure against.')
    for tag, order in (('oA', None), ('oB', os.path.abspath(a.list)), ('oC', shuffled)):
        if os.path.exists(build + '/func_order.ld'):
            os.remove(build + '/func_order.ld')
        program(a, build, a.work + '/' + tag, tag, order=order)


def main():
    global np
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--work')
    ap.add_argument('--romfs')
    ap.add_argument('--smdh')
    ap.add_argument('--list', default=LIST)
    ap.add_argument('--least', type=int, default=9, help='entries in all the traces together, to be in the list')
    ap.add_argument('--minutes', type=float, default=10, help='how long the list is improved on the model')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('what', choices=['trace', 'list', 'ab', 'check'])
    ap.add_argument('map', nargs='?')
    a = ap.parse_args()
    if a.what == 'check':
        sys.exit(check(a))
    if not a.work:
        ap.error('--work DIR')
    a.work = os.path.abspath(a.work)
    if a.what == 'list':
        import numpy as np
        make_list(a)
        return
    if not a.romfs:
        ap.error('--romfs DIR')
    # the Makefile knows no header's users, so what an earlier state left behind is no good
    shutil.rmtree(a.work + '/' + a.what + '/obj', ignore_errors=True)
    if a.what == 'trace':
        program(a, a.work + '/trace', a.work + '/trace', 'trace', trace=True)
    else:
        ab(a)


if __name__ == '__main__':
    main()
