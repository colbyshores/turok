"""What each new model is made of: bind pose, which sections are the body, sculpting, weights, textures."""
import math
import numpy as np
import human as H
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
    rider = ()                       # nodes of a second being on the first's back: never welded to it, he falls off
    regions = None                   # node -> damage region (1..31) of a boss whose skins are clean and damaged
    metal = None                     # the group that keeps the original's reflection map
    closeups = ()                    # (node, radius, offset, turn, nodes of the original to show)
    levels = {'pc': (12000, None), 'close': (1200, None), 'mid': (600, 'close')}
    texture_size = {'pc': (1024, 1024), 'close': (256, 128), 'mid': (256, 128)}

    def work_scale(self, points):
        return 1.0

    def sheets(self, actor, node, sections):
        return ()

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

    def frames(self, texset):
        import csv, os
        if not Look._frames:
            d = os.environ.get('HD_ENEMIES_DATA', '/mnt/nas/Development/turok/run-data/hd-enemies')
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
    even = False                     # triangles by shape alone: where all is thin legs, favouring the joints costs the rest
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
        if self._bind is None:
            body = [[s for s in self.part(actor, n) if self.is_body(n, s)] for n in range(len(actor.nodes))]
            idle = actor.pose(actor.anims[0], 0)
            p = np.concatenate([s.pos @ idle[n][:3, :3] + idle[n][3, :3] for n, ss in enumerate(body) for s in ss])
            self._bind = clearest_pose(actor, body, 5.0 / self.work_scale(p), self.loose, self.crowd)
        return repose(actor, self._bind, self.lift)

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
        return 170.0 / float(np.linalg.norm(np.ptp(points, 0)))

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


SPIKY = {'pc': (12000, None), 'close': (1300, None), 'mid': (680, 'close')}
# thin legs need triangles; most of the shell is rigid
INSECT = {'pc': (12000, None), 'close': (1300, None), 'mid': (900, 'close')}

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
    'leaper': Creature(478, 0, (0, 1, 2, 3)),
    'raptor': Creature(487, 0, (1,)),
    'raptor_mech': Creature(487, 1, (0,)),
    'alien': Creature(465, 0, (0, 1, 2), gear=(794,)),
    'hulk': Creature(475, 0, (0,)),
    'hulk_armed': Creature(475, 1, (1,), gear=(59, 60, 1024)),
    'beetle': Creature(468, keep=(21, 22), loose=(1, 2), even=True, spikes=True, blend=4.0, least_blend=0.15, levels=INSECT),
    'dragonfly': Creature(469, even=True, spikes=True, step=0.28, least_blend=0.15, levels=INSECT),
    'fish': Creature(474, levels={'pc': (6000, None), 'close': (500, None), 'mid': (250, 'close')}),
    'dimetrodon': Creature(467, 0, (0,), spikes=True, levels=SPIKY),
    'dimetrodon_mech': Creature(467, 1, (1,), spikes=True, levels=SPIKY),
    'deer': Creature(471, even=True, least_blend=0.15, spikes=True, bulge=0.3),
    'boar': Creature(473, even=True, least_blend=0.15, spikes=True, bulge=0.3),
    'monkey': Creature(472, even=True, least_blend=0.15, spikes=True, bulge=0.3),
    'bird': Creature(470, levels={'pc': (6000, None), 'close': (500, None), 'mid': (250, 'close')}),
    'plant': Creature(481),
    'sludgeboy': Creature(489),
    'subterranean': Creature(490),
    'triceratops': Creature(492, boss=True, rider=range(8, 28)),
    # his limbs also change shape when hurt (nodes 5, 13, 14, 20, 21): the look asks for the whole ones, so from the first such
    # wound on the original model is drawn
    'campaigner': Creature(466, 0, (0, 1), boss=True, gear=(309, 428, NO_TEXTURE), head=(21,),
                           regions={12: 1, 16: 1, 13: 2, 17: 2, 1: 3, 5: 3, 11: 4}),
    'longhunter': Creature(479, boss=True, gear=(331, 332, 333, NO_TEXTURE), head=(20,)),
    'trex': Creature(491, 0, (0, 1), boss=True, spikes=True, crowd=[*range(9, 16), *range(19, 26), *range(35, 44), *range(48, 57)], regions=dict([(n, 1) for n in range(26, 31)] + [(1, 5), (31, 6), (44, 6)]
                     + [(n, 2) for n in (9, 10, 11, 12, 13, 19, 20, 21, 22, 23)] + [(8, 3), (18, 3)] + [(n, 4) for n in (6, 7, 16, 17)])),
    'mantis': Creature(480, boss=True, levels={'pc': (18000, None), 'close': (2400, None), 'mid': (1350, 'close')}),
}
