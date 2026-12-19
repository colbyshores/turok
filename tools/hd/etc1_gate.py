"""etc1_gate.py -- may an N64 colour texture ship as ETC1/ETC1A4? Used by build_n64_pack.py; tools/test_n64_pack.py
pins the thresholds.

ETC1/ETC1A4 is the DEFAULT for colour textures (owner, 2026-12-18: the shipped HD pack is ETC1 and plays great; the
first, stricter gate's rejects were judged identical to the originals). This gate only sends an encode that is
visibly off to the lossless formats. The thresholds are the owner's (2026-12-18).

Both images (the N64 original and the ETC1 decode, RGBA8 (h, w, 4)) are magnified 4x with bilinear filtering and
wrap-around (as the 3DS shows a wall texture), then, over visible texels (colour weighted by the original's coverage,
alpha error at 100 dE per 255 levels):
  dE_p99   99th percentile of the per-texel CIELAB dE76 (sRGB D65)     <= 10
  dE_max   largest dE76 anywhere                                       <= 20
  blk_dE   largest MEAN dE76 over one 4x4 ETC block                    <= 6.67
  edge     mean luma error on the original's high-contrast edges
           (|grad| >= 48 levels), the edge-bleed check                 <= 6.67
(The owner's second setting: his first floor 6 / 12 / 4 / 4 rejected the typical N64 encode, dE p99 7.8 / max 14;
all four were scaled by 10/6.)
`blocky` (the added luma step across the 4x4 block grid) is reported, not gated.
"""
import numpy as np

MAG = 4
DE_P99 = 10.0
DE_MAX = 20.0
BLK_DE = 20.0 / 3        # the first floor's 4, scaled with p99/max (6 -> 10, 12 -> 20)
EDGE = 20.0 / 3
EDGE_GRAD = 48.0
THRESHOLDS = dict(DE_P99=DE_P99, DE_MAX=DE_MAX, BLK_DE=BLK_DE, EDGE=EDGE, EDGE_GRAD=EDGE_GRAD, MAG=MAG)


def magnify(img, k=MAG):
    """bilinear k-times magnification with wrap, texel centres at (i+0.5)/w as a GPU samples."""
    f = img.astype(np.float32)
    h, w = f.shape[:2]
    def axis(n):
        c = (np.arange(n * k) + 0.5) / k - 0.5
        i0 = np.floor(c).astype(np.int64)
        t = (c - i0).astype(np.float32)
        return i0 % n, (i0 + 1) % n, t
    y0, y1, ty = axis(h)
    x0, x1, tx = axis(w)
    a = f[y0][:, x0] * (1 - tx)[None, :, None] + f[y0][:, x1] * tx[None, :, None]
    b = f[y1][:, x0] * (1 - tx)[None, :, None] + f[y1][:, x1] * tx[None, :, None]
    return a * (1 - ty)[:, None, None] + b * ty[:, None, None]


def lab(rgb):
    c = rgb / 255.0
    c = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    m = np.array([[0.4124, 0.3576, 0.1805], [0.2126, 0.7152, 0.0722], [0.0193, 0.1192, 0.9505]], np.float32)
    xyz = c @ m.T / np.array([0.95047, 1.0, 1.08883], np.float32)
    f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16.0 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def luma(rgb):
    return rgb @ np.array([0.299, 0.587, 0.114], np.float32)


def score(orig, dec):
    """-> dict of the measures (see the module doc)."""
    mo, md = magnify(orig), magnify(dec)
    cov = mo[..., 3] / 255.0
    de = np.sqrt(((lab(mo[..., :3]) - lab(md[..., :3])) ** 2).sum(-1)) * cov
    de = np.maximum(de, np.abs(mo[..., 3] - md[..., 3]) * (100.0 / 255.0))
    H, W = de.shape
    B = 4 * MAG
    blk = de.reshape(H // B, B, W // B, B).mean(axis=(1, 3))
    lo, ld = luma(mo[..., :3]) * cov, luma(md[..., :3]) * cov
    def bstep(l):
        sx = np.abs(np.roll(l, -1, 1) - l)[:, B - 1::B]
        sy = np.abs(np.roll(l, -1, 0) - l)[B - 1::B, :]
        return (sx.mean() + sy.mean()) / 2
    so = luma(orig[..., :3].astype(np.float32)) * (orig[..., 3] / 255.0)
    g = np.maximum(np.abs(np.roll(so, -1, 1) - so), np.abs(np.roll(so, -1, 0) - so))
    edge_m = np.repeat(np.repeat(g >= EDGE_GRAD, MAG, 0), MAG, 1)
    return dict(dE_p99=float(np.percentile(de, 99)), dE_max=float(de.max()), blk_dE=float(blk.max()),
                blocky=max(0.0, float(bstep(ld) - bstep(lo))),
                edge=float(np.abs(lo - ld)[edge_m].mean()) if edge_m.any() else 0.0)


def passes(s):
    return s['dE_p99'] <= DE_P99 and s['dE_max'] <= DE_MAX and s['blk_dE'] <= BLK_DE and s['edge'] <= EDGE


def margin(s):
    """how far inside (< 1) or outside (> 1) the gate a texture sits: the worst ratio over the gated measures."""
    return max(s['dE_p99'] / DE_P99, s['dE_max'] / DE_MAX, s['blk_dE'] / BLK_DE, s['edge'] / EDGE)
