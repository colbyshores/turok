"""Texture atlas for the banner (handoff §5). An atlas sub-rect cannot use hardware repeat, so:
 * a WRAP texture is stored PRE-TILED (R_u x R_v copies, R <= 2) and every triangle is shifted by whole
   tiles so its uv starts in the first tile; only triangles spanning more than R tiles are cut (at
   multiples of R). The rect's gutter holds the wrapped neighbours, so bilinear filtering across a
   seam equals the engine's repeat;
 * a CLAMP texture is padded with its edge texels as far as its uv overshoots [0,1] (+ the gutter):
   sampling past the edge then returns the edge texel, which IS clamp-to-edge; nothing is cut;
 * no mip maps.
"""
import numpy as np

GUTTER = 2


def _clip_poly(poly, axis, k, keep_ge):
    out = []
    n = len(poly)
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        da = (a[3 + axis] - k) if keep_ge else (k - a[3 + axis])
        db = (b[3 + axis] - k) if keep_ge else (k - b[3 + axis])
        if da >= 0:
            out.append(a)
        if (da >= 0) != (db >= 0):
            t = da / (da - db)
            out.append(a + t * (b - a))
    return out


def place_tris(pos, uv, col, wrap, rep):
    """Wrap axes: shift each triangle by whole tiles into [0, R] (cutting at multiples of R where a
    triangle spans more than R tiles). Clamp axes: untouched. Returns (pos, uv, col) triangle arrays."""
    P, U, C = [], [], []
    rows = np.concatenate([pos, uv, col], 2)
    for tri in rows:
        polys = [list(tri)]
        for axis in (0, 1):
            if wrap[axis] != 'wrap':
                continue
            R = rep[axis]
            lo = np.floor(tri[:, 3 + axis].min() + 1e-9)
            hi = tri[:, 3 + axis].max()
            k = lo + R
            while k < hi - 1e-9:
                nxt = []
                for p in polys:
                    a = _clip_poly(p, axis, k, False)
                    b = _clip_poly(p, axis, k, True)
                    if len(a) >= 3: nxt.append(a)
                    if len(b) >= 3: nxt.append(b)
                polys = nxt
                k += R
        for p in polys:
            p = np.array(p)
            for axis in (0, 1):
                if wrap[axis] == 'wrap':
                    p[:, 3 + axis] -= np.floor(p[:, 3 + axis].min() + 1e-9)
            for j in range(1, len(p) - 1):
                t = p[[0, j, j + 1]]
                P.append(t[:, 0:3]); U.append(t[:, 3:5]); C.append(t[:, 5:9])
    return np.array(P).reshape(-1, 3, 3), np.array(U).reshape(-1, 3, 2), np.array(C).reshape(-1, 3, 4)


def needs(uv, wrap, img_shape, max_rep=2):
    """(rep_u, rep_v), (pad_u, pad_v) in texels for one texture given all its uv triangles (N,3,2)."""
    h, w = img_shape[:2]
    rep, padv = [1, 1], [GUTTER, GUTTER]
    for axis, size in ((0, w), (1, h)):
        a = uv[..., axis]
        if wrap[axis] == 'wrap':
            span = np.ceil(a.max(1) - np.floor(a.min(1) + 1e-9) - 1e-9)
            rep[axis] = int(min(max_rep, max(1, span.max())))
        else:
            over = max(0.0, -a.min(), a.max() - 1.0)
            padv[axis] = GUTTER + int(np.ceil(over * size))
    return tuple(rep), tuple(padv)


def tile_image(img, wrap, rep, padv):
    t = np.tile(img, (rep[1], rep[0], 1))
    mv = 'wrap' if wrap[1] == 'wrap' else 'edge'
    mu = 'wrap' if wrap[0] == 'wrap' else 'edge'
    t = np.pad(t, ((padv[1], padv[1]), (0, 0), (0, 0)), mode=mv)
    return np.pad(t, ((0, 0), (padv[0], padv[0]), (0, 0)), mode=mu)


def _skyline(sizes, size):
    """Bottom-left skyline packing. sizes: list of (h, w). Returns positions [(x, y)] or None."""
    sky = [(0, 0, size)]                      # segments (x, y, width)
    pos = []
    for h, w in sizes:
        best = None
        for i in range(len(sky)):
            x = sky[i][0]
            if x + w > size:
                break
            y, rem, j = 0, w, i
            while rem > 0:
                y = max(y, sky[j][1])
                rem -= sky[j][2]
                j += 1
            if y + h > size:
                continue
            if best is None or (y, x) < (best[1], best[0]):
                best = (x, y)
        if best is None:
            return None
        x, y = best
        pos.append(best)
        new, xe = [], x + w
        for sx, sy, sw in sky:
            ex = sx + sw
            if ex <= x or sx >= xe:
                new.append((sx, sy, sw))
                continue
            if sx < x:
                new.append((sx, sy, x - sx))
            if ex > xe:
                new.append((xe, sy, ex - xe))
        new.append((x, y + h, w))
        new.sort()
        merged = []
        for seg in new:
            if merged and merged[-1][1] == seg[1] and merged[-1][0] + merged[-1][2] == seg[0]:
                merged[-1] = (merged[-1][0], seg[1], merged[-1][2] + seg[2])
            else:
                merged.append(seg)
        sky = merged
    return pos


def pack(entries, size=256):
    """entries: {key: (img, wrap, rep, pad)} -> (page (size,size,4), {key: (x0, y0, w, h)}) where
    (x0, y0) is the texel origin of uv (0,0) and (w, h) one tile; None if it does not fit."""
    blocks = {k: tile_image(*v) for k, v in entries.items()}
    for order_key in (lambda k: (-blocks[k].shape[0], -blocks[k].shape[1], str(k)),
                      lambda k: (-blocks[k].shape[1], -blocks[k].shape[0], str(k)),
                      lambda k: (-blocks[k].size, str(k))):
        order = sorted(blocks, key=order_key)
        pos = _skyline([blocks[k].shape[:2] for k in order], size)
        if pos is not None:
            break
    else:
        return None
    page = np.zeros((size, size, 4))
    rects = {}
    for k, (x, y) in zip(order, pos):
        b = blocks[k]
        H, W = b.shape[:2]
        page[y:y + H, x:x + W] = b
        img, wrap, rep, padv = entries[k]
        rects[k] = (x + padv[0], y + padv[1], img.shape[1], img.shape[0])
    return page, rects


def to_atlas_uv(uv, rect, size=256):
    x, y, w, h = rect
    return np.stack([(x + uv[..., 0] * w) / size, (y + uv[..., 1] * h) / size], -1)
