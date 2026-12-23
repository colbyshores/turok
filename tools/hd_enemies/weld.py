"""Geometry of the new models, without Blender: rounded original parts, their signed distance, one welded surface.

The original actor is a set of low-poly shells, open where one hides inside the next. Each is rounded along its own vertex
normals (PN triangles: the vertices stay, the faces bulge as the shading already says), turned into a signed distance (the
sign from the winding number, which an open shell still has), and the shells of neighbouring joints are joined with a smooth
minimum. The zero surface of the result is one closed skin."""
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from scipy.spatial import cKDTree
from scipy.ndimage import gaussian_filter, label


class Shell:
    """Triangles of one node in bind space, with what the texture bake needs from the original surface."""

    def __init__(self, node, tri, uv, nrm, sect, flat, layer=0):
        # (n,3,3) (n,3,2) (n,3,3) (n,): section number; flat: the source triangles (m,3,3)
        self.node, self.tri, self.uv, self.nrm, self.sect, self.flat, self.layer = node, tri, uv, nrm, sect, flat, layer


def caps(tri):
    """Triangles that close the open edge loops of a shell (t,3,3): the originals leave out what a neighbour or the ground hides,
    and across such a hole a distance field jumps from inside to outside. Fans round each loop's middle, wound like the shell."""
    _, i = np.unique(np.round(tri.reshape(-1, 3), 3), axis=0, return_inverse=True)
    i = i.reshape(-1, 3)
    at = np.zeros((i.max() + 1, 3))
    at[i.ravel()] = tri.reshape(-1, 3)
    have = {}
    for t in i:
        for k in range(3):
            have[t[k], t[(k + 1) % 3]] = have.get((t[k], t[(k + 1) % 3]), 0) + 1
    after = {}
    for (a, b), n in have.items():
        if a != b and n > have.get((b, a), 0):
            after.setdefault(b, []).append(a)                 # the missing neighbour runs the edge the other way
    out = []
    while after:
        start = next(iter(after))
        loop, p = [start], start
        while p in after:
            q = after[p].pop()
            if not after[p]:
                del after[p]
            if q == start:
                break
            loop.append(q)
            p = q
        if len(loop) >= 3:
            c = at[loop].mean(0)
            out += [(at[a], at[b], c) for a, b in zip(loop, loop[1:] + loop[:1])]
    return np.array(out).reshape(-1, 3, 3)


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


def winding(tri, q, chunk=6000):
    """Generalized winding number of points q in a triangle soup (van Oosterom and Strackee's solid angle)."""
    out = np.empty(len(q), np.float32)
    t = tri.astype(np.float32)

    def part(s):
        p = q[s:s + chunk].astype(np.float32)
        ax, ay, az, bx, by, bz, cx, cy, cz = (t[:, k, c][None] - p[:, c][:, None] for k in range(3) for c in range(3))
        la, lb, lc = (np.sqrt(x * x + y * y + z * z) for x, y, z in ((ax, ay, az), (bx, by, bz), (cx, cy, cz)))
        num = ax * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) + az * (bx * cy - by * cx)
        den = la * lb * lc + (ax * bx + ay * by + az * bz) * lc + (bx * cx + by * cy + bz * cz) * la + (cx * ax + cy * ay + cz * az) * lb
        out[s:s + chunk] = np.arctan2(num, den).sum(1) / (2 * np.pi)

    with ThreadPoolExecutor(6) as ex:                  # numpy works outside the interpreter lock
        list(ex.map(part, range(0, len(q), chunk)))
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
    hole = caps(flat)
    tri, flat = np.concatenate([tri, hole]), np.concatenate([flat, hole])
    a, b = grid.box(tri.reshape(-1, 3).min(0), tri.reshape(-1, 3).max(0), margin)
    q = grid.points(a, b)
    d = cKDTree(surface_samples(tri, spacing)[0]).query(q, workers=6)[0]
    bulge = cKDTree(surface_samples(flat, spacing)[0]).query(surface_samples(tri, spacing)[0], workers=6)[0].max()
    inside = np.zeros(len(q), bool)

    def ask(k):                                   # some parts are stored mirrored, wound the other way: hence the abs
        near = d[k] < min(bulge, 1.5) + spacing / 2      # farther off, the two agree wherever the shell is not an open end
        for m, t in ((k[near], tri), (k[~near], flat)):
            inside[m] = np.abs(winding(t, q[m])) > 0.5

    # neighbouring points clear of the surface are on the same side of it, so a connected region is asked once, by a sample;
    # a region that leaks through a hole left open gives a mixed answer, and then each of its points is asked
    clear = d > (grid.step + spacing) / 2 + 0.05
    region = label(clear.reshape(tuple(b - a)))[0].ravel()
    by_region = np.argsort(region, kind='stable')
    for k in np.split(by_region, np.cumsum(np.bincount(region))[:-1]):
        some = k[np.linspace(0, len(k) - 1, min(len(k), 400)).astype(int)]
        if not clear[k[0]]:
            ask(k)
            continue
        ask(some)
        side = inside[some].mean()
        if min(side, 1 - side) < 0.004:
            inside[k] = side > 0.5
        else:
            ask(k)
    return tuple(slice(i, j) for i, j in zip(a, b)), np.where(inside, -d, d).reshape(tuple(b - a))


def smooth_min(a, b, k):
    """Polynomial smooth minimum: a fillet of radius about k where the surfaces meet, nothing elsewhere."""
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.minimum(a, b) - h * h * k / 4


def weld(grid, fields, k, blur, keep_points=False):
    """One distance field from (slices, values) of every shell. k: fillet radius; blur: rounding in units. keep_points: the
    rounding only fills inner corners; claws, horns and tail tips, which it would wear away, stay as they were."""
    far = 1e3
    out = np.full(grid.shape, far, np.float32)
    for at, d in fields:
        out[at] = smooth_min(out[at], d.astype(np.float32), k)
    lim = 6 * grid.step
    out = np.clip(out, -lim, lim)
    if not blur:
        return out
    soft = gaussian_filter(out, blur / grid.step)
    return np.minimum(soft, out) if keep_points else soft


def part_strangers(field, fields, joints, gap):
    """Cut a slot of about `gap` midway between two parts that touch but are far apart in the skeleton (a finger on a thigh): grown
    together, they would stretch a web when they part. fields: (node, slices, values); joints(a, b): how many joints lie between."""
    for i, (na, sa, da) in enumerate(fields):
        for nb, sb, db in fields[i + 1:]:
            if joints(na, nb) < 4:
                continue
            both = [slice(max(p.start, q.start), min(p.stop, q.stop)) for p, q in zip(sa, sb)]
            if any(s.start >= s.stop for s in both):
                continue
            a, b = (d[tuple(slice(s.start - t.start, s.stop - t.start) for s, t in zip(both, at))] for at, d in ((sa, da), (sb, db)))
            slot = np.where(np.maximum(a, b) < gap, gap / 2 - np.abs(a - b), -1e3)       # not through a third part
            field[tuple(both)] = np.maximum(field[tuple(both)], slot)
    return field


def extract(grid, field):
    """The zero surface: vertices, triangles (outward), vertex normals."""
    from skimage.measure import marching_cubes
    v, f, _, _ = marching_cubes(field, 0.0, spacing=(grid.step,) * 3)
    v += grid.lo
    p = v[f]
    if np.einsum('tk,tk->', p[:, 0], np.cross(p[:, 1], p[:, 2])) < 0:
        f = f[:, ::-1]
    return v, f


def solid_pieces(v, f, least=0.004):
    """Drop crumbs: pieces with less than `least` of the triangles. A larger loose piece is part of the actor and stays (a check
    names it). Returns the mesh, how many pieces there were and how many are left."""
    k, lab = pieces(f, len(v))
    big = np.bincount(lab[f[:, 0]], minlength=k) >= least * len(f)
    keep = big[lab]
    m = np.cumsum(keep) - 1
    return v[keep], m[f[keep[f[:, 0]]]], k, int(big.sum())


LAYER = 1e4                                          # layers lie this far apart in a fourth coordinate: no search finds another's points


def layered(p, layer):
    return np.c_[p, LAYER * np.broadcast_to(layer, len(p))]


def pieces(f, n):
    """The connected piece of each of n vertices: (count, label)."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]]])
    return connected_components(coo_matrix((np.ones(len(e)), e.T), (n, n)), directed=False)


# ---- weights ----

def diffuse_weights(v, f, labels, n_labels, radius):
    """Two bones a vertex: part labels spread over the surface by about `radius`, the two largest kept.
    Returns (bone a, bone b, share of b), a being the larger."""
    from scipy.sparse import coo_matrix, diags
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    e = np.concatenate([e, e[:, ::-1]])
    a = coo_matrix((np.ones(len(e)), e.T), (len(v), len(v))).tocsr()
    a.data[:] = 1
    a = diags(1 / np.maximum(np.asarray(a.sum(1)).ravel(), 1)) @ a
    edge = np.linalg.norm(v[e[:, 0]] - v[e[:, 1]], axis=1).mean()
    w = np.zeros((len(v), n_labels), np.float32)
    w[np.arange(len(v)), labels] = 1
    for _ in range(int(np.ceil(2 * (radius / edge) ** 2))):      # a lazy random walk: variance edge^2 / 2 a step
        w = 0.5 * w + 0.5 * (a @ w)
    order = np.argsort(-w, 1)
    wa, wb = (np.take_along_axis(w, order[:, k:k + 1], 1)[:, 0] for k in (0, 1))
    share = wb / np.maximum(wa + wb, 1e-9)
    return order[:, 0], order[:, 1], np.where(share < 0.02, 0, share)


# ---- texture bake ----

def raster_uv(uv, size):
    """Texels of a size x size image covered by uv triangles (t,3,2) in 0..1: (row, column, triangle, barycentric)."""
    rows, cols, who, bary = [], [], [], []
    p = uv * size - 0.5
    for t in range(len(p)):
        a, b, c = p[t]
        x0, y0 = np.floor(p[t].min(0)).astype(int)
        x1, y1 = np.ceil(p[t].max(0)).astype(int)
        x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, size - 1), min(y1, size - 1)
        if x1 < x0 or y1 < y0:
            continue
        x, y = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if abs(det) < 1e-9:
            continue
        v = ((x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1])) / det
        w = ((b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1])) / det
        slack = 1.0 / max(np.sqrt(abs(det)), 1)
        k = (v >= -slack) & (w >= -slack) & (v + w <= 1 + slack)
        n = int(k.sum())
        if n:
            v, w = v[k], w[k]
            rows.append(y[k]); cols.append(x[k]); who.append(np.full(n, t)); bary.append(np.stack([1 - v - w, v, w], 1))
    return np.concatenate(rows), np.concatenate(cols), np.concatenate(who), np.concatenate(bary)


def closest_on_triangles(p, tri):
    """Barycentric coordinates of the point of tri (n,3,3) nearest to p (n,3), by clamping (exact inside, near enough outside)."""
    a, ab, ac = tri[:, 0], tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]
    d = p - a
    d00, d01, d11 = (np.einsum('nk,nk->n', x, y) for x, y in ((ab, ab), (ab, ac), (ac, ac)))
    d20, d21 = np.einsum('nk,nk->n', d, ab), np.einsum('nk,nk->n', d, ac)
    den = np.maximum(d00 * d11 - d01 * d01, 1e-12)
    b = np.stack([(d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den], 1)
    b = np.maximum(np.concatenate([1 - b.sum(1, keepdims=True), b], 1), 0)
    return b / b.sum(1, keepdims=True)


class Source:
    """The original surface as the bake reads it: every shell's triangles, with a paint key per triangle."""

    def __init__(self, shells, keys, spacing, use):
        """use: per shell, which of its triangles lend their paint."""
        self.tri = np.concatenate([s.tri[m] for s, m in zip(shells, use)])
        self.uv = np.concatenate([s.uv[m] for s, m in zip(shells, use)])
        self.nrm = np.concatenate([s.nrm[m] for s, m in zip(shells, use)])
        self.key = np.concatenate([np.array(k)[s.sect[m]] for s, k, m in zip(shells, keys, use)])
        q, self.who, b = surface_samples(self.tri, spacing)
        self.tree = cKDTree(layered(q, np.concatenate([np.full(int(m.sum()), s.layer) for s, m in zip(shells, use)])[self.who]))
        self.sample_n = unit(np.einsum('pk,pkc->pc', b, self.nrm[self.who]))

    def project(self, p, n, layer=0, k=6, soft=0.35):
        """For points p with normals n: k candidate (triangle, uv, weight). Facing and nearness weigh them, so the paint of two
        parts cross-fades where they meet."""
        d, i = self.tree.query(layered(p, layer), k=k, workers=6)
        t = self.who[i]
        face = np.einsum('pkc,pc->pk', self.sample_n[i], n)
        w = np.exp(-(d - d[:, :1]) / soft) * np.clip(face + 0.3, 0.02, 1.3) ** 2
        uv = np.empty(i.shape + (2,))
        for c in range(k):
            b = closest_on_triangles(p, self.tri[t[:, c]])
            uv[:, c] = np.einsum('pj,pjc->pc', b, self.uv[t[:, c]])
        return t, uv, w / w.sum(1, keepdims=True)


def fill_gutters(img, mask):
    """Every texel outside the islands takes its nearest painted texel, so filtering and mips never see the background."""
    from scipy.ndimage import distance_transform_edt
    i = distance_transform_edt(~mask, return_distances=False, return_indices=True)
    return img[tuple(i)]


def cavity(grid, field, p, n, radii=(1.0, 2.2, 4.5)):
    """How open the surface is at p, 0..1, from the distance field along the normal (Evans' signed-distance occlusion)."""
    from scipy.ndimage import map_coordinates
    out = np.ones(len(p))
    for r in radii:
        q = (p + n * r - grid.lo) / grid.step
        d = map_coordinates(field, q.T, order=1, mode='nearest')
        out -= np.clip(1 - np.minimum(d, r) / r, 0, 1) / len(radii)
    return np.clip(out, 0, 1)
