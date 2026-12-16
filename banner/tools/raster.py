"""Small deterministic software rasterizer (numpy) used by the banner tools.

Everything is row-vector: clip = [x y z 1] @ P (the engine's and the dump's convention).
A draw is a dict:
  pos   (N,3) float   vertex positions (already in the space P expects)
  uv    (N,2) float   normalized texcoords (None = untextured)
  col   (N,4) float   vertex colour 0..1 (shade)
  fog   (N,)  float   fog factor 0..1 per vertex (optional)
  idx   (M,3) int     triangles
  tex   (H,W,4) float texture 0..1 (optional), wrap: ('wrap'|'clamp'|'mirror', same for t)
  mode  'opaque' | 'cutout' | 'blend'
  ztest, zwrite bool
  combine  callable(t0 (K,4), shade (K,4)) -> (K,4), default t0*shade
  cull  'none' | 'back' | 'front'
Depth is z/w in [-1, 1], smaller = nearer; the depth buffer starts at +1.
"""
import numpy as np


def _wrap(c, n, mode):
    if mode == 'clamp':
        return np.clip(c, 0, n - 1)
    if mode == 'mirror':
        p = np.mod(c, 2 * n)
        return np.where(p >= n, 2 * n - 1 - p, p)
    return np.mod(c, n)


def sample(tex, uv, wrap=('wrap', 'wrap'), point=False):
    h, w = tex.shape[:2]
    x = uv[:, 0] * w - 0.5
    y = uv[:, 1] * h - 0.5
    if point:
        xi = _wrap(np.floor(x + 0.5).astype(np.int64), w, wrap[0])
        yi = _wrap(np.floor(y + 0.5).astype(np.int64), h, wrap[1])
        return tex[yi, xi]
    x0 = np.floor(x).astype(np.int64); y0 = np.floor(y).astype(np.int64)
    fx = (x - x0)[:, None]; fy = (y - y0)[:, None]
    xa, xb = _wrap(x0, w, wrap[0]), _wrap(x0 + 1, w, wrap[0])
    ya, yb = _wrap(y0, h, wrap[1]), _wrap(y0 + 1, h, wrap[1])
    t00, t10, t01, t11 = tex[ya, xa], tex[ya, xb], tex[yb, xa], tex[yb, xb]
    return (t00 * (1 - fx) + t10 * fx) * (1 - fy) + (t01 * (1 - fx) + t11 * fx) * fy


def _clip_near(cv, attrs):
    """Clip one triangle (3 clip-space verts) against z >= -w. Returns list of (cv, attrs) tris."""
    d = cv[:, 2] + cv[:, 3]
    inside = d >= 0
    if inside.all():
        return [(cv, attrs)]
    if not inside.any():
        return []
    poly_c, poly_a = [], []
    for i in range(3):
        j = (i + 1) % 3
        if inside[i]:
            poly_c.append(cv[i]); poly_a.append(attrs[i])
        if inside[i] != inside[j]:
            t = d[i] / (d[i] - d[j])
            poly_c.append(cv[i] + t * (cv[j] - cv[i])); poly_a.append(attrs[i] + t * (attrs[j] - attrs[i]))
    out = []
    for k in range(1, len(poly_c) - 1):
        out.append((np.array([poly_c[0], poly_c[k], poly_c[k + 1]]),
                    np.array([poly_a[0], poly_a[k], poly_a[k + 1]])))
    return out


class Target:
    def __init__(self, w, h, clear=(0, 0, 0)):
        self.w, self.h = w, h
        self.color = np.zeros((h, w, 3), np.float64)
        self.color[:] = clear
        self.depth = np.full((h, w), np.inf)

    def draw(self, P, d, fog_color=None):
        if fog_color is None:
            fog_color = d.get('fogc')
        pos = np.asarray(d['pos'], np.float64)
        n = len(pos)
        clip = np.hstack([pos, np.ones((n, 1))]) @ P
        uv = d.get('uv')
        col = d.get('col')
        if col is None:
            col = np.ones((n, 4))
        fog = d.get('fog')
        if d.get('fogp') is not None:      # engine fog from the RENDER camera: clamp(z/w*mul + off, 0, 255)/255
            fmul, foff = d['fogp']
            with np.errstate(divide='ignore', invalid='ignore'):
                fog = np.clip(clip[:, 2] / np.where(np.abs(clip[:, 3]) < 1e-9, 1e-9, clip[:, 3]) * fmul + foff, 0, 255) / 255.0
        parts = [col]
        has_uv = uv is not None
        if has_uv:
            parts.append(np.asarray(uv, np.float64))
        if fog is not None:
            parts.append(np.asarray(fog, np.float64)[:, None])
        attrs = np.hstack(parts)
        tex = d.get('tex')
        wrap = d.get('wrap', ('wrap', 'wrap'))
        mode = d.get('mode', 'opaque')
        ztest = d.get('ztest', True)
        zwrite = d.get('zwrite', mode != 'blend')
        comb = d.get('combine')
        cull = d.get('cull', 'none')
        alpha_ref = d.get('alpha_ref', 0.5)
        W, H = self.w, self.h
        for tri in d['idx']:
            for cv, at in _clip_near(clip[tri], attrs[tri]):
                w = cv[:, 3]
                if (w <= 1e-9).any():
                    continue
                ndc = cv[:, :3] / w[:, None]
                sx = (ndc[:, 0] + 1) * 0.5 * W
                sy = (1 - ndc[:, 1]) * 0.5 * H
                area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0])
                if abs(area) < 1e-12:
                    continue
                if cull == 'back' and area > 0:
                    continue
                if cull == 'front' and area < 0:
                    continue
                x0 = max(int(np.floor(sx.min())), 0); x1 = min(int(np.ceil(sx.max())), W - 1)
                y0 = max(int(np.floor(sy.min())), 0); y1 = min(int(np.ceil(sy.max())), H - 1)
                if x0 > x1 or y0 > y1:
                    continue
                gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
                gx = gx.ravel(); gy = gy.ravel()
                w0 = ((sx[1] - gx) * (sy[2] - gy) - (sx[2] - gx) * (sy[1] - gy)) / area
                w1 = ((sx[2] - gx) * (sy[0] - gy) - (sx[0] - gx) * (sy[2] - gy)) / area
                w2 = 1 - w0 - w1
                m = (w0 >= -1e-9) & (w1 >= -1e-9) & (w2 >= -1e-9)
                if not m.any():
                    continue
                gx, gy, w0, w1, w2 = gx[m], gy[m], w0[m], w1[m], w2[m]
                z = w0 * ndc[0, 2] + w1 * ndc[1, 2] + w2 * ndc[2, 2]
                px = gx.astype(np.int64); py = gy.astype(np.int64)
                keep = (z >= -1) & (z <= 1)
                if ztest:
                    keep &= z < self.depth[py, px]
                if not keep.any():
                    continue
                px, py, z = px[keep], py[keep], z[keep]
                b = np.stack([w0[keep] / w[0], w1[keep] / w[1], w2[keep] / w[2]], 1)
                b /= b.sum(1, keepdims=True)
                a = b @ at
                shade = a[:, 0:4]
                if has_uv and tex is not None:
                    t0 = sample(tex, a[:, 4:6], wrap, d.get('point', False))
                else:
                    t0 = np.ones((len(a), 4))
                c = comb(t0, shade) if comb else t0 * shade
                if d.get('discard_negative_alpha'):
                    ok = c[:, 3] >= 0
                    px, py, z, c, a = px[ok], py[ok], z[ok], c[ok], a[ok]
                    if not len(px):
                        continue
                if mode == 'cutout':
                    ok = c[:, 3] >= alpha_ref
                    px, py, z, c, a = px[ok], py[ok], z[ok], c[ok], a[ok]
                    if not len(px):
                        continue
                rgb = np.clip(c[:, :3], 0, 1)
                if fog is not None and fog_color is not None:
                    f = np.clip(a[:, -1], 0, 1)[:, None]
                    rgb = rgb * (1 - f) + np.asarray(fog_color)[None, :] * f
                if mode == 'blend':
                    al = np.clip(c[:, 3:4], 0, 1)
                    self.color[py, px] = rgb * al + self.color[py, px] * (1 - al)
                else:
                    self.color[py, px] = rgb
                if zwrite:
                    self.depth[py, px] = z

    def image(self):
        return (np.clip(self.color, 0, 1) * 255 + 0.5).astype(np.uint8)
