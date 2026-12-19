"""etc1_gate.py -- may an N64 texture ship as ETC1/ETC1A4? A perceptual, block-aware verdict on the texture as
the 3DS shows it (magnified). Used by build_n64_pack.py; tools/test_n64_pack.py pins the thresholds.

Both images (the N64 original and the ETC1 decode, RGBA8 (h, w, 4)) are first magnified 4x with bilinear
filtering and wrap-around (the sampler's REPEAT; the world textures tile), then, over visible texels only
(colour weighted by the original's coverage, alpha/255):
  dE_p99   99th percentile of the per-texel CIELAB dE76 (sRGB D65)            <= DE_P99
  dE_max   largest dE76 anywhere (one wrong texel cluster is a visible spot)    <= DE_MAX
  blk_dE   largest MEAN dE76 over one 4x4 ETC block (16x16 magnified)         <= BLK_DE
  blocky   added step across 4x4-block boundaries: mean |luma step| at the
           boundary columns/rows of the decode minus the same in the original,
           in 8-bit luma levels (a "giant block" raises it)                      <= BLOCKY
  edge     mean luma error on the original's high-contrast edges
           (|grad| >= EDGE_GRAD levels), the edge-bleed check                    <= EDGE
Any texture over ANY threshold stays lossless-native. dE76 ~2.3 is the textbook just-noticeable difference.
"""
import numpy as np

MAG = 4
DE_P99 = 4.0
DE_MAX = 10.0
BLK_DE = 3.0
BLOCKY = 1.0
EDGE = 6.0
EDGE_GRAD = 48.0
THRESHOLDS = dict(DE_P99=DE_P99, DE_MAX=DE_MAX, BLK_DE=BLK_DE, BLOCKY=BLOCKY, EDGE=EDGE, EDGE_GRAD=EDGE_GRAD, MAG=MAG)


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
    """-> dict of the five measures (see the module doc)."""
    mo, md = magnify(orig), magnify(dec)
    cov = mo[..., 3] / 255.0
    de = np.sqrt(((lab(mo[..., :3]) - lab(md[..., :3])) ** 2).sum(-1)) * cov
    # alpha error counts too (ETC1A4's alpha must hold the original's 0/255 coverage): 255 levels = dE 100
    de = np.maximum(de, np.abs(mo[..., 3] - md[..., 3]) * (100.0 / 255.0))
    H, W = de.shape
    B = 4 * MAG
    blk = de.reshape(H // B, B, W // B, B).mean(axis=(1, 3))
    lo, ld = luma(mo[..., :3]) * cov, luma(md[..., :3]) * cov
    def bstep(l):
        sx = np.abs(np.roll(l, -1, 1) - l)[:, B - 1::B]       # across vertical block boundaries
        sy = np.abs(np.roll(l, -1, 0) - l)[B - 1::B, :]
        return (sx.mean() + sy.mean()) / 2
    blocky = max(0.0, float(bstep(ld) - bstep(lo)))
    so = luma(orig[..., :3].astype(np.float32)) * (orig[..., 3] / 255.0)
    g = np.maximum(np.abs(np.roll(so, -1, 1) - so), np.abs(np.roll(so, -1, 0) - so))
    edge_m = np.repeat(np.repeat(g >= EDGE_GRAD, MAG, 0), MAG, 1)
    edge = float(np.abs(lo - ld)[edge_m].mean()) if edge_m.any() else 0.0
    return dict(dE_p99=float(np.percentile(de, 99)), dE_max=float(de.max()), blk_dE=float(blk.max()),
                blocky=blocky, edge=edge)


def passes(s):
    return (s['dE_p99'] <= DE_P99 and s['dE_max'] <= DE_MAX and s['blk_dE'] <= BLK_DE and s['blocky'] <= BLOCKY
            and s['edge'] <= EDGE)


def margin(s):
    """how far inside (<1) or outside (>1) the gate a texture sits: the worst ratio over the five measures."""
    return max(s['dE_p99'] / DE_P99, s['dE_max'] / DE_MAX, s['blk_dE'] / BLK_DE, s['blocky'] / BLOCKY,
               s['edge'] / EDGE)
