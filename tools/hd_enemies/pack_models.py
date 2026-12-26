#!/usr/bin/env python3
"""Pack built looks into new_models.pak (port/include/turok_models.h).

usage: pack_models.py <pc|3ds> <out.pak> <look> [look ...]      (build_actor.py and looks.py made them)
PC: both levels are `pc`. 3DS: `close` and `mid`, which share the close level's textures (only `close` for the player). Textures are ETC1 with mips (tex3ds), cached."""
import hashlib, json, os, struct, subprocess, sys, tempfile, threading, zlib
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'hd')]
import pica_etc1, rom_actor

DATA = os.environ.get('HD_ENEMIES_DATA', os.path.expanduser('~/.cache/turok_models'))
TEX3DS = os.environ.get('TEX3DS', '/opt/devkitpro/tools/bin/tex3ds')
NODES, PALETTE, GROUPS = 64, 19, 6


def split_by_bones(f, a, b, w, at):
    """The triangles in runs that each touch at most PALETTE bones, limb by limb: lists of triangle numbers."""
    sets = [frozenset(at[int(x)] for v in t for x in ((a[v], b[v]) if w[v] else (a[v],))) for t in f]
    order = sorted(range(len(f)), key=lambda t: (min(sets[t]), max(sets[t])))
    out, left = [], order
    while left:
        have, run, rest = set(), [], []
        for t in left:
            if len(have | sets[t]) <= PALETTE:
                have |= sets[t]
                run.append(t)
            else:
                rest.append(t)
        out.append(run)
        left = rest
    return out


HEAD_MAX = 512                                          # a head is a tenth of a body: 1024 would be twice the texels a body gets


def etc1(path, top=1024):
    """The image, at most `top` texels a side, as a PICA ETC1 chain: (data, w, h, levels). Cached by content."""
    im = Image.open(path).convert('RGB')
    if im.width > top:
        small = f'{path[:-4]}_{top}.png'
        im.resize((top, top), Image.LANCZOS).save(small)
        path = small
    raw = open(path, 'rb').read()
    cache = f'{DATA}/etc1/{hashlib.sha1(raw).hexdigest()}.etc1'
    if not os.path.exists(cache):
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        with tempfile.TemporaryDirectory() as d:
            subprocess.run([TEX3DS, '-f', 'etc1', '-q', 'medium', '-m', 'gaussian', '-z', 'none', '-r', '-o', f'{d}/o', path],
                           check=True, capture_output=True)
            data = open(f'{d}/o', 'rb').read()
        if data[0] != 0 or int.from_bytes(data[1:4], 'little') != len(data) - 4:
            raise SystemExit(f'{path}: unexpected tex3ds output')
        tmp = f'{cache}.{threading.get_ident()}.tmp'                 # two skins may share a picture
        open(tmp, 'wb').write(data[4:])
        os.replace(tmp, cache)
    data = open(cache, 'rb').read()
    w, h = Image.open(path).size
    n, size, a, b = 0, 0, w, h
    while a >= 8 and b >= 8:
        size += pica_etc1.level_bytes(a, b, False)
        n, a, b = n + 1, a >> 1, b >> 1
    return data[:size], w, h, n


def pack_look(name, levels):
    import looks, robots, robots_b                                           # noqa: F401 (robots_b adds its looks)
    look = (looks.LOOKS | robots.LOOKS)[name]
    picture = getattr(look, 'picture', lambda skin: skin)           # the file of a skin: a robot's frames share theirs
    levels = [l if l in look.levels else levels[0] for l in levels]        # the player has no mid level
    d = f'{DATA}/build/{name}'
    actor = rom_actor.Actor(f'{DATA}/rom/obj_{look.object:04d}.bin')
    nn = len(actor.nodes)
    lods = [dict(np.load(f'{d}/{l}.npz')) for l in levels]
    bind = np.load(f'{d}/bind.npz')['pose']
    bones = [n for n in actor.order if any((z['a'] == n).any() or ((z['b'] == n) & (z['w'] > 0)).any() for z in lods)]
    at = {n: k for k, n in enumerate(bones)}
    unit = 2.0 ** np.floor(np.log2(32000 / max(np.abs(z['v']).max() for z in lods)))

    part, body = [0xFF] * NODES, [0] * NODES
    sections = [look.part(actor, n) for n in range(nn)]
    for n in range(nn):
        node = actor.nodes[n]
        for i, s in enumerate(sections[n]):
            if len(s.tris) and look.is_body(n, s):
                body[n] |= 1 << i
        if len(node.parts) > 1:
            part[n] = next(i for i, p in enumerate(node.parts) if p is sections[n])
        if body[n] == 0:
            part[n] = 0xFF
    part = look.any_part(part)
    alts = b''                                                     # a node that may draw any part: what is body in each of them
    for n in range(nn):
        if part[n] == 0xFF and len(actor.nodes[n].parts) > 1:
            for p, ss in enumerate(actor.nodes[n].parts):
                alts += struct.pack('<BBH', n, p, sum(1 << i for i, s in enumerate(ss) if len(s.tris) and look.is_body(n, s)))

    lends = getattr(look, 'lends', lambda g, s: bool(s.flags & rom_actor.REFLECT) == (g == look.metal))

    def lit(n, g):
        return next((i for i, s in enumerate(sections[n]) if body[n] >> i & 1 and s.texset != rom_actor.NO_TEXTURE
                     and lends(g, s)), None)
    rep = [next((n, lit(n, g)) for n in look.representatives(g) if n < nn and lit(n, g) is not None) for g in range(look.groups)]      # a slot is one of the look's textures

    blob = bytearray()
    head = struct.calcsize('<H4BHf') + NODES + 2 * NODES + 8 + NODES + 4 + 16 + 16 + 2 * GROUPS * 20 + NODES * 72 + 2 * GROUPS * 16 + 16 + NODES
    blob += bytes(head)
    held = {}

    def add(b, al=4):                                              # the same bytes twice (a repeated head) are stored once
        if b not in held:
            blob.extend(bytes(-len(blob) % al))
            held[b] = len(blob)
            blob.extend(b)
        return held[b]

    if len({str(z['texture']) for z in lods}) != 1:
        raise SystemExit(f'{name}: the levels do not share a texture')
    meshes, lo, hi = [], np.full((NODES, 3), 1e9), np.full((NODES, 3), -1e9)
    draws = []                                                     # per level: (slot, bones) of each draw
    for l, z in enumerate(lods):
        if l and levels[l] == levels[0]:
            meshes += meshes[:GROUPS]
            draws.append(draws[0])
            continue
        w62 = np.clip(np.round(z['w'] * 62), 0, 31).astype(int)
        drawn = []
        for g in range(look.groups):
            m = np.nonzero(z['group'] == g)[0]
            for run in split_by_bones(z['f'][m], z['a'], z['b'], w62, at):
                f, uv = z['f'][m[run]], np.clip(z['uv'][m[run]], 0, 1)
                rows = np.concatenate([f.reshape(-1, 1), np.round(uv.reshape(-1, 2) * 32767).astype(int)], 1)
                uniq, inv = np.unique(rows, axis=0, return_inverse=True)
                i = uniq[:, 0]
                v = np.zeros(len(uniq), np.dtype([('p', '<i2', 3), ('c', '<u2'), ('t', '<i2', 2), ('n', 'i1', 3), ('a', 'u1')]))
                v['p'] = np.round(z['v'][i] * unit)
                w = w62[i]
                pa = np.array([at[int(x)] for x in z['a'][i]])
                pb = np.array([at[int(x)] if k else p for x, k, p in zip(z['b'][i], w, pa)])
                pal = sorted(set(pa) | set(pb))
                here = {q: k for k, q in enumerate(pal)}
                v['c'] = [here[x] | here[y] << 5 | k << 10 for x, y, k in zip(pa, pb, w)]
                v['t'] = uniq[:, 1:]
                v['n'] = np.round(z['n'][i] * 127)
                v['a'] = 255
                drawn.append((g, pal))
                meshes.append((len(v), add(v.tobytes()), f.size, add(inv.astype('<u2').tobytes())))
                for q, k in ((pa, w >= 0), (pb, w > 0)):
                    np.minimum.at(lo, q[k], z['v'][i][k])
                    np.maximum.at(hi, q[k], z['v'][i][k])
        if len(drawn) > GROUPS:
            raise SystemExit(f'{name}: {len(drawn)} draws at {levels[l]}, the format holds {GROUPS}')
        meshes += [(0, 0, 0, 0)] * (GROUPS - len(drawn))
        draws.append(drawn)

    skins = []
    for s, frame_of in look.skins.items():
        g = int(s.startswith('head'))
        want = [0xFF] * NODES
        for n in range(nn):
            if body[n] and look.group(n) == g:
                sets = {x.texset for i, x in enumerate(sections[n]) if body[n] >> i & 1}
                if any(len(look.frames(t)) > 1 for t in sets if t != rom_actor.NO_TEXTURE):
                    want[n] = frame_of(n)
        skins.append((g, s, want))
    with ThreadPoolExecutor(4) as ex:
        tex = list(ex.map(lambda k: etc1(f'{d}/{levels[0]}_{picture(k[1])}.png', HEAD_MAX if k[0] == 1 else 1024), skins))
    recs = b''
    for (g, s, want), (data, w, h, n) in zip(skins, tex):
        recs += struct.pack('<BBHHHII', g, n, w, h, 0, add(data, 16), len(data)) + bytes(want)
    skins_at, alts_at = add(recs), add(alts) if alts else 0
    blocks_at, region = 0, [0] * NODES
    if look.regions:
        for n, r in look.regions.items():
            region[n] = r
        _, w, h, n = tex[0]
        im = np.asarray(Image.open(f'{d}/{str(lods[0]["texture"])}_regions.png'))
        out = []
        for _ in range(n):                                         # a level's blocks: 8 x 8 tiles in rows, four blocks a tile
            q = np.asarray(Image.fromarray(im).resize((w // 4, h // 4), Image.NEAREST))
            for ty in range(0, h // 4, 2):
                for tx in range(0, w // 4, 2):
                    out += [q[ty, tx], q[ty, tx + 1], q[ty + 1, tx], q[ty + 1, tx + 1]]
            w, h = w >> 1, h >> 1
        blocks_at = add(bytes(int(x) for x in out))

    inv = np.linalg.inv(bind)
    empty = hi < lo
    lo[empty] = hi[empty] = 0
    out = struct.pack('<H4BHf', look.object, nn, len(bones), len(lods), look.groups, len(skins), unit)
    pad = lambda x, k: bytes(x) + bytes(k - len(x))
    out += bytes(part) + struct.pack(f'<{NODES}H', *body)
    out += pad([r[0] for r in rep], 4) + pad([r[1] for r in rep], 4) + pad(bones, NODES) + pad([len(d) for d in draws], 4)
    out += b''.join(pad([g for g, _ in d], 8) for d in draws) + b''.join(pad([len(p) for _, p in d], 8) for d in draws)
    out += b''.join(pad(d[k][1] if k < len(d) else [], 20) for d in draws for k in range(GROUPS))
    for k in range(NODES):
        out += (inv[bones[k]][:, :3].T if k < len(bones) else np.zeros((3, 4))).astype('<f4').tobytes()
    out += ((lo + hi) / 2).astype('<f4').tobytes() + ((hi - lo) / 2).astype('<f4').tobytes()
    out += b''.join(struct.pack('<4I', *m) for m in meshes) + struct.pack('<2I', skins_at, blocks_at) + bytes(region) + struct.pack('<2I', len(alts) // 4, alts_at)
    assert len(out) == head, (len(out), head)
    blob[:head] = out
    print(f'{name}: {len(bones)} bones, draws', '/'.join(str(len(d)) for d in draws))
    return look.object, bytes(blob), bytes(part)


def main():
    kind, path, names = sys.argv[1], sys.argv[2], sys.argv[3:]
    levels = {'pc': ('pc', 'pc'), '3ds': ('close', 'mid')}[kind]
    cart = int(open(f'{DATA}/tex/cart_id.txt').read(), 16)
    packed = [pack_look(n, levels) for n in names]
    index, data, off = b'', b'', 32 + 80 * len(packed)
    for obj, blob, part in packed:
        pad = -(off + len(data)) % 16
        data += bytes(pad)
        index += struct.pack('<HHIII', obj, 0, off + len(data), len(blob), zlib.crc32(blob)) + part
        data += blob
    size = off + len(data)
    with open(path + '.tmp', 'wb') as f:
        f.write(struct.pack('<8sIIIIII', b'TRKMDLP1', 4, cart, len(packed), size, zlib.crc32(index), 0) + index + data)
    os.replace(path + '.tmp', path)
    print(f'{path}: {len(packed)} looks, {size / 1024:.0f} KB;', ', '.join(f'{n} {len(p[1]) / 1024:.0f} KB' for n, p in zip(names, packed)))


if __name__ == "__main__":
    main()
