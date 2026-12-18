#!/usr/bin/env python3
"""hd_map.py — prove which engine texture every iDDQD HD PNG replaces, numerically.

The iDDQD pack (moddb: iddqd-textures) is named for the Nightdive remaster: textures/texNNNN_MM.png.
NNNN is the REMASTER's texture-set index, not this cart's: the two lists agree for sets 0-61 and then
drift (the cart has sets the remaster dropped or moved to its end). MM is the animation frame. The rows
are stored bottom-up (OpenGL order). So the name alone is not a key; the mapping is found by content:

  1. Every HD image (flipped to top-down) is area-downscaled to the N64 size and compared with every
     decoded N64 original (texset_dump output) by premultiplied-RGBA PSNR.
  2. HD sets are aligned to cart sets by a monotone sequence alignment over frame-0 similarity (z-scored
     per HD set), which carries upscaled art — far from its N64 original in PSNR — along with the
     near-exact exports around it. Sets the remaster moved (its tail, 1000+) are matched afterwards
     by best free content match.
  3. A pair is kept only if its evidence holds: EXACT (PSNR >= 30 dB, best or byte-identical to best);
     BRACKETED (the nearest EXACT sets on both sides carry the same index offset, frame count and
     aspect match); or ALIGNED (inside a same-offset run, frame count matches, the N64 original among
     the image's top-10 matches of its size). Everything else is UNCERTAIN and left out: a texture
     without an HD entry is drawn from the N64 original, which is always correct.

usage: python3 -I tools/hd/hd_map.py --n64 <texset_dump dir> --hd <dir|iddqd.zip|iddqd.kpf>
                                     --out <full.tsv> [--map <tools/hd/hd_map.tsv>] [--jobs N]
Run with -I: the HD archive is third-party data.
"""
import argparse, io, os, re
from collections import Counter, defaultdict
from multiprocessing import Pool
import numpy as np
from PIL import Image

NAME = re.compile(r'^tex(\d{4})_(\d{2})\.png$')
FMT = {0: 'CI8', 1: 'CI4', 2: 'RGBA32', 3: 'CI4_IA', 4: 'MM16'}
EXACT_DB = 30.0      # at N64 size; same-image exports land 31-99 dB, a different image < 28 dB
TOPK = 10            # aligned upscales: the N64 original must be among the image's top-10 same-size matches
GAP = 1.0            # alignment gap penalty, in z units


def open_hd_source(path):
    """Yield (name, bytes) for textures/*.png from a dir, the outer .zip or the inner .kpf."""
    if os.path.isdir(path):
        d = os.path.join(path, 'textures') if os.path.isdir(os.path.join(path, 'textures')) else path
        for n in sorted(os.listdir(d)):
            if n.endswith('.png'):
                with open(os.path.join(d, n), 'rb') as f:
                    yield n, f.read()
        return
    import zipfile
    z = zipfile.ZipFile(path)
    kpf = [i for i in z.namelist() if i.lower().endswith('.kpf')]
    if kpf:                                   # iddqd.zip holds one iddqd.kpf, itself a zip
        z = zipfile.ZipFile(io.BytesIO(z.read(kpf[0])))
    for n in sorted(z.namelist()):
        if n.startswith('textures/') and n.count('/') == 1 and n.endswith('.png'):
            yield n.split('/', 1)[1], z.read(n)


def load_n64(d):
    sets, imgs = {}, {}
    with open(os.path.join(d, 'index.tsv')) as f:
        hdr = f.readline().rstrip('\n').split('\t')
        for line in f:
            v = line.rstrip('\n').split('\t')
            if v[1] != '-1':
                r = dict(zip(hdr, map(int, v)))
                sets[r['set']] = r
    for fn in os.listdir(d):
        m = re.match(r'^(\d{4})_(\d{2})_(\d{2})\.rgba$', fn)
        if m:
            s, b, p = map(int, m.groups())
            r = sets[s]
            imgs[(s, b, p)] = np.fromfile(os.path.join(d, fn), np.uint8).reshape(r['h'], r['w'], 4)
    return sets, imgs


def frame_key(r, mm):
    """Frame mm of a set draws bitmap mm % nbmp with palette mm % npal (geometry.c DrawSection)."""
    if mm >= max(r['nbmp'], r['npal']):
        return None
    return (r['set'], mm % r['nbmp'], mm % r['npal'] if r['npal'] else 0)


def premul(a):
    f = a.astype(np.float32)
    f[..., :3] *= f[..., 3:4] / 255.0
    return f


def psnr_of(mse):
    return np.where(mse <= 1e-9, 99.0, 10 * np.log10(255.0 ** 2 / np.maximum(mse, 1e-9)))


G = {}


def init(groups):
    G['groups'] = groups


def work(item):
    """PSNR of one HD image (flipped top-down) against every N64 original, per N64 size."""
    name, data = item
    im = Image.open(io.BytesIO(data))
    rgba = im.convert('RGBA').transpose(Image.FLIP_TOP_BOTTOM)
    a = np.asarray(rgba)[..., 3]
    info = dict(name=name, hd_w=im.size[0], hd_h=im.size[1], hd_mode=im.mode,
                hd_alpha_zero=float((a == 0).mean()), hd_alpha_partial=float(((a > 0) & (a < 255)).mean()))
    scores = {}
    for wh, (keys, stack) in G['groups'].items():
        sm = premul(np.asarray(rgba.resize(wh, Image.BOX)))
        d = stack - sm[None]
        scores[wh] = psnr_of((d * d).mean(axis=(1, 2, 3))).astype(np.float32)
    return info, scores


def sym_psnr(a, b):
    d = premul(a) - premul(b)
    return float(psnr_of(np.array((d * d).mean())))


def layout_check(r, n64, hd):
    """Per-entry conversions the pack build applies (fix), and the layout rejection.
    luma:     the N64 original is achromatic, so a combiner may use it as a mask or lerp factor
              (PSEUDOCOLOR, IA): the HD texel is stored as luma.
    over_n64: the original is opaque but the HD art has transparent texels: composite over the N64 texel.
    The remaster also pre-expanded a few textures the cart draws with mirror (or repeat) wrap.
    MIRROR: the HD image is an exact 2x2 mirror of one quadrant while the N64 tile is not symmetric
            -> the pack takes the top-left quadrant (fix=crop).
    REPEAT: the HD image matches the N64 tile repeated 2x2 far better than the tile itself
            -> the texture would draw at twice the frequency; left out (verdict LAYOUT_REPEAT)."""
    w, h = r['n64_w'], r['n64_h']
    fixes = []
    vis = n64[..., 3] > 0
    rgb = n64[..., :3].astype(int)
    spread = max(np.abs(rgb[..., 0] - rgb[..., 1])[vis].max(initial=0), np.abs(rgb[..., 1] - rgb[..., 2])[vis].max(initial=0))
    if spread <= 8:                     # achromatic original (5-bit steps): it may be a combiner mask/lerp factor
        fixes.append('luma')
    if r['n64_alpha'] == 'opaque' and r['hd_alpha_zero'] > 0:
        fixes.append('over_n64')        # drawn opaque on N64: composite the HD art over the N64 texel
    r['fix'] = ','.join(fixes) or '-'
    if r['hd_w'] <= w and r['hd_h'] <= h:
        return
    small = np.asarray(hd.resize((min(r['hd_w'], 256), min(r['hd_h'], 256)), Image.BOX))
    H, W = small.shape[:2]
    hd_sym = min(sym_psnr(small[:, :W // 2], small[:, W // 2:][:, ::-1]), sym_psnr(small[:H // 2], small[H // 2:][::-1]))
    n_sym = max(sym_psnr(n64[:, :w // 2], n64[:, w // 2:][:, ::-1]), sym_psnr(n64[:h // 2], n64[h // 2:][::-1]))
    if hd_sym >= 40 and n_sym < 28:
        r['fix'] = ','.join(fixes + ['crop'])
        return
    direct = np.asarray(hd.resize((w, h), Image.BOX))
    tiled = np.asarray(Image.fromarray(np.tile(n64, (2, 2, 1)), 'RGBA').resize((w, h), Image.BOX))
    if sym_psnr(direct, tiled) >= sym_psnr(direct, n64) + 5.0:
        r['verdict'] = 'LAYOUT_REPEAT'


def align(hd_sets, cart_sets, z):
    """Monotone alignment maximising sum(z) of matched pairs minus GAP per skipped set."""
    n, m = len(hd_sets), len(cart_sets)
    D = np.zeros((n + 1, m + 1), np.float32)
    D[1:, 0] = -GAP * np.arange(1, n + 1)
    D[0, 1:] = -GAP * np.arange(1, m + 1)
    P = np.zeros((n + 1, m + 1), np.int8)
    for i in range(1, n + 1):
        zi = z[i - 1]
        for j in range(1, m + 1):
            a = D[i - 1, j - 1] + zi[j - 1]
            b = D[i - 1, j] - GAP
            c = D[i, j - 1] - GAP
            if a >= b and a >= c:
                D[i, j], P[i, j] = a, 0
            elif b >= c:
                D[i, j], P[i, j] = b, 1
            else:
                D[i, j], P[i, j] = c, 2
    pairs, i, j = {}, n, m
    while i > 0 and j > 0:
        if P[i, j] == 0:
            if z[i - 1][j - 1] > 0:
                pairs[hd_sets[i - 1]] = cart_sets[j - 1]
            i, j = i - 1, j - 1
        elif P[i, j] == 1:
            i -= 1
        else:
            j -= 1
    return pairs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--n64', required=True)
    ap.add_argument('--hd', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--map')
    ap.add_argument('--jobs', type=int, default=os.cpu_count())
    a = ap.parse_args()

    sets, imgs = load_n64(a.n64)
    gkeys = defaultdict(list)
    for k in sorted(imgs):
        gkeys[(sets[k[0]]['w'], sets[k[0]]['h'])].append(k)
    groups = {wh: (ks, premul(np.stack([imgs[k] for k in ks]))) for wh, ks in gkeys.items()}
    kpos = {k: (wh, i) for wh, ks in gkeys.items() for i, k in enumerate(ks)}
    digest = {k: hash(v.tobytes()) for k, v in imgs.items()}       # byte-identical originals
    gdig = {wh: np.array([digest[k] for k in ks]) for wh, ks in gkeys.items()}

    items = list(open_hd_source(a.hd))
    raw = dict(items)

    def hd_image(name):
        return Image.open(io.BytesIO(raw[name])).convert('RGBA').transpose(Image.FLIP_TOP_BOTTOM)

    with Pool(a.jobs, initializer=init, initargs=(groups,)) as pool:
        res = pool.map(work, items, chunksize=4)
    info = {r[0]['name']: r[0] for r in res}
    score = {r[0]['name']: r[1] for r in res}

    def ps(name, k):
        wh, i = kpos[k]
        return float(score[name][wh][i])

    def best(name):
        b = (-1.0, None)
        for wh, ks in gkeys.items():
            i = int(np.argmax(score[name][wh]))
            if score[name][wh][i] > b[0]:
                b = (float(score[name][wh][i]), ks[i])
        return b

    def rank_in_size(name, k):
        wh, i = kpos[k]
        v = score[name][wh]
        better = (v > v[i] + 0.01) & (gdig[wh] != digest[k])
        return int(better.sum())

    def identical(k1, k2):
        return digest[k1] == digest[k2] and imgs[k1].shape == imgs[k2].shape

    # --- set-level alignment over frame 0 --------------------------------------------------------
    hd_files = defaultdict(dict)
    for n in info:
        m = NAME.match(n)
        if m:
            hd_files[int(m.group(1))][int(m.group(2))] = n
    hd_sets = sorted(s for s in hd_files if 0 in hd_files[s])
    cart_sets = sorted(sets)
    f0 = [(s, 0, 0) if (s, 0, 0) in kpos else None for s in cart_sets]
    z = np.zeros((len(hd_sets), len(cart_sets)), np.float32)
    for i, s in enumerate(hd_sets):
        v = np.array([ps(hd_files[s][0], k) for k in f0], np.float32)
        z[i] = (v - np.median(v)) / (v.std() + 1e-6)
    pair = align(hd_sets, cart_sets, z)
    used = set(pair.values())
    # An HD set the alignment skipped (its art is far from the original) between two aligned sets with the
    # same offset takes the cart set at that offset: nothing was inserted or dropped between them.
    for s in hd_sets:
        if s in pair:
            continue
        lo = next((pair[t] - t for t in range(s - 1, -1, -1) if t in pair), None)
        hi = next((pair[t] - t for t in range(s + 1, hd_sets[-1] + 1) if t in pair), None)
        if lo is not None and lo == hi and s + lo in sets and s + lo not in used:
            pair[s] = s + lo
            used.add(s + lo)
    # The remaster moved some sets to the end of its list; give each unaligned HD set its best free
    # cart set by content, then demand the same evidence as everything else below.
    for i, s in enumerate(hd_sets):
        if s not in pair:
            order = np.argsort(-z[i])
            for j in order[:3]:
                if cart_sets[j] not in used:
                    pair[s] = cart_sets[j]
                    used.add(cart_sets[j])
                    break
    offset = {s: pair[s] - s for s in pair}

    def in_run(s):
        """Both nearest aligned neighbours carry the same index offset."""
        o = offset.get(s)
        lo = next((offset[t] for t in range(s - 1, s - 4, -1) if t in offset), None)
        hi = next((offset[t] for t in range(s + 1, s + 4) if t in offset), None)
        return o is not None and (lo == o or hi == o)

    # --- per-file verdicts ------------------------------------------------------------------------
    # Pass 1: per-file evidence. Pass 2 needs the near-exact frame-0 anchors of pass 1.
    rows = []
    for n in sorted(info):
        r = dict(info[n])
        m = NAME.match(n)
        bp, bk = best(n)
        r.update(best_key=bk, best_psnr=bp)
        rows.append(r)
        if not m:
            r['verdict'] = 'NOT_A_TEXTURE_NAME'
            continue
        s, mm = int(m.group(1)), int(m.group(2))
        r.update(hd_set=s, mm=mm)
        c = pair.get(s)
        k = frame_key(sets[c], mm) if c is not None else None
        r['cart_set'] = c
        if k is None:
            r['verdict'] = 'NO_CART_SET' if c is None else 'FRAME_OUT_OF_RANGE'
            continue
        cs = sets[c]
        o = imgs[k]
        alpha = ('opaque' if o[..., 3].min() == 255 else
                 'cutout' if set(np.unique(o[..., 3]).tolist()) <= {0, 255} else 'blend')
        r.update(key=k, offset=c - s, n64_fmt=FMT[cs['fmt']], n64_w=cs['w'], n64_h=cs['h'], n64_alpha=alpha,
                 nbmp=cs['nbmp'], npal=cs['npal'], hd_frames=len(hd_files[s]), psnr=ps(n, k),
                 rank_in_size=rank_in_size(n, k))
        r['exact'] = r['psnr'] >= EXACT_DB and (r['psnr'] >= bp - 0.01 or identical(k, bk))
    anchor = {r['hd_set']: r['offset'] for r in rows if r.get('exact') and r['mm'] == 0}

    def bracketed(s, o):
        """The nearest near-exact anchors below and above carry this offset: no set was inserted or
        dropped between them, so position alone names the texture (repaints are far in PSNR)."""
        if s in anchor:
            return anchor[s] == o
        lo = next((anchor[t] for t in range(s - 1, -1, -1) if t in anchor), None)
        hi = next((anchor[t] for t in range(s + 1, max(anchor) + 1) if t in anchor), None)
        return lo == o and hi == o

    for r in rows:
        if 'exact' not in r:
            continue
        frames_ok = r['hd_frames'] == max(r['nbmp'], r['npal'])
        aspect_ok = r['hd_w'] * r['n64_h'] == r['hd_h'] * r['n64_w']
        if r['exact']:
            r['verdict'] = 'CONFIRMED_EXACT'
        elif frames_ok and aspect_ok and bracketed(r['hd_set'], r['offset']):
            r['verdict'] = 'CONFIRMED_BRACKETED'
        elif frames_ok and in_run(r['hd_set']) and r['rank_in_size'] < TOPK:
            r['verdict'] = 'CONFIRMED_ALIGNED'
        else:
            r['verdict'] = 'UNCERTAIN'
        if r['verdict'].startswith('CONFIRMED'):
            layout_check(r, imgs[r['key']], hd_image(r['name']))

    cols = ['name', 'hd_set', 'mm', 'cart_set', 'offset', 'key', 'n64_fmt', 'n64_w', 'n64_h', 'n64_alpha', 'nbmp',
            'npal', 'hd_frames', 'hd_w', 'hd_h', 'hd_mode', 'hd_alpha_zero', 'hd_alpha_partial', 'psnr',
            'rank_in_size', 'best_key', 'best_psnr', 'fix', 'verdict']
    with open(a.out, 'w') as f:
        f.write('\t'.join(cols) + '\n')
        for r in rows:
            v = []
            for c in cols:
                x = r.get(c, '')
                x = '%d/%d/%d' % x if isinstance(x, tuple) else '%.3f' % x if isinstance(x, float) else x
                v.append(str(x))
            f.write('\t'.join(v) + '\n')
    if a.map:
        write_map(a.map, rows)
    print(Counter(r['verdict'] for r in rows))


def write_map(path, rows):
    """The build-tool input: one line per confirmed UPSCALE, keyed by the runtime identity.
    Most pack files (1839 of 2400) are the remaster's copies at N64 size: they add nothing over the
    original and ETC1 would only degrade them, so they are left out. Two HD files can claim one
    identity (a frame repeated in the cart); the higher PSNR wins."""
    byk = {}
    for r in rows:
        div = 2 if 'crop' in r.get('fix', '') else 1          # a crop keeps one quadrant
        if r['verdict'].startswith('CONFIRMED') and (r['hd_w'] // div > r['n64_w'] or r['hd_h'] // div > r['n64_h']):
            if r['key'] not in byk or r['psnr'] > byk[r['key']]['psnr']:
                byk[r['key']] = r
    with open(path, 'w') as f:
        f.write('# tools/hd/hd_map.tsv - generated by tools/hd/hd_map.py; do not edit by hand.\n')
        f.write('# set/bmp/pal = runtime texture identity (cart texture-set index, bitmap, palette).\n')
        f.write('# alpha = alpha class of the N64 original (opaque|cutout|blend): ETC1 vs ETC1A4.\n')
        f.write('# hd = iDDQD file name (rows stored bottom-up); how = exact|bracketed|aligned (hd_map.py docstring).\n')
        f.write('# fix = crop: the HD file is a 2x2 mirror of the tile the cart draws; use its top-left quadrant.\n')
        f.write('#       luma: achromatic original (mask/lerp role), store HD luma. over_n64: composite over the N64 texel.\n')
        f.write('set\tbmp\tpal\tn64_w\tn64_h\tn64_fmt\talpha\thd\thd_w\thd_h\tpsnr\thow\tfix\n')
        for k in sorted(byk):
            r = byk[k]
            f.write('%d\t%d\t%d\t%d\t%d\t%s\t%s\t%s\t%d\t%d\t%.1f\t%s\t%s\n' % (k + (r['n64_w'], r['n64_h'], r['n64_fmt'],
                    r['n64_alpha'], r['name'], r['hd_w'], r['hd_h'], r['psnr'], r['verdict'][10:].lower(), r['fix'])))


if __name__ == '__main__':
    main()
