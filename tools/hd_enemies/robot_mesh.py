"""The hard-surface kit of the robot builder: carriers measured from the original, and the parts that are put on them.

A robot is a list of parts, each on one bone (plates, rods, joints) or blended over two (rings, cables, bellows). A part is closed,
or its open rim is sunk into another part, where nobody can look behind it (check_robot.py proves that). Every part is made anew for each level of detail from the same description, with fewer stations and segments: nothing is decimated, so
edges stay edges. A part knows its texture rectangle in its own units, so the levels that share a texture share its layout.

Coordinates in a recipe are those of the node the part hangs on, of the LEFT limb; Kit.side(-1) makes the right one."""
import contextlib
import numpy as np


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def arr(p):
    return np.asarray(p, float)


class Carrier:
    """The outline of original geometry round an axis, as a radius over (angle, height): smooth where the facets faked a curve.
    Views turn a point of a flat drawing into a place on it, so a plate's outline can be read off a picture of the original."""
    N = 288

    def __init__(self, tri, axis, lo, hi, soft=14.0, along=0.8, grow=1.0, step=0.25, axis_at=None):
        """soft: smoothing round the axis in degrees; along: along it in units; axis_at: [(height, p, q)] where the axis runs."""
        self.axis = 'xyz'.index(axis)
        self.o = [k for k in range(3) if k != self.axis]
        self.y = np.arange(lo, hi + step / 2, step)
        self.th = np.arange(self.N) * 2 * np.pi / self.N
        d = np.stack([np.cos(self.th), np.sin(self.th)], 1)
        e = np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]])
        r, c = np.full((len(self.y), self.N), np.nan), np.zeros((len(self.y), 2))
        for i, y in enumerate(self.y):
            cross = (e[:, 0, self.axis] - y) * (e[:, 1, self.axis] - y) < 0
            if not cross.any():
                continue
            t = tri[(tri[..., self.axis].min(1) < y) & (tri[..., self.axis].max(1) > y)]
            seg = []
            for q in t:
                p = [q[a] + (q[b] - q[a]) * (y - q[a][self.axis]) / (q[b][self.axis] - q[a][self.axis])
                     for a, b in ((0, 1), (1, 2), (2, 0)) if (q[a][self.axis] - y) * (q[b][self.axis] - y) < 0]
                if len(p) == 2:
                    seg.append([p[0][self.o], p[1][self.o]])
            if not seg:
                continue
            s = arr(seg)
            c[i] = [np.interp(y, [a[0] for a in axis_at], [a[k] for a in axis_at]) for k in (1, 2)] if axis_at else (s.min((0, 1)) + s.max((0, 1))) / 2
            a, b = s[:, 0] - c[i], s[:, 1] - s[:, 0]                      # ray d * r meets a + b * u
            det = d[:, None, 0] * -b[None, :, 1] + d[:, None, 1] * b[None, :, 0]
            with np.errstate(divide='ignore', invalid='ignore'):
                rr = (a[None, :, 0] * -b[None, :, 1] + a[None, :, 1] * b[None, :, 0]) / det
                u = (d[:, None, 0] * a[None, :, 1] - d[:, None, 1] * a[None, :, 0]) / det
            rr = np.where((u >= -1e-6) & (u <= 1 + 1e-6) & (rr > 0), rr, -1).max(1)
            r[i] = np.where(rr > 0, rr, np.nan)
        for i in range(len(r)):                                              # a hole in the original is closed
            bad = np.isnan(r[i])
            if bad.any() and not bad.all():
                r[i, bad] = np.interp(self.th[bad], self.th[~bad], r[i, ~bad], period=2 * np.pi)
        ok = np.nonzero(~np.isnan(r).any(1))[0]
        for a in (r.T, c.T):
            for col in a:
                col[:] = np.interp(self.y, self.y[ok], col[ok])
        from scipy.ndimage import gaussian_filter1d
        area = (r ** 2).mean(1, keepdims=True)
        r = gaussian_filter1d(r, soft / 360 * self.N, axis=1, mode='wrap')
        r *= np.sqrt(area / (r ** 2).mean(1, keepdims=True))                 # rounding the corners off would shrink it
        self.r = gaussian_filter1d(r, along / step, axis=0, mode='nearest') * grow
        self.c = gaussian_filter1d(c, along / step, axis=0, mode='nearest')

    def _row(self, y):
        k = np.clip((arr(y) - self.y[0]) / (self.y[1] - self.y[0]), 0, len(self.y) - 1.001)
        return k.astype(int), k - k.astype(int)

    def point(self, th, y):
        """The surface at these angles (radians) and heights, (n, 3)."""
        i, f = self._row(y)
        a = np.mod(arr(th), 2 * np.pi) / (2 * np.pi) * self.N
        j, g = a.astype(int) % self.N, a - a.astype(int)
        r = sum(wi * wj * self.r[np.minimum(i + di, len(self.y) - 1), (j + dj) % self.N]
                for di, wi in ((0, 1 - f), (1, f)) for dj, wj in ((0, 1 - g), (1, g)))
        c = self.c[i] * (1 - f)[..., None] + self.c[np.minimum(i + 1, len(self.y) - 1)] * f[..., None]
        out = np.empty(np.shape(r) + (3,))
        out[..., self.axis] = y
        out[..., self.o[0]] = c[..., 0] + r * np.cos(th)
        out[..., self.o[1]] = c[..., 1] + r * np.sin(th)
        return out

    def at(self, th, y):
        """(point, outward normal)"""
        th, y = np.broadcast_arrays(arr(th), arr(y))
        e, h = 0.03, 0.3
        p = self.point(th, y)
        a = self.point(th + e, y) - self.point(th - e, y)
        b = self.point(th, np.minimum(y + h, self.y[-1])) - self.point(th, np.maximum(y - h, self.y[0]))
        n = unit(np.cross(a, b))
        out = p.copy()
        out[..., self.axis] = 0
        mid = np.zeros_like(p)
        i, _ = self._row(y)
        mid[..., self.o[0]], mid[..., self.o[1]] = self.c[i, 0], self.c[i, 1]
        return p, n * np.where(np.einsum('...k,...k->...', n, out - mid) < 0, -1, 1)[..., None]

    def view(self, view, q):
        """(point, normal) for drawing points q (n, 2). view: 'wrap' = (degrees, height), or a direction such as '-z' or '+x':
        q is the other axis' coordinate and the height, looked at from that side."""
        q = arr(q)
        if view == 'wrap':
            return self.at(np.radians(q[:, 0]), q[:, 1])
        k = self.o.index('xyz'.index(view[1]))
        s = -1 if view[0] == '-' else 1
        fine = np.arange(0, 2 * np.pi, 2 * np.pi / 1440)
        out = np.empty(len(q))
        for n, (x, y) in enumerate(q):
            p = self.point(fine, np.full(len(fine), y))
            across, deep = p[:, self.o[1 - k]], p[:, self.o[k]] * s
            d = across - x
            hit = np.nonzero(d * np.roll(d, -1) <= 0)[0]
            if len(hit):
                j = hit[np.argmax(deep[hit])]
                e = np.roll(d, -1)[j] - d[j]
                out[n] = fine[j] + (0 if abs(e) < 1e-9 else -d[j] / e) * (fine[1] - fine[0])
            else:
                out[n] = fine[np.argmin(np.abs(d) - 1e-3 * deep)]
        return self.at(out, q[:, 1])


def outline(points, n, soft=0.0):
    """A closed outline with n points, evenly spaced but for its corners, which are kept (soft = 0) or rounded by `soft` units."""
    p = arr(points)
    if soft > 0:
        out = []
        for i in range(len(p)):
            a, b, c = p[i - 1], p[i], p[(i + 1) % len(p)]
            u, v = a - b, c - b
            r = min(soft, 0.45 * np.linalg.norm(u), 0.45 * np.linalg.norm(v))
            s, e = b + unit(u) * r, b + unit(v) * r
            for t in (0, 0.33, 0.67, 1):
                out.append((1 - t) ** 2 * s + 2 * t * (1 - t) * b + t * t * e)
        p = arr(out)
    seg = np.linalg.norm(np.roll(p, -1, 0) - p, axis=1)
    if n >= len(p):                                                           # split the longest sides
        cuts = np.ones(len(p), int)
        while cuts.sum() < n:
            cuts[np.argmax(seg / cuts)] += 1
        return np.concatenate([p[i] + (p[(i + 1) % len(p)] - p[i]) * (np.arange(k) / k)[:, None] for i, k in enumerate(cuts)])
    keep = list(range(len(p)))
    while len(keep) > n:                                                      # drop the point that matters least
        q = p[keep]
        a, c = np.roll(q, 1, 0) - q, np.roll(q, -1, 0) - q
        keep.pop(int(np.argmin(np.abs(a[:, 0] * c[:, 1] - a[:, 1] * c[:, 0]))))
    return p[keep]


def inset(p, d):
    """A closed outline moved inward by d, corner by corner."""
    a, b = unit(p - np.roll(p, 1, 0)), unit(np.roll(p, -1, 0) - p)
    turn = np.sign(np.sum(p[:, 0] * np.roll(p[:, 1], -1) - p[:, 1] * np.roll(p[:, 0], -1)))
    na, nb = np.stack([-a[:, 1], a[:, 0]], 1) * turn, np.stack([-b[:, 1], b[:, 0]], 1) * turn
    m = unit(na + nb)
    return p + m * (d / np.maximum((m * na).sum(1), 0.5))[:, None]


def grid_faces(rows, cols, closed):
    """Triangles of a grid of points, row by row; closed: the last column joins the first. Corners as (row, column)."""
    f = []
    for i in range(rows - 1):
        for j in range(cols if closed else cols - 1):
            a, b, c, d = (i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)
            f += [(a, b, c), (a, c, d)]
    return f


def facing(v, f, uv, out):
    """The triangles turned over together if most of them look against `out`."""
    n = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    return (f[:, ::-1], uv[:, ::-1]) if np.einsum('ij,ij->', n, out) < 0 else (f, uv)


class Part:
    """One part: v (n, 3) in bind space, f, uv per corner in units of its rectangle `size`, bone a and b with the share of b."""
    __slots__ = ('name', 'node', 'material', 'v', 'f', 'uv', 'size', 'a', 'b', 'w', 'group', 'crease', 'scale', 'rim')


class Kit:
    """Makes a robot at one level: 0 PC, 1 3DS close, 2 3DS mid. Recipes say pick(pc, close, mid) for a count, and give a part that
    is not worth its triangles further away `upto`: the last level that has it (its look stays, in the texture)."""

    def __init__(self, level, bind, original, groups, right, flip={}):
        """bind: node matrices; original(node, sections): triangles; groups(material, node): texture group; right: left node -> right
        node; flip: left node -> the axis its right one is mirrored on, where that is not x"""
        self.flip = flip
        self.seam = False                                                    # hulls of all levels are cut open in front (hull)
        self.level, self.bind, self.original, self.groups, self.right = level, bind, original, groups, right
        self.parts, self.s, self.carriers, self.marks = [], 1, {}, []
        self.tag = ''                                                        # before the names: a right limb that is not the left one's twin

    def pick(self, *n):
        return n[min(self.level, len(n) - 1)]

    @contextlib.contextmanager
    def side(self, s):
        self.s = s
        yield
        self.s = 1

    def node(self, n):
        return n if self.s > 0 else self.right.get(n, n)

    def mirror(self, n):
        m = np.ones(3)
        m[self.flip.get(n, 0)] = self.s
        return m

    def world(self, n, p):
        """Points of (left) node n in bind space."""
        m = self.bind[self.node(n)]
        return (arr(p) * self.mirror(n)) @ m[:3, :3] + m[3, :3]

    def pivot(self, child, parent):
        """Where the joint of a child sits, in its parent's (left) coordinates."""
        m = self.bind[self.node(child)] @ np.linalg.inv(self.bind[self.node(parent)])
        return m[3, :3] * self.mirror(parent)

    def carrier(self, name, node, axis, lo, hi, sections=None, **k):
        if name not in self.carriers:
            self.carriers[name] = Carrier(self.original(node, sections), axis, lo, hi, **k)
        return self.carriers[name]

    def add(self, name, node, material, v, f, uv, size, out, flex=None, crease=34.0, scale=1.0, bind=False, rim=True):
        """v in node coordinates (bind=True: already in bind space); out: per triangle a direction it should face.
        flex: (other node, share of it per vertex). rim: painted darker toward its edges, as a plate is."""
        p, name = Part(), self.tag + name
        v, f, uv = arr(v), np.asarray(f, int).reshape(-1, 3), arr(uv).reshape(-1, 3, 2)
        p.name, p.material, p.size, p.crease, p.scale, p.rim = name, material, size, crease, scale, rim
        p.node = self.node(node)
        f, uv = facing(v, f, uv, out)
        w = v if bind else self.world(node, v)
        if self.s < 0 and not bind:
            f, uv = f[:, ::-1], uv[:, ::-1]
        _, inv = np.unique(np.round(w / 1e-4).astype(np.int64), axis=0, return_inverse=True)      # what lies together is one vertex
        inv = inv.reshape(-1)
        first = np.full(inv.max() + 1, -1)
        first[inv[::-1]] = np.arange(len(inv))[::-1]
        g = inv[f]
        ok = (g[:, 0] != g[:, 1]) & (g[:, 1] != g[:, 2]) & (g[:, 2] != g[:, 0])
        p.v, p.f, p.uv = w[first], g[ok], uv[ok]
        share = np.zeros(len(w)) if flex is None else arr(flex[1])
        p.w = np.clip(share[first], 0, 1)
        p.a, p.b = np.full(len(p.v), p.node), np.full(len(p.v), p.node if flex is None else self.node(flex[0]))
        swap = p.w > 0.5
        p.a[swap], p.b[swap], p.w[swap] = p.b[swap], p.a[swap].copy(), 1 - p.w[swap]
        p.group = self.groups(material, node)
        self.parts.append(p)
        return p

    # ---- parts ----

    def rings(self, name, node, material, rings, ends=(True, True), sheet=False, around=None, **k):
        """A skin over a stack of rings (r, n, 3); ends: which of the two are closed. sheet: the rings are open strips, whose
        long edges lie inside another part. The rectangle is its length by its girth; around: where in the girth each point of a ring
        lies, 0..1, if not where it lies in its own."""
        r = arr(rings)
        core = np.repeat(r.mean(1, keepdims=True), r.shape[1], 1)
        if sheet:                                                            # the strip's middle lies below it
            core = np.repeat((r[:, :1] + r[:, -1:]) / 2, r.shape[1], 1)
        else:
            r = np.concatenate([core[:1]] * ends[0] + [r] + [core[-1:]] * ends[1])
            core = np.concatenate([core[:1]] * ends[0] + [core] + [core[-1:]] * ends[1])
        rows, n = r.shape[:2]
        closed = r if sheet else np.concatenate([r, r[:, :1]], 1)
        girth = np.linalg.norm(np.diff(closed, axis=1), axis=2)
        length = np.r_[0, np.cumsum(np.linalg.norm(np.diff(r, axis=0), axis=2).mean(1))]
        wide = girth.sum(1).max()
        across = np.cumsum(np.c_[np.zeros(rows), girth / np.maximum(girth.sum(1, keepdims=True), 1e-9)], 1) * wide
        if around is not None:
            across = np.repeat(np.r_[around, 1.0][None] * wide, rows, 0)
        across[girth.sum(1) < 1e-6] = np.linspace(0, wide, closed.shape[1])
        t = np.array(grid_faces(rows, n, not sheet))
        f = t[..., 0] * n + t[..., 1] % n
        uv = np.stack([across[t[..., 0], t[..., 1]], length[t[..., 0]]], 2)
        v = r.reshape(-1, 3)
        out = v[f].mean(1) - core.reshape(-1, 3)[f].mean(1)
        if sheet and all(ends):                                              # and its two ends, in the texture of the strip's first and last step
            fan = np.array([(0, j, j + 1) for j in range(1, n - 1)])
            f, uv = facing(v, f, uv, out)
            for row, away in ((0, r[0] - r[1]), (rows - 1, r[-1] - r[-2])):
                away = np.repeat(away.mean(0, keepdims=True), len(fan), 0)
                g, guv = facing(v, fan + row * n, np.stack([across[row][fan], np.full(fan.shape, length[row])], 2), away)
                f, uv, out = np.concatenate([f, g]), np.concatenate([uv, guv]), np.concatenate([out, away])
        return self.add(name, node, material, v, f, uv, (wide, length[-1]), out, **k)

    def hull(self, name, node, material, carrier, stations, seg, out=0.0, **k):
        """The carrier's own surface. stations: heights, or (height, offset outward); seg points round it, where its outline turns
        most when they are few."""
        st = [(s, 0.0) if np.isscalar(s) else s for s in stations]
        th = np.radians(-90) + np.arange(seg) * 2 * np.pi / seg
        if seg < 12:
            r = carrier.r[(carrier.y >= st[0][0]) & (carrier.y <= st[-1][0]) | (carrier.y >= st[-1][0]) & (carrier.y <= st[0][0])].mean(0)[::4]
            a = carrier.th[::4]
            p = np.stack([np.cos(a), np.sin(a)], 1) * r[:, None]
            q = outline(p, seg)
            th = np.arctan2(q[:, 1], q[:, 0])
        if self.seam:                                                        # so that levels which share a picture agree on it
            th = np.mod(th + np.pi / 2 + 1e-9, 2 * np.pi)
            th = np.r_[0, np.sort(np.delete(th, np.argmin(np.minimum(th, 2 * np.pi - th))))]
            inside = (carrier.y >= min(s[0] for s in st)) & (carrier.y <= max(s[0] for s in st))
            r = np.roll(carrier.r[inside].mean(0), carrier.N // 4)
            p = np.stack([np.cos(carrier.th), np.sin(carrier.th)], 1) * r[:, None]
            go = np.r_[0, np.cumsum(np.linalg.norm(np.roll(p, -1, 0) - p, axis=1))]
            k['around'] = np.interp(th, np.r_[carrier.th, 2 * np.pi], go / go[-1])
            th = th - np.pi / 2
        rings = []
        for y, d in st:
            p, n = carrier.at(th, np.full(seg, float(y)))
            n[:, carrier.axis] = 0
            rings.append(p + unit(n) * (d + out))
        return self.rings(name, node, material, rings, **k)

    def plate(self, name, node, material, carrier, view, points, n, high=0.8, bevel=0.35, bulge=0.0, deep=0.6, rows=2, soft=0.0, mid=None, dish=0.0, **k):
        """A plate on the carrier: its outline drawn in `view`, `high` above the surface, its edge bevelled, its face domed by
        `bulge`; dish: the face sunk in that far behind a rim. Its rim is `deep` below the surface."""
        o = outline(points, n, soft)
        c = o.mean(0) if mid is None else arr(mid)
        aim = [(o, -deep), (o, max(high - bevel, 0.05)), (inset(o, bevel), high)] if self.level == 0 else [(o, -deep), (inset(o, bevel), high)]
        if dish:
            aim += [(inset(o, 2.2 * bevel), high), (inset(o, 3.0 * bevel), high - dish)]
        last, base = aim[-1]
        for i in range(1, rows):
            t = i / rows
            aim.append((last + (c - last) * t, base + bulge * (1 - (1 - t) ** 2)))
        aim.append((np.repeat(c[None], len(o), 0), base + bulge))
        rings = []
        for q, h in aim:
            p, nn = carrier.view(view, q)
            rings.append(p + nn * h)
        v = np.stack(rings)
        # the picture: every point as far from the middle as it is on the plate, so a plate that wraps round is not squeezed
        far = np.cumsum(np.linalg.norm(np.diff(v[::-1], axis=0), axis=2), 0)[::-1]
        way = o - c
        if view == 'wrap':
            way = way * [np.radians(1) * carrier.r.mean(), 1]
        flat = np.concatenate([unit(way)[None] * far[..., None], np.zeros((1, len(o), 2))])
        flat -= flat.reshape(-1, 2).min(0)
        size = np.ptp(flat.reshape(-1, 2), 0)
        m = v.shape[1]
        t = np.array(grid_faces(len(v), m, True))
        f, uv = t[..., 0] * m + t[..., 1] % m, flat[t[..., 0], t[..., 1] % m]
        up = np.broadcast_to(carrier.view(view, c[None])[1], (len(f), 3))
        return self.add(name, node, material, v.reshape(-1, 3), f, uv, tuple(size), up, **k)

    def sweep(self, name, node, material, path, profile, normals=None, closed=False, taper=0.0, widths=None, share=None, sheet=False, ends=(True, True), **k):
        """A profile [(side, up)] carried along a path (n, 3). sheet: the profile is an open line whose two ends lie inside the ground. normals: which way is up along it; taper: the ends run out over that
        many points; share: (other node, share of it along the path) makes it a cable that bends between two bones."""
        p = arr(path)
        m = len(p)
        t = np.roll(p, -1, 0) - np.roll(p, 1, 0) if closed else np.gradient(p, axis=0)
        t = unit(t)
        if normals is None:                                                 # carried along without twist
            u = np.empty_like(p)
            u[0] = unit(np.cross(t[0], [0.31, 0.77, 0.55]))
            for i in range(1, m):
                u[i] = unit(u[i - 1] - t[i] * (u[i - 1] @ t[i]))
        else:
            u = unit(arr(normals) - t * np.einsum('ij,ij->i', arr(normals), t)[:, None])
        s = np.cross(t, u)
        q = arr(profile)
        w = np.ones(m) if widths is None else arr(widths)
        if taper and not closed:
            w = w * np.clip((np.minimum(np.arange(m), np.arange(m)[::-1]) + 0.35) / taper, 0, 1)
        rings = p[:, None] + (s[:, None] * q[None, :, :1] + u[:, None] * q[None, :, 1:]) * w[:, None, None]
        if closed:
            rings = np.concatenate([rings, rings[:1]])
        flex = None
        if share is not None:
            along = np.r_[[share[1][0]] * ends[0], share[1], [share[1][-1]] * ends[1]]
            flex = (share[0], np.repeat(along, len(q)))
        return self.rings(name, node, material, rings, ends=(False, False) if closed else ends, sheet=sheet, flex=flex, **k)

    def lathe(self, name, node, material, origin, axis, profile, seg, squash=(1, 1), turn=0.0, up=None, **k):
        """A turned part: profile [(along the axis, radius)]. seg = 4 makes a block; squash stretches its two cross axes."""
        d = unit(arr(axis))
        h = arr(up) if up is not None else ([0, 0, 1.0] if abs(d[2]) < 0.8 else [1.0, 0, 0])
        x = unit(np.cross(h, d))
        z = np.cross(d, x)
        th = np.radians(turn) + np.arange(seg) * 2 * np.pi / seg
        rings = [arr(origin) + d * t + (x * np.cos(th)[:, None] * squash[0] + z * np.sin(th)[:, None] * squash[1]) * r for t, r in profile]
        return self.rings(name, node, material, rings, rim=False, **k)

    def ball(self, name, node, material, at, r, seg, rows, axis=(0, 1, 0), **k):
        a = np.linspace(0, np.pi, rows + 1)[1:-1]
        return self.lathe(name, node, material, at, axis, [(-r, 0.001)] + [(-r * np.cos(x), r * np.sin(x)) for x in a] + [(r, 0.001)], seg, crease=80, **k)

    def block(self, name, node, material, at, size, bevel=0.25, x=(1, 0, 0), y=(0, 1, 0), taper=(1, 1), edges='all', **k):
        """A box; size (x, y, z), taper: how much narrower its y end is in x and z; edges bevelled: 'all', 'long' (along y), 'none'."""
        x, y = unit(arr(x)), unit(arr(y))
        z = np.cross(x, y)
        sx, sy, sz = (0.5 * s for s in size)
        if edges == 'none':
            q = arr([(-1, -1), (1, -1), (1, 1), (-1, 1)]) * [sx, sz]
            stations = [(-sy, 0), (sy, 0)]
        else:
            b = min(bevel, 0.4 * min(sx, sz, sy) * 2)
            q = arr([(-sx + b, -sz), (sx - b, -sz), (sx, -sz + b), (sx, sz - b), (sx - b, sz), (-sx + b, sz), (-sx, sz - b), (-sx, -sz + b)])
            stations = [(-sy, b), (-sy + b, 0), (sy - b, 0), (sy, b)] if edges == 'all' else [(-sy, 0), (sy, 0)]
        rings = []
        for h, d in stations:
            t = (h + sy) / (2 * sy)
            s = [1 + (taper[0] - 1) * t, 1 + (taper[1] - 1) * t]
            e = q - np.sign(q) * np.minimum(np.abs(q), d) if d else q
            rings.append(arr(at) + (x * e[:, :1] * s[0] + z * e[:, 1:] * s[1]) + y * h)
        return self.rings(name, node, material, rings, **{'crease': 20 if edges == 'all' else 30, **k})

    def cable(self, name, a, b, material, r, n, seg, sag=(0, 0, 0), rings=0, lead=0.3, **k):
        """From (node, point) to (node, point), bulging by sag (in the first node's directions). It bends over both bones."""
        pa, pb = self.world(a[0], a[1]), self.world(b[0], b[1])
        m = self.bind[self.node(a[0])][:3, :3]
        bow = (arr(sag) * self.mirror(a[0])) @ m
        t = np.linspace(0, 1, n)
        path = pa + (pb - pa) * t[:, None] + bow * (4 * t * (1 - t))[:, None]
        w = np.clip((t - lead) / (1 - 2 * lead), 0, 1)
        w = w * w * (3 - 2 * w)
        th = np.arange(seg) * 2 * np.pi / seg
        width = 1 + (rings * (np.arange(n) % 2) if rings else 0) * np.ones(n)
        return self.sweep(name, a[0], material, path, np.stack([np.cos(th), np.sin(th)], 1) * r, widths=width, share=(b[0], w), ends=(False, False), bind=True, **k)

    # ---- drawn on, not modelled ----

    def mark(self, kind, node, carrier, view, points, r, lift=0.5):
        """A 'seam' (or a bright 'line') along a drawn line or a 'bolt' at every point, r units wide, for the paint of whatever part of the node is there."""
        if self.level == 0:
            q = arr(points)
            if kind != 'bolt':
                q = np.concatenate([a + (b - a) * np.linspace(0, 1, 5)[:, None] for a, b in zip(q[:-1], q[1:])])
            p, n = carrier.view(view, q)
            self.marks.append((self.node(node), kind, self.world(node, p + n * lift), n, r))

    # ---- the finished level ----

    def mesh(self):
        """All parts in one: v, f, uv (corner, in units), part index per triangle, and per vertex bones and share."""
        v, f, uv, pi, a, b, w, n = [], [], [], [], [], [], [], 0
        for i, p in enumerate(self.parts):
            v.append(p.v); f.append(p.f + n); uv.append(p.uv); a.append(p.a); b.append(p.b); w.append(p.w)
            pi.append(np.full(len(p.f), i))
            n += len(p.v)
        return tuple(np.concatenate(x) for x in (v, f, uv, pi, a, b, w))


def corner_normals(v, f, crease):
    """One normal per corner (n, 3, 3): the faces round a vertex that turn less than `crease` degrees (one number per triangle)
    are smoothed together, by area, so a broad face stays flat and its bevel carries the light."""
    fn = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    un = unit(fn)
    order = np.argsort(f.reshape(-1), kind='stable')
    vert, tri = f.reshape(-1)[order], order // 3
    out = np.empty((len(f) * 3, 3))
    cos = np.cos(np.radians(crease))
    start = np.r_[0, np.nonzero(np.diff(vert))[0] + 1, len(vert)]
    for s, e in zip(start[:-1], start[1:]):
        t = tri[s:e]
        k = un[t] @ un[t].T > cos[t][:, None]
        out[order[s:e]] = k.astype(float) @ fn[t]
    bad = np.linalg.norm(out, axis=1) < 1e-9
    out[bad] = np.repeat(un, 3, 0)[bad]
    return unit(out).reshape(-1, 3, 3)
