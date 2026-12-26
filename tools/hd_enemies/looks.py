"""What each new model is made of: bind pose, which sections are the body, sculpting, weights, textures."""
import math
import numpy as np
import human as H
import tubes
import weld
from rom_actor import FLAT, INTERSECT, MASK, NO_TEXTURE, REFLECT, SELF_ILLUM, SHADE_ALPHA, TRANSPARENT, TWO_SIDED, quat_matrix


def turn(axis, deg):
    q = np.zeros(4)
    q['xyz'.index(axis)], q[3] = math.sin(math.radians(deg) / 2), math.cos(math.radians(deg) / 2)
    return quat_matrix(q)


def repose(actor, pose, turns):
    """Turn joints (node -> [(axis, degrees)]) about themselves in actor space; the children follow."""
    out = [None] * len(pose)
    for n in actor.order:
        par = actor.parent[n]
        m = (pose[n] if par < 0 else pose[n] @ np.linalg.inv(pose[par]) @ out[par]).copy()
        for axis, deg in turns.get(n, ()):
            m[:3, :3] = m[:3, :3] @ turn(axis, deg)
        out[n] = m
    return out


def clearest_pose(actor, sections, reach, loose=(), crowd=()):
    """The pose to weld in, since whatever touches there grows together: every limb is taken from the animation frame that keeps
    parts which are not neighbours farthest apart and bends it little. No single frame has all the limbs clear.
    loose: parts that must also stand clear of what they hang on, such as a beetle's wing cases.
    crowd: toes and fingers, always close to each other; counted, they would choose a pose that spreads them over one that
    unfolds the legs."""
    from scipy.spatial import cKDTree
    nodes = range(len(actor.nodes))
    up = lambda n: [n] + (up(actor.parent[n]) if actor.parent[n] >= 0 else [])
    pts, own = [], []
    for n, ss in enumerate(sections):
        p = np.concatenate([s.pos[np.unique(s.tris)] for s in ss] + [s.pos[s.tris].mean(1) for s in ss] or [np.zeros((0, 3))]).astype(float)
        if len(p) and n not in crowd:
            p = p[np.linspace(0, len(p) - 1, min(len(p), 120)).astype(int)]
            pts.append((n, np.c_[p, np.ones(len(p))]))
            own += [n] * len(p)
    own = np.array(own)
    # rest is each joint's average turn over all the animations (the idle one may be asleep, limbs folded)
    rest = []
    for n in nodes:
        q = np.concatenate([a.rot[n] for a in actor.anims]).astype(float)
        q /= np.maximum(np.linalg.norm(q, axis=1, keepdims=True), 1e-9)
        rest.append(np.linalg.eigh(q.T @ q)[1][:, -1])
    frames = [(a, k) for a in actor.anims for k in range(0, a.frames, 3)]
    frames = [frames[i] for i in np.unique(np.linspace(0, len(frames) - 1, min(len(frames), 400)).astype(int))]
    poses = [actor.pose(a, k) for a, k in frames]
    apart = np.array([[actor.joints_between(a, b) > 2 or (a != b and (a in loose or b in loose)) for b in nodes] for a in nodes])
    # a joint's turn from its parent, in every frame, and how far that is from rest
    local = [[p[n] if actor.parent[n] < 0 else p[n] @ np.linalg.inv(p[actor.parent[n]]) for n in nodes] for p in poses]
    bend = np.array([[2 * np.degrees(np.arccos(min(1.0, abs(float(a.rot[n][k] @ rest[n]))))) for n in nodes] for a, k in frames])
    bend[:, actor.order[0]] = 0

    def place(take):
        out = [None] * len(nodes)
        for n in actor.order:
            out[n] = local[take[n]][n] if actor.parent[n] < 0 else local[take[n]][n] @ out[actor.parent[n]]
        return out

    def score(take):
        pose = place(take)
        q = np.concatenate([p @ pose[n] for n, p in pts])[:, :3]
        a, b = cKDTree(q).query_pairs(reach, output_type='ndarray').T
        m = apart[own[a], own[b]]
        depth = (1 - np.linalg.norm(q[a[m]] - q[b[m]], axis=1) / reach).sum()
        return 3 * depth / len(q) + bend[take, nodes].mean() / 400

    take = min((np.full(len(nodes), i) for i in range(len(frames))), key=score)
    best = score(take)
    limbs = [n for n in actor.order if actor.parent[n] >= 0 and any(n in up(o) for o, _ in pts)]
    for _ in range(2):
        for n in limbs:
            below = [m for m in nodes if n in up(m)]
            for i in range(0, len(frames), 4):
                t = take.copy()
                t[below] = i
                s = score(t)
                if s < best - 1e-6:
                    take, best = t, s
    return place(take)


def noise3(p, scale, seed=0):
    """Cheap smooth 3-D noise in -1..1 (summed sines on turned axes; the same everywhere on a surface, so no seams)."""
    rng = np.random.default_rng(seed)
    out = np.zeros(len(p))
    for _ in range(7):
        k = weld.unit(rng.standard_normal(3)) * rng.uniform(0.7, 1.4) / scale
        out += np.sin(2 * np.pi * (p @ k) + rng.uniform(0, 6.28) + 1.5 * np.sin(2 * np.pi * (p @ np.roll(k, 1)) * 0.6))
    return out / 7


def capsule(q, a, b, ra, rb):
    d = b - a
    t = np.clip((q - a) @ d / (d @ d), 0, 1)
    return np.linalg.norm(q - a - t[:, None] * d, axis=1) - (ra + (rb - ra) * t)


class Look:
    step, fillet, blur, blend = 0.42, 1.6, 0.55, 2.4
    keep_points = False
    sheet_thickness = 0.3
    bulge = 1.0                      # how far a face rounds toward its shading: a limb of eight triangles would swell like a bag
    replaced, groups = (), 1
    least_blend = 0.25               # the check: the share of vertices that must follow two bones
    deepest = 0.04                   # the check: how far a part of the original may lie from the new surface, of the body's size
    swell = {}                       # layer -> how much wider than the original it is made
    apart = ()                       # nodes that are a skin of their own (layer): a tongue in a mouth
    rider = ()                       # nodes of a second being on the first's back: never welded to it, he falls off
    regions = None                   # node -> damage region (1..31) of a boss whose skins are clean and damaged
    metal_colour = (0.6, 0.6, 0.62, 1)      # on the sheets only
    metal = None                     # the group that keeps the original's reflection map
    closeups = ()                    # (node, radius, offset, turn, nodes of the original to show)
    levels = {'pc': (12000, None), 'close': (1200, None), 'mid': (600, 'close')}
    texture_size = {'pc': (1024, 1024), 'close': (256, 128), 'mid': (256, 128)}

    def work_scale(self, points):
        return 1.0

    def sheets(self, actor, node, sections):
        return ()

    fill_black = False

    def paintable(self, shell):
        """Which triangles of an original part may lend their paint."""
        return np.ones(len(shell.tri), bool)

    relief = 0                       # how far the painted light and shadow lift and sink the surface
    relief_steps = (6, 160)

    def relief_mask(self, v, label, pose):
        return 1.0

    def layer(self, node, s):
        """Sections of different layers are separate skins, one inside the other: a loincloth over trousers is not grown onto them."""
        return int(node in self.apart)

    def modelled(self, actor, grid, pose, shells):
        """A body scripted instead of welded: (distance field, [(node, slices, values)]), or None."""
        return None

    def extra_fields(self, grid, pose):
        return []

    def sculpt(self, grid, field, pose):
        return field

    def relabel(self, label):
        return label

    def group(self, label):
        return 0

    def representatives(self, group):
        """Nodes whose first body section may lend the group its material, best first."""
        return range(64)

    def any_part(self, part):
        """The pack matches a look by the part each node draws (0xFF = any); a look may loosen it."""
        return part

    def picture(self, skin):
        """The file a skin's texture is in."""
        return skin

    def frames(self, texset):
        import csv, os
        if not Look._frames:
            d = os.environ.get('HD_ENEMIES_DATA', os.path.expanduser('~/.cache/turok_models'))
            for r in csv.DictReader(open(f'{d}/tex/index.tsv'), delimiter='\t'):
                if r['nbmp']:
                    Look._frames[int(r['set'])] = range(max(int(r['nbmp']), int(r['npal'])))
        return Look._frames.get(texset, range(1))

    _frames = {}

    def density(self, v, share, label, pose):
        """More triangles where two bones blend, so a bend has edges to bend along."""
        return np.clip(0.25 + 1.2 * share, 0, 1)

    def grain(self, p, n, colour):
        return 0.035 * noise3(p, 0.9) + 0.02 * noise3(p, 0.35, 1)


class Human(Look):
    object = 476
    replaced = (H.LHAND, H.RHAND)
    groups = 2
    BODY = {862, 863, 864, 865, 866, 868, 741, 61, 58}           # 58: the robosuit's right hand
    HEADS = {869, 870, 746, 747, 754, 755, 748, 749, 777, 743, 778, 756, 757, 761, 762, 899}

    def __init__(self, model, style, face, styles, heads, extra=0, claws=()):
        """claws: the hands that keep the original's shape (the demon's), rounded."""
        self.model, self.style, self.face, self.extra, self.claws = model, style, face, extra, claws
        self.replaced = tuple(n for n in (H.LHAND, H.RHAND) if n not in claws)
        self.model_of = H.model(style, model, model, extra)
        self.skins = {f'body{k}': H.texture(s) for k, s in enumerate(styles)}
        self.skins.update({f'head{k}': H.texture(styles[0], k, k) for k in range(heads)})

    def bind(self, actor):
        idle = actor.pose(next(a for a in actor.anims if a.type == 0), 0)
        return repose(actor, idle, {H.LUPARM: [('y', -30)], H.RUPARM: [('y', 30)], H.LUPLEG: [('y', -4)], H.RUPLEG: [('y', 4)]})

    def part(self, actor, node):
        return actor.part(node, self.model_of(node))

    def is_body(self, node, s):
        """The untextured pieces of a head (cap brim, ear bones, headdress) are paper thin and really separate: gear."""
        return s.texset in self.BODY or node == H.HEAD and s.texset in self.HEADS

    def group(self, label):
        return int(label == H.HEAD)

    def representatives(self, group):
        return (H.HEAD,) if group else (H.TORSO,)

    def any_part(self, part):
        part = list(part)
        for n in self.replaced:
            part[n] = 0xFF                             # the fist serves every weapon grip
        part[H.LFOOT] = part[H.LFOOT] if self.model > 8 else 0xFF     # model 25: the same foot with a mine's beam
        part[H.LSHOULDER] = part[H.RSHOULDER] = 0xFF   # with or without spikes: those are gear
        return part

    def extra_fields(self, grid, pose):
        return [self.fist(grid, pose, n, 1 if n == H.LHAND else -1, n == H.RHAND) for n in self.replaced]

    def fist(self, grid, pose, node, side, grips):
        """A closed hand in the original's place: forearm along +y, fingers curling to side * x, thumb on +z. The hollow of
        the grip is where the original holds its weapons (x about 4, y about 8)."""
        m = np.linalg.inv(pose[node])
        a, b = grid.box(pose[node][3, :3] - 15, pose[node][3, :3] + 15, 0)
        q = grid.points(a, b) @ m[:3, :3] + m[3, :3]
        q = q * [side, 1, 1]
        P = lambda *x: np.array(x, float)
        d = capsule(q, P(0.2, -1.5, 0), P(0.4, 3.0, 0), 2.7, 2.9)                       # wrist
        for z in (-2.9, -1.0, 1.0, 2.9):                                                 # the palm: four bones wide
            d = weld.smooth_min(d, capsule(q, P(0.6, 2.2, z * 0.75), P(0.3, 8.6, z * 1.12), 1.75, 1.6), 1.6)
        for k, z in enumerate((3.55, 1.2, -1.2, -3.5)):
            l = (1.0, 1.08, 1.02, 0.86)[k]
            r = (1.06, 1.1, 1.06, 0.92)[k]      # the bones are 2.4 apart: a gap shows between the fingers
            pts = [P(0.3, 9.0, z), P(1.4 + 2.0 * l, 10.5 + 0.6 * l, z * 1.02), P(4.2 + 2.0 * l, 8.8, z * 0.98), P(3.9 + 0.9 * l, 6.0, z * 0.94)]
            finger = np.min([capsule(q, pts[j], pts[j + 1], r * (1.08 - 0.08 * j), r * (1.0 - 0.08 * j)) for j in range(3)], 0)
            d = weld.smooth_min(d, finger, 0.35)
        thumb = np.minimum(capsule(q, P(1.0, 2.4, 2.6), P(3.6, 4.6, 5.4), 1.7, 1.45), capsule(q, P(3.6, 4.6, 5.4), P(7.4, 6.8, 4.9), 1.4, 1.1))
        d = weld.smooth_min(d, thumb, 0.6)
        if not grips:                                                                    # nothing in it: the fist is closed
            d = weld.smooth_min(d, capsule(q, P(2.9, 7.2, -3.2), P(2.9, 7.2, 3.2), 2.2, 2.2), 0.4)
        return node, tuple(slice(i, j) for i, j in zip(a, b)), d.reshape(tuple(b - a))

    def sculpt(self, grid, field, pose):
        """The face, on the features the original paints: eyes at +-2.4, 1.3 up; nose tip 1.9 down; mouth 5.7 down."""
        if self.face == 'none':
            return field
        mask = self.face == 'mask'
        m = np.linalg.inv(pose[H.HEAD])
        c = pose[H.HEAD][3, :3]
        a, b = grid.box(c - 16, c + 16, 0)
        at = tuple(slice(i, j) for i, j in zip(a, b))
        q = grid.points(a, b) @ m[:3, :3] + m[3, :3]
        x, up, fwd = np.abs(q[:, 0]), -q[:, 1], -q[:, 2]
        front = np.clip((fwd - 3.0) / 2.0, 0, 1)
        bump = lambda cx, cu, sx, su: np.exp(-((x - cx) / sx) ** 2 - ((up - cu) / su) ** 2) * front
        d = field[at].reshape(-1).astype(float)
        skull = self.face in ('skull', 'hollow')
        if self.face == 'hollow':                                                        # lights burn at the bottom of the sockets
            d += 2.6 * bump(2.6, 1.1, 1.7, 1.3)
        else:
            d += (1.5 if skull else 0.95) * bump(2.45, 1.1, 1.25, 0.95)                  # eye sockets
            d -= (0.2 if skull else 0.5) * bump(2.4, 1.15, 0.75, 0.6)                    # the eyes in them
        d -= 0.55 * bump(2.2, 2.75, 2.1, 0.55)                                           # brow
        d -= 0.4 * bump(4.1, -1.2, 1.2, 1.1)                                             # cheekbones
        d += 0.35 * bump(3.9, -4.6, 1.3, 1.6)                                            # hollow of the cheeks
        if skull:
            d += 0.9 * bump(0.0, -1.7, 0.75, 1.0)                                        # the nose is a hole
            for tooth in (0.45, 1.35, 2.2):
                d += 0.3 * np.exp(-((x - tooth) / 0.14) ** 2 - ((up + 5.4) / 1.5) ** 2) * front
            d += 0.4 * bump(0.0, -5.4, 2.6, 0.2)
        else:
            z0 = self.face_depth
            P = lambda *k: np.array(k, float)
            r = np.stack([x, up, fwd], 1)
            nose = np.minimum(capsule(r, P(0, 2.0, z0 - 0.55), P(0, -1.5, z0 + 0.95), 0.5, 0.78),
                              np.linalg.norm(r - P(0.72, -1.85, z0 + 0.1), axis=1) - 0.62)
            d = weld.smooth_min(d, nose, 0.9)
        if not skull and not mask:
            d += 0.3 * bump(0.55, -2.35, 0.28, 0.25)                                     # nostrils
            d -= 0.38 * bump(0.0, -4.95, 1.5, 0.42)                                      # lips and the line between them
            d -= 0.42 * bump(0.0, -6.35, 1.35, 0.45)
            d += 0.45 * bump(0.0, -5.65, 1.9, 0.2)
            d -= 0.45 * bump(0.0, -8.3, 1.5, 0.9)                                        # chin
            e = np.stack([(x - 6.45) / 0.75, (up + 1.6 - 0.25 * (fwd + 0.4)) / 2.3, (fwd + 0.4) / 1.45], 1)
            ear = (np.linalg.norm(e, axis=1) - 1) * 0.9
            ear = np.maximum(ear, -((np.linalg.norm((e - [0.9, 0.05, 0.1]) * [1, 1.45, 1.5], axis=1) - 1) * 0.6))
            d = weld.smooth_min(d, ear, 0.5)
        out = field.copy()
        out[at] = d.reshape(field[at].shape)
        return out

    face_depth = 8.6
    closeups = ((H.HEAD, 13, (0, 0, 1), 0.0, (H.HEAD, H.NECK)), (H.HEAD, 13, (0, 0, 1), 0.7, (H.HEAD, H.NECK)), (H.HEAD, 13, (0, 0, 1), 1.57, (H.HEAD, H.NECK)),
                (H.LHAND, 14, (0, 0, -4), 0.3, (H.LHAND, H.LLOWARM)), (H.LHAND, 14, (0, 0, -4), 1.9, (H.LHAND, H.LLOWARM)),
                (H.LLOWLEG, 24, (0, 0, -4), 0.4, (H.LUPLEG, H.LLOWLEG, H.LFOOT)))

    def density(self, v, share, label, pose):
        d = np.clip(0.22 + 1.1 * share, 0, 1)
        d[np.isin(label, (H.LHAND, H.RHAND))] = 0.55
        m = np.linalg.inv(pose[H.HEAD])
        q = v @ m[:3, :3] + m[3, :3]
        d[(label == H.HEAD) & (q[:, 2] < -3)] = 0.85
        d[(label == H.HEAD) & (q[:, 2] >= -3)] = 0.4
        return d



class Creature(Look):
    """An animal, monster or boss: every solid section is body; flat, masked, see-through, mirrored and glowing ones stay
    as they are."""
    step, blur, keep_points = 0.36, 0.7, True
    _bind = None
    KEEP = SELF_ILLUM | REFLECT | MASK | TRANSPARENT | INTERSECT | SHADE_ALPHA
    closeups = ()
    loose = crowd = ()
    clear = 5.0                      # how near two parts may come in the pose it is welded in
    even = False                     # triangles by shape alone: where all is thin legs, favouring the joints costs the rest
    uncover = ()                     # (node, section) of kept pieces that lie on the skin, like eyes: the new skin is cut away before them
    spikes = False                   # long thin points, finer than the grid: the whole skin gets the sheets' thickness

    def __init__(self, obj, model=0, textures=(0,), keep=(), gear=(), boss=False, lift=None, head=None, **over):
        """keep: nodes left as they are; gear: texture sets that are weapons or machinery, not the animal."""
        self.gear = set(gear)
        self.object, self.model, self.textures, self.keep, self.lift, self.head = obj, model, textures, set(keep), lift or {}, head
        self.model_of = lambda n: model
        self.skins = {f'body{t}': (lambda n, t=t: t) for t in textures}
        if boss:
            self.levels = {'pc': (18000, None), 'close': (2400, None), 'mid': (1200, 'close')}
        for k, v in over.items():
            setattr(self, k, v)

    def bind(self, actor):
        self.actor = actor
        if self._bind is None:
            body = [[s for s in self.part(actor, n) if self.is_body(n, s)] for n in range(len(actor.nodes))]
            idle = actor.pose(actor.anims[0], 0)
            p = np.concatenate([s.pos @ idle[n][:3, :3] + idle[n][3, :3] for n, ss in enumerate(body) for s in ss])
            self._bind = clearest_pose(actor, body, self.clear / self.work_scale(p), self.loose, self.crowd)
        return repose(actor, self._bind, self.lift)

    def sculpt(self, grid, field, pose):
        """Welding rounds the skin outward, over whatever lies flat on it: cut it down to each `uncover` piece, a prism before the
        piece's own triangles."""
        from scipy.ndimage import map_coordinates
        from scipy.spatial import cKDTree
        for node, i in self.uncover:
            piece = self.part(self.actor, node)[i]
            tri = (piece.pos @ pose[node][:3, :3] * self.size + pose[node][3, :3])[np.asarray(piece.tris).reshape(-1, 3)]
            p, k = weld.surface_samples(tri, 0.15)[:2]
            n = weld.unit(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]))[k]
            at = lambda x: map_coordinates(field, ((x - grid.lo) / grid.step).T, order=1, mode='nearest')
            n = n * np.where(at(p + 2 * n) > at(p - 2 * n), 1, -1)[:, None]          # outward, however it is wound
            lo, hi = grid.box(p.min(0), p.max(0), 4.0)
            box = tuple(slice(a, b) for a, b in zip(lo, hi))
            q = grid.points(lo, hi)
            j = cKDTree(p).query(q, workers=6)[1]
            front = np.einsum('qc,qc->q', q - p[j], n[j])
            side = np.linalg.norm(q - p[j] - front[:, None] * n[j], axis=1)
            cut = np.maximum(np.maximum(side - 0.35, front - 3.0), -0.2 - front).reshape(tuple(hi - lo)).astype(np.float32)
            field[box] = np.maximum(field[box], -cut)
        return field

    def part(self, actor, node):
        return actor.part(node, self.model)

    def is_body(self, node, s):
        if s.texset == NO_TEXTURE and s.flags & FLAT:                                    # bare machined faces: a weapon's
            return False
        if node in self.keep or s.texset in self.gear or s.flags & self.KEEP or not len(s.tris):
            return False
        return not (s.flags & TWO_SIDED and self.flat(s))

    @staticmethod
    def flat(s):
        p = s.pos - s.pos.mean(0)
        w = np.sqrt(np.maximum(np.linalg.eigvalsh(p.T @ p / len(p)), 0))
        return w[0] < 0.12 * w[1]

    def work_scale(self, points):
        self.size = 170.0 / float(np.linalg.norm(np.ptp(points, 0)))
        return self.size

    def sheets(self, actor, node, sections):
        return [i for i, s in enumerate(sections) if self.is_body(node, s) and (self.spikes or self.flat(s) or s.texset == NO_TEXTURE)]

    def density(self, v, share, label, pose):
        if self.even:
            return np.zeros(len(v))
        d = np.clip(0.25 + 1.1 * share, 0, 1)
        if self.head is not None:
            d[np.isin(label, list(self.head))] = 0.8
        return d

    def grain(self, p, n, colour):
        """Hide: a cellular relief of scales a unit or two across, over soft mottling."""
        c = np.abs(noise3(p, 1.7, 3)) ** 0.5
        return 0.10 * (c - 0.45) + 0.04 * noise3(p, 6.0, 4) + 0.02 * noise3(p, 0.5, 5)


class Cyborg(Human):
    """Styles 25 and 26: armour plates on metal bones. The head's visor runs through nine pictures by the game clock."""
    BODY = {770, 771, 772, 773, 774, 775, 776}
    HEADS = {777, 778}
    groups, metal = 3, 2

    def __init__(self):
        super().__init__(19, 26, 'none', (25, 26), 0)
        self.replaced = (H.LHAND,)
        self.skins.update({f'head{k}': (lambda n, k=k: k if n == H.HEAD else 0) for k in range(18)})

    def is_body(self, node, s):
        """The right hand is one piece with its blade or staff: the original's stays, and the forearm ends inside it."""
        return node != H.RHAND and super().is_body(node, s)

    def representatives(self, group):
        return (H.TORSO, H.ROOT) if group == 0 else (H.HEAD,) if group == 1 else (H.LUPLEG, H.ROOT)


class Turok(Creature):
    """The player himself, as the cinematics show him. The loincloth and the braids are skins of their own (they swing over the
    trousers and the chest), and so is the armband, a little thicker than the arm; ear plates and feathers stay the original's. A look for each pair of hands he shows."""
    LHAND, RHAND, UPARM = 17, 21, 15
    BRAIDS, TUFTS = range(29, 39), (29, 34)           # the hair behind the ear plates is thin and stays theirs
    CLOTH = {384, 385}
    HANDS = {393, 394}
    groups, metal, metal_colour, swell = 2, 1, (0.24, 0.23, 0.01, 1), {3: 0.6}
    relief, sheet_thickness, step = 0.4, 0.5, 0.34
    closeups = ((23, 46, (0, 0, 8), 0.6, range(22, 39)), (23, 46, (0, 0, 8), 2.2, range(22, 39)), (23, 46, (0, 0, 8), 4.6, range(22, 39)),
                (17, 40, (0, 0, 0), 0.5, (16, 17)), (21, 40, (0, 0, 0), 2.0, (20, 21)), (15, 44, (0, 0, 0), 4.0, (14, 15, 16)))

    def __init__(self, left=0, right=0):
        """left, right: the model index of each hand (CGameObjectInstance__GetTurokModelIndex)."""
        super().__init__(482, boss=True, head=(23,), gear=(404, 405, 406), texture_size={'pc': (1024, 1024), 'close': (512, 128)})
        self.levels = {'pc': (20000, None), 'close': (2400, None)}
        self.hands = {self.LHAND: left, self.RHAND: right}
        self.model_of = lambda n: self.hands.get(n, 0)

    def work_scale(self, points):
        self.size = super().work_scale(points)
        return self.size

    def bind(self, actor):
        self.actor = actor
        return super().bind(actor)

    def part(self, actor, node):
        return actor.part(node, self.model_of(node))

    def is_body(self, node, s):
        """What a hand holds is not the hand."""
        if node == self.UPARM and s.flags & REFLECT:
            return True
        return super().is_body(node, s) and node not in self.TUFTS and (node not in self.hands or s.texset in self.HANDS)

    def any_part(self, part):
        """The empty right hand and the one that holds a key are the same hand."""
        part = list(part)
        if not self.hands[self.RHAND]:
            part[self.RHAND] = 0xFF
        return part

    def sheets(self, actor, node, sections):
        return () if node in self.BRAIDS else super().sheets(actor, node, sections)

    def layer(self, node, s):
        return 1 if s.texset in self.CLOTH else 2 if node in self.BRAIDS else 3 if s.flags & REFLECT else 0

    def armband(self, pose, width, length):
        """The armband's triangles in bind space, its width and length scaled about its own middle and the arm's line."""
        m = pose[self.UPARM]
        band = np.concatenate([s.pos[s.tris] for s in self.part(self.actor, self.UPARM) if s.flags & REFLECT]).astype(float)
        band = self.size * band @ m[:3, :3] + m[3, :3]
        mid, way = band.reshape(-1, 3).mean(0), weld.unit(pose[self.UPARM + 1][3, :3] - m[3, :3])
        along = ((band - mid) @ way)[..., None] * way
        return mid + length * along + width * (band - mid - along)

    def extra_fields(self, grid, pose):
        """The arm under the armband, which the original leaves out."""
        band = self.armband(pose, 0.92, 1.25)
        return [(self.UPARM, *weld.shell_distance(grid, band, band, 3.0, 0.4))]

    def relief_mask(self, v, label, pose):
        away = np.linalg.norm(v - self.armband(pose, 1, 1).reshape(-1, 3).mean(0), axis=1)
        return np.where(np.isin(label, (22, 23)), 0.35, 1.0) * np.clip((away - 7) / 3, 0, 1)

    def density(self, v, share, label, pose):
        d = np.clip(0.25 + 1.1 * share, 0, 1)
        d[label == 23] = 0.9
        d[np.isin(label, (self.LHAND, self.RHAND))] = 0.6
        d[np.isin(label, list(self.BRAIDS))] = 0.15
        return d

    def grain(self, p, n, colour):
        return 0.03 * noise3(p, 0.9) + 0.015 * noise3(p, 0.35, 1)


class Hand(Look):
    """Turok's own hand on a weapon, as he sees it (build_hand.py): one open shell, seen from his eyes only. The weapon stays."""
    levels = {'pc': (10000, None), 'close': (700, None)}
    relief_steps = (25, 400)

    def __init__(self, obj, texset, relief=1.0, sleeve=True):
        self.object, self.texset, self.relief, self.sleeve = obj, texset, relief, sleeve      # sleeve: it has a forearm to draw longer
        self.model_of = lambda n: 0
        self.skins = {'body0': lambda n: 0}

    def part(self, actor, node):
        return actor.part(node, 0)

    def is_body(self, node, s):
        return s.texset == self.texset

    def bind(self, actor):
        return actor.pose(actor.anims[0], 0, True)


class Modelled(Creature):
    """An animal scripted from the original's cross-sections (tubes.py). spine: nodes in a row that are one tube (body and head).
    solids: node -> [(texture set or None = all, Tube settings)]; `split` makes a tube of each loose piece, such as two tusks;
    `cone` is a tusk round the pyramid on either side; `blade` is a closed sheet of that thickness round the original's flat triangles instead of a tube: a wing, a fin, an ear.
    Nodes not named are one tube each, with a ball in the joint they hang on."""
    spine, spine_tube = (), dict(axis='y', trim=0.0)
    solids = {}
    THINNEST = 2.8                   # grid steps: a thinner sheet comes out full of holes, and the reducer spends the whole body on them
    feet = ()                        # nodes that end in a hoof: cut off flat, not round
    cards = ()                       # texture sets that stay the original's masked cards
    hard = ()                        # texture sets of tusks and horns: a skin of their own, stuck into the body's
    least_blend, deepest = 0.15, 0.06                                   # half of a thigh lies inside the body
    even = True
    fillet, blur, keep_points, step = 2.2, 0.6, True, 0.5
    texture_size = {'pc': (1024, 1024), 'close': (256, 128)}

    def is_body(self, node, s):
        return len(s.tris) > 0 and s.texset not in self.cards

    def layer(self, node, s):
        return int(s.texset in self.hard)

    stoppers = False                 # its segments are closed with faces across y that no eye should see: not paint either
    fill_black = True                # the black round the painted animal in its N64 image is not paint

    def paintable(self, shell):
        """The triangles with a picture on them: some hold one texel pulled into stripes."""
        a, b = shell.uv, shell.tri
        p, q = a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]
        area = np.abs(p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]) / np.maximum(np.linalg.norm(np.cross(b[:, 1] - b[:, 0], b[:, 2] - b[:, 0]), axis=1), 1e-9)
        ok = area > 0.15 * np.median(area)
        if self.stoppers:
            ok &= np.abs(np.cross(b[:, 1] - b[:, 0], b[:, 2] - b[:, 0])[:, 1]) < 0.6 * np.linalg.norm(np.cross(b[:, 1] - b[:, 0], b[:, 2] - b[:, 0]), axis=1)
        return ok if ok.any() else ~ok

    def modelled(self, actor, grid, pose, shells):
        out, fields = np.full(grid.shape, 1e3, np.float32), []
        pivot = lambda n: pose[n][3, :3]
        tri = {s.node: s.tri for s in shells}
        texset = {s.node: np.array([x.texset for x in self.part(actor, s.node)])[s.sect] for s in shells}
        tube_of = {}

        def add(piece, distance, labels):
            lo, hi = grid.box(piece.reshape(-1, 3).min(0), piece.reshape(-1, 3).max(0), 8.0)
            at = tuple(slice(i, j) for i, j in zip(lo, hi))
            q = grid.points(lo, hi)
            d = distance(q)
            out[at] = weld.smooth_min(out[at], d.reshape(tuple(hi - lo)).astype(np.float32), self.fillet)
            for node, away in labels(q):
                fields.append((node, at, np.maximum(d, away).reshape(tuple(hi - lo)).astype(np.float32)))

        spine = self.spine if set(self.spine) <= set(tri) and not shells[0].layer else ()
        if spine:
            own = {n: tri[n] if n not in self.solids else tri[n][texset[n] == self.solids[n][0][0]] for n in spine}
            whole = np.concatenate(list(own.values()))
            t = tubes.Tube(whole, **self.spine_tube)
            row = sorted(spine, key=lambda n: own[n].reshape(-1, 3).mean(0) @ t.axis)
            cut = [pivot(b if actor.parent[b] == a else a) @ t.axis for a, b in zip(row, row[1:])]
            add(whole, t.distance, lambda q: [(n, np.maximum(lo - q @ t.axis, q @ t.axis - hi))
                                              for n, lo, hi in zip(row, [-1e9] + cut, cut + [1e9])])
            tube_of.update({n: t for n in spine})
        for n in tri:
            solids = self.solids.get(n, [(None, {})])
            for want, how in solids[1:] if n in spine else solids:
                blade = how.get('blade')
                how = dict(pivot=pivot(n), **(dict(round_ends=(0.7, 0.2)) if n in self.feet else {}), **how)
                mine = tri[n] if want is None else tri[n][texset[n] == want]
                if not len(mine):
                    continue
                if blade:
                    blade = max(blade, self.THINNEST * grid.step)
                    add(mine, lambda q: tubes.blade(q, mine, blade), lambda q: [(n, -1e9)])
                    continue
                if how.pop('cone', False):
                    left = mine[..., 0].mean(1) < tri[n][..., 0].mean()
                    for piece in (mine[left], mine[~left]):
                        add(piece, lambda q: tubes.cone(q, piece), lambda q: [(n, -1e9)])
                    continue
                for piece in tubes.loose_pieces(mine) if how.pop('split', False) else [mine]:
                    t = tubes.Tube(piece, **how)
                    add(piece, t.distance, lambda q: [(n, -1e9)])
                    tube_of.setdefault(n, t)
        for n in tri:
            up = actor.parent[n]
            if n in spine or n in self.solids or up not in tube_of:
                continue
            c = pivot(n)
            r = 0.85 * (tube_of[n].width_at(c) if up in spine else min(tube_of[n].width_at(c), tube_of[up].width_at(c)))
            add(np.array([c - r, c + r]), lambda q: np.linalg.norm(q - c, axis=1) - r, lambda q: [(n, -1e9)])
        lim = 6 * grid.step
        out = np.clip(out, -lim, lim)
        from scipy.ndimage import gaussian_filter
        return np.minimum(gaussian_filter(out, self.blur / grid.step), out + 0.15), fields


SPIKY = {'pc': (12000, None), 'close': (1300, None), 'mid': (680, 'close')}
# thin legs need triangles; most of the shell is rigid
INSECT = {'pc': (12000, None), 'close': (1300, None), 'mid': (900, 'close')}

SHARP = dict(round_ends=(0.3, 0), least=0.5, corners=8, trim=0.0)                # a tusk, an ear, a tail
SMALL = {'pc': (8000, None), 'close': (700, None), 'mid': (350, 'close')}

LOOKS = {
    # base model, a style that wears it, face, the styles with their own body colours, head pictures
    'soldier': Human(4, 4, 'man', (4, 6), 12),
    'soldier_shins': Human(5, 5, 'man', (5, 8), 12, extra=2),
    'soldier_shield': Human(1, 0, 'man', (0,), 12),
    'hunter': Human(9, 9, 'man', (9,), 7),                       # seven head numbers, six pictures: the last repeats the first
    'warrior': Human(14, 18, 'skull', (18,), 1),
    'warrior_mask': Human(17, 22, 'mask', (22,), 1),
    'robosuit': Human(18, 27, 'none', (27,), 1),
    'demon': Human(21, 28, 'skull', (28,), 1),
    'demon_claws': Human(23, 28, 'skull', (28,), 1, claws=(H.LHAND, H.RHAND)),
    'zombie': Human(24, 29, 'hollow', (29,), 1, claws=(H.LHAND,)),
    'cyborg': Cyborg(),
    'leaper': Creature(478, 0, (0, 1, 2, 3), loose=(29,)),              # loose: the jaw, or the mouth is welded shut
    'raptor': Creature(487, 0, (1,)),
    'raptor_mech': Creature(487, 1, (0,)),
    'alien': Creature(465, 0, (0, 1, 2), gear=(794,)),
    'hulk': Creature(475, 0, (0,)),
    'hulk_armed': Creature(475, 1, (1,), gear=(59, 60, 1024)),
    'beetle': Creature(468, keep=(21, 22), loose=(1, 2), even=True, spikes=True, blend=4.0, least_blend=0.15, levels=INSECT),
    'dragonfly': Creature(469, even=True, spikes=True, step=0.28, least_blend=0.15, levels=INSECT),
    'dimetrodon': Creature(467, 0, (0,), spikes=True, loose=(12,), levels=SPIKY),
    'dimetrodon_mech': Creature(467, 1, (1,), spikes=True, loose=(12,), levels=SPIKY),
    'deer': Modelled(471, levels=SMALL, feet=(7, 9, 11, 13), clear=16.0, solids={0: [(None, dict(axis='y', trim=0.0))], 3: [(None, SHARP)], 4: [(None, SHARP)], 5: [(None, SHARP)]}),
    'monkey': Modelled(472, levels=SMALL, clear=14.0, solids={10: [(None, SHARP)]}),
    'boar': Modelled(473, levels=SMALL, relief=0.3, feet=(6, 8, 10, 12), spine=(0, 1), hard=(71,), blend=3.6, spine_tube=dict(axis='y', trim=0.0, round_ends=(0.25, 0.7)),
                     solids={1: [(69, {}), (71, dict(cone=True))], 2: [(None, dict(blade=1.6))], 3: [(None, dict(blade=1.6))], 4: [(None, dict(blade=1.6))]}),
    'bird': Modelled(470, levels=SMALL, spine=(0, 1),
                     solids={2: [(None, dict(axis='y', trim=0.0, corners=10, along=0.03, least=0.4, round_ends=(0.6, 0)))], **{n: [(None, dict(blade=1.1))] for n in (3, 4, 5, 6)}},
                     closeups=[(2, 16, (0, 0, 0), t, (0, 1, 2)) for t in (0.0, 0.9, 1.6, 2.6, 4.7, 5.4)]),
    'fish': Modelled(474, levels=SMALL, cards=(74,), stoppers=True, spine=(1, 0, 2, 3), solids={4: [(None, dict(blade=1.0))]}),
    # the lizard of the opening logo: his eyeballs and lids stay as they are, his mouth must be welded open
    'iggy': Creature(496, spikes=True, keep=range(5, 11), apart=range(12, 18), loose=(11,), crowd=[*range(22, 37), *range(41, 56)], head=(4, 11),
                     levels={'pc': (18000, None), 'close': (2400, None)}),
    'turok_bow': Turok(left=1), 'turok_knife': Turok(right=2), 'turok': Turok(),        # the pack finds the first that fits
    'hand_knife': Hand(664, 98), 'hand_bow': Hand(673, 93, sleeve=False), 'hand_pistol': Hand(669, 109), 'hand_shotgun': Hand(667, 114),
    'hand_autoshotgun': Hand(661, 114), 'hand_pulse': Hand(665, 100), 'hand_chrono': Hand(662, 330),
    'plant': Creature(481),
    'sludgeboy': Creature(489),
    'subterranean': Creature(490),
    'triceratops': Creature(492, boss=True, loose=(7,), rider=range(8, 28), head=range(8, 28),
                            levels={'pc': (18000, None), 'close': (2400, None), 'mid': (1500, 'close')}),
    # his limbs also change shape when hurt (nodes 5, 13, 14, 20, 21): the look asks for the whole ones, so from the first such
    # wound on the original model is drawn
    'campaigner': Creature(466, 0, (0, 1), boss=True, gear=(309, 428, NO_TEXTURE), head=(21,), uncover=((21, 2),),
                           regions={12: 1, 16: 1, 13: 2, 17: 2, 1: 3, 5: 3, 11: 4}),
    'longhunter': Creature(479, boss=True, gear=(331, 332, 333, NO_TEXTURE), head=(20,)),
    'trex': Creature(491, 0, (0, 1), boss=True, spikes=True, loose=(4, 5), crowd=[*range(9, 16), *range(19, 26), *range(35, 44), *range(48, 57)], regions=dict([(n, 1) for n in range(26, 31)] + [(1, 5), (31, 6), (44, 6)]
                     + [(n, 2) for n in (9, 10, 11, 12, 13, 19, 20, 21, 22, 23)] + [(8, 3), (18, 3)] + [(n, 4) for n in (6, 7, 16, 17)])),
    'mantis': Creature(480, boss=True, levels={'pc': (18000, None), 'close': (2400, None), 'mid': (1350, 'close')}),
}
