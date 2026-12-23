"""Animals too simple to weld: a clean new body, scripted from the original's own cross-sections.

The deer, the monkey, the boar, the bird and the fish are a hundred flat triangles or fewer: boxes with missing sides, single
triangles for ears and wings. Rounding and welding those shells keeps their edges and their holes. Here each part is cut into
slices along its axis. A slice's outline (its hull, so a missing side does not matter), as a radius per direction and with the
corners smoothed off, is one ring of a new tube through the same joints with the same silhouette. Tubes are always closed, and
neighbours melt into one surface at the joints."""
import numpy as np
from scipy.ndimage import gaussian_filter1d, map_coordinates
from scipy.spatial import cKDTree, ConvexHull, QhullError
import weld

ANGLES, RINGS = 48, 40


def outline(at, least):
    """The hull of slice points (n,2) as (middle, half-widths, radius per direction where the half-widths count as 1)."""
    lo, hi = at.min(0), at.max(0)
    mid, half = (lo + hi) / 2, np.maximum((hi - lo) / 2, least)
    p = (at - mid) / half
    a = np.arange(ANGLES) * 2 * np.pi / ANGLES
    try:
        h = ConvexHull(p)
    except (QhullError, ValueError):                                    # a line: a flat triangle's slice
        return mid, half, np.ones(ANGLES)
    way = np.c_[np.cos(a), np.sin(a)] @ h.equations[:, :2].T            # distance to each side along each direction
    gap = np.maximum(-h.equations[:, 2], 0.05)
    return mid, half, np.where(way > 1e-6, gap / np.maximum(way, 1e-6), 1e9).min(1)


def loose_pieces(tri):
    """The triangles (t,3,3) in connected groups."""
    _, i = np.unique(np.round(tri.reshape(-1, 3), 2), axis=0, return_inverse=True)
    f = i.reshape(-1, 3)
    lab = weld.pieces(f, f.max() + 1)[1][f[:, 0]]
    return [tri[lab == k] for k in np.unique(lab)]


class Tube:
    """axis: 'x', 'y', 'z' or a direction (bind space); None = the part's own long axis. corners: how far a corner is smoothed
    off, in degrees round the tube. round_ends: how much of each end closes like an egg, in half-widths. trim: the share of the
    length at each end whose slices do not count (a limb's box is cut off askew there). least: smallest half-width. pivot: the
    joint it hangs on, which makes its far end the second one."""

    def __init__(self, tri, axis=None, corners=20, round_ends=(0.7, 0.7), least=0.6, along=0.05, trim=0.16, pivot=None):
        pts = tri.reshape(-1, 3)
        self.o = pts.mean(0)
        if axis is None:
            axis = np.linalg.svd(pts - self.o, full_matrices=False)[2][0]
        elif isinstance(axis, str):
            axis = np.eye(3)['xyz'.index(axis)]
        self.axis = weld.unit(np.asarray(axis, float))
        if pivot is not None and (self.o - pivot) @ self.axis < 0:
            self.axis = -self.axis
        up = np.eye(3)[2 if abs(self.axis[2]) < 0.8 else 1]
        self.u = weld.unit(np.cross(self.axis, up))
        self.v = np.cross(self.u, self.axis)
        p = np.stack([(tri - self.o) @ x for x in (self.axis, self.u, self.v)], -1)
        self.t0, self.t1 = p[..., 0].min(), p[..., 0].max()
        want = np.linspace(self.t0, self.t1, RINGS)
        rings = []
        for s in np.clip(want, *(np.array([self.t0, self.t1]) + (self.t1 - self.t0) * max(trim, 0.004) * np.array([1, -1]))):
            at = []
            for j, k in ((0, 1), (1, 2), (2, 0)):
                d0, d1 = p[:, j, 0] - s, p[:, k, 0] - s
                m = d0 * d1 < 0
                w = (d0[m] / (d0[m] - d1[m]))[:, None]
                at.append(p[m, j, 1:] * (1 - w) + p[m, k, 1:] * w)
            at = np.concatenate(at)
            rings.append(outline(at, least) if len(at) > 1 else rings[-1])
        even = lambda x: gaussian_filter1d(np.array(x), along * RINGS, axis=0, mode='nearest')
        self.mid, self.half = even([m for m, _, _ in rings]), even([h for _, h, _ in rings])
        r = np.array([r for _, _, r in rings])
        soft = gaussian_filter1d(r, corners / 360 * ANGLES, axis=1, mode='wrap')
        quarter = slice(None, None, ANGLES // 4)                        # and grown again until the silhouette is nearly the old one
        self.r = even(soft * (r[:, quarter].mean(1) / soft[:, quarter].mean(1))[:, None] ** 0.7)
        self.ends = round_ends

    def ring(self, t):
        """The place of t among the rings, the middle and half-widths there, as the ends close them."""
        s = np.clip((t - self.t0) / (self.t1 - self.t0), 0, 1) * (RINGS - 1)
        mid, half = (np.stack([np.interp(s, np.arange(RINGS), x[:, k]) for k in (0, 1)], 1) for x in (self.mid, self.half))
        close, h = np.ones(len(t)), half.min(1)
        for end, sign, amount in ((self.t0, 1, self.ends[0]), (self.t1, -1, self.ends[1])):
            if amount:
                x = np.clip(1 - sign * (t - end) / (amount * h), 0, 1)
                close *= np.sqrt(np.maximum(1 - x * x, 1e-3))
        return s, mid, half * close[:, None]

    def distance(self, q):
        p = q - self.o
        t = p @ self.axis
        s, mid, half = self.ring(np.clip(t, self.t0, self.t1))
        a, b = (p @ self.u - mid[:, 0]) / half[:, 0], (p @ self.v - mid[:, 1]) / half[:, 1]
        k = np.hypot(a, b)
        r = map_coordinates(np.c_[self.r, self.r[:, :1]], [s, (np.arctan2(b, a) / (2 * np.pi) % 1) * ANGLES], order=1)
        slope = np.hypot(a / half[:, 0], b / half[:, 1]) / np.maximum(k, 1e-6)          # how fast k grows per unit, as in an ellipse
        d = (k - r) / np.maximum(slope, 1 / half.max(1))
        over = np.maximum(np.maximum(self.t0 - t, t - self.t1), 0)
        return np.where(over > 0, np.sqrt(over ** 2 + np.maximum(d, 0) ** 2), d)

    def width_at(self, point):
        """Its mean radius beside a point."""
        t = np.clip(((point - self.o) @ self.axis - self.t0) / (self.t1 - self.t0), 0, 1)
        return float(self.half[int(round(t * (RINGS - 1)))].mean())


def blade(q, tri, thickness):
    """A closed sheet round flat triangles: a membrane, a fin, an ear."""
    return cKDTree(weld.surface_samples(tri, 0.2)[0]).query(q, workers=6)[0] - thickness / 2


def cone(q, tri):
    """A tusk round a small pyramid: from its base, a little way in, to its point."""
    p = np.unique(np.round(tri.reshape(-1, 3), 3), axis=0)
    tip = p[np.linalg.norm(p - p.mean(0), axis=1).argmax()]
    base = p[(p != tip).any(1)]
    foot = base.mean(0)
    r = 0.6 * np.linalg.norm(base - foot, axis=1).mean()
    d = np.full(len(q), 1e9)
    way = tip - foot
    row = [(-0.5, 1.0), (0.35, 0.72), (0.75, 0.38), (1.0, 0.1)]
    for (s0, r0), (s1, r1) in zip(row, row[1:]):
        a, w = foot + s0 * way, (s1 - s0) * way
        k = np.clip((q - a) @ w / (w @ w), 0, 1)
        d = np.minimum(d, np.linalg.norm(q - a - k[:, None] * w, axis=1) - r * (r0 + (r1 - r0) * k))
    return d
