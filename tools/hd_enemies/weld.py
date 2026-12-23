"""Geometry of the new models, without Blender: rounded original parts, their signed distance, one welded surface.

The original actor is a set of low-poly shells, open where one hides inside the next. Each is rounded along its own vertex
normals (PN triangles: the vertices stay, the faces bulge as the shading already says), turned into a signed distance (the
sign from the winding number, which an open shell still has), and the shells of neighbouring joints are joined with a smooth
minimum. The zero surface of the result is one closed skin."""
import numpy as np
from scipy.spatial import cKDTree
from scipy.ndimage import gaussian_filter


class Shell:
    """Triangles of one node in bind space, with what the texture bake needs from the original surface."""

    def __init__(self, node, tri, uv, nrm, sect, flat):
        # (n,3,3) (n,3,2) (n,3,3) (n,): section number; flat: the source triangles (m,3,3)
        self.node, self.tri, self.uv, self.nrm, self.sect, self.flat = node, tri, uv, nrm, sect, flat


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def pn_tessellate(p, n, uv, level):
    """Curved PN triangles (Vlachos et al. 2001): p, n (t,3,3), uv (t,3,2) -> the same arrays, level^2 times as many."""
    n = unit(n)
    w = lambda i, j: np.einsum('tk,tk->t', p[:, j] - p[:, i], n[:, i])[:, None]
    b = {(3, 0, 0): p[:, 0], (0, 3, 0): p[:, 1], (0, 0, 3): p[:, 2]}
    key = lambda i, j: tuple(2 * (k == i) + (k == j) for k in range(3))
    for i in range(3):
        for j in range(3):
            if i != j:
                b[key(i, j)] = (2 * p[:, i] + p[:, j] - w(i, j) * n[:, i]) / 3
    e = sum(b[key(i, j)] for i in range(3) for j in range(3) if i != j) / 6
    b[(1, 1, 1)] = e + (e - p.mean(1)) / 2
    grid = [(i, j) for i in range(level + 1) for j in range(level + 1 - i)]
    at = {g: k for k, g in enumerate(grid)}
    bary = np.array([[i, j, level - i - j] for i, j in grid]) / level
    fact = {0: 1, 1: 1, 2: 2, 3: 6}
    pos = sum(6 / (fact[k[0]] * fact[k[1]] * fact[k[2]]) * (bary ** np.array(k)).prod(1)[None, :, None] * c[:, None]
              for k, c in b.items())
    nn = unit(np.einsum('gk,tkc->tgc', bary, n))
    tt = np.einsum('gk,tkc->tgc', bary, uv)
    tris = [(at[i, j], at[i + 1, j], at[i, j + 1]) for i in range(level) for j in range(level - i)]
    tris += [(at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]) for i in range(level) for j in range(level - i - 1)]
    # bary index 0 belongs to vertex 0 (i), so (i, j, k) keeps the winding of the source triangle
    tris = np.array(tris)
    return tuple(a[:, tris].reshape(-1, 3, a.shape[-1]) for a in (pos, nn, tt))


def winding(tri, q, chunk=4000):
    """Generalized winding number of points q in a triangle soup (van Oosterom and Strackee's solid angle)."""
    out = np.empty(len(q), np.float32)
    t = tri.astype(np.float32)
    for s in range(0, len(q), chunk):
        a, b, c = (t[None, :, k] - q[s:s + chunk, None].astype(np.float32) for k in range(3))
        la, lb, lc = (np.linalg.norm(v, axis=2) for v in (a, b, c))
        num = np.einsum('ptk,ptk->pt', a, np.cross(b, c))
        den = la * lb * lc + np.einsum('ptk,ptk->pt', a, b) * lc + np.einsum('ptk,ptk->pt', b, c) * la \
            + np.einsum('ptk,ptk->pt', c, a) * lb
        out[s:s + chunk] = np.arctan2(num, den).sum(1) / (2 * np.pi)
    return out


def surface_samples(tri, spacing):
    """Points spread over the triangles about `spacing` apart, with their triangle and barycentric coordinates."""
    area = np.linalg.norm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]), axis=1) / 2
    n = np.maximum(1, np.ceil(area / spacing ** 2 * 1.5)).astype(int)
    who = np.repeat(np.arange(len(tri)), n)
    k = np.concatenate([np.arange(m) for m in n]) + 0.5
    # a low-discrepancy sequence folded into the triangle: even cover, and the same points on every run
    u, v = (k * 0.7548776662466927) % 1, (k * 0.5698402909980532) % 1
    f = u + v > 1
    u[f], v[f] = 1 - u[f], 1 - v[f]
    bary = np.stack([1 - u - v, u, v], 1)
    return np.einsum('pk,pkc->pc', bary, tri[who]), who, bary


class Grid:
    def __init__(self, lo, hi, step):
        self.lo, self.step = np.asarray(lo, float), step
        self.shape = tuple(np.ceil((np.asarray(hi) - lo) / step).astype(int) + 1)

    def points(self, a, b):
        ax = [self.lo[k] + self.step * np.arange(a[k], b[k]) for k in range(3)]
        return np.stack(np.meshgrid(*ax, indexing='ij'), -1).reshape(-1, 3)

    def box(self, lo, hi, margin):
        a = np.clip(np.floor((lo - margin - self.lo) / self.step).astype(int), 0, self.shape)
        b = np.clip(np.ceil((hi + margin - self.lo) / self.step).astype(int) + 1, 0, self.shape)
        return a, b


def shell_distance(grid, tri, flat, margin, spacing):
    """Signed distance of one shell on the grid cells around it: (slices, values). Negative inside.
    tri is the rounded shell, flat the source triangles it was rounded from. The two differ only near the surface, so only
    there the (sixteen times more expensive) rounded shell decides the side."""
    a, b = grid.box(tri.reshape(-1, 3).min(0), tri.reshape(-1, 3).max(0), margin)
    q = grid.points(a, b)
    d = cKDTree(surface_samples(tri, spacing)[0]).query(q, workers=6)[0]
    bulge = cKDTree(surface_samples(flat, spacing)[0]).query(surface_samples(tri, spacing)[0], workers=6)[0].max()
    inside = winding(flat, q) > 0.5
    near = d < bulge + spacing
    inside[near] = winding(tri, q[near]) > 0.5
    return tuple(slice(i, j) for i, j in zip(a, b)), np.where(inside, -d, d).reshape(tuple(b - a))


def smooth_min(a, b, k):
    """Polynomial smooth minimum: a fillet of radius about k where the surfaces meet, nothing elsewhere."""
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.minimum(a, b) - h * h * k / 4


def weld(grid, fields, k, blur):
    """One distance field from (slices, values) of every shell. k: fillet radius; blur: rounding in units."""
    far = 1e3
    out = np.full(grid.shape, far, np.float32)
    for at, d in fields:
        out[at] = smooth_min(out[at], d.astype(np.float32), k)
    lim = 6 * grid.step
    out = np.clip(out, -lim, lim)
    return gaussian_filter(out, blur / grid.step) if blur else out


def extract(grid, field):
    """The zero surface: vertices, triangles (outward), vertex normals."""
    from skimage.measure import marching_cubes
    v, f, _, _ = marching_cubes(field, 0.0, spacing=(grid.step,) * 3)
    v += grid.lo
    p = v[f]
    if np.einsum('tk,tk->', p[:, 0], np.cross(p[:, 1], p[:, 2])) < 0:
        f = f[:, ::-1]
    return v, f


def largest_piece(v, f):
    """Drop everything not connected to the biggest piece; returns the mesh and how many pieces there were."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    n = len(v)
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]]])
    k, lab = connected_components(coo_matrix((np.ones(len(e)), e.T), (n, n)), directed=False)
    keep = lab == np.bincount(lab).argmax()
    m = np.cumsum(keep) - 1
    return v[keep], m[f[keep[f[:, 0]]]], k
