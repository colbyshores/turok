"""More robots of the German version as recipes (robots.py has the kit's small helpers and the first one): the horned demon
and the hooded orange walker.

Importing this file adds its recipes, looks and paints to those of robots.py and robot_paint.py."""
import numpy as np
from scipy.interpolate import CubicSpline
import human as H
import robot_paint
import robots
from rom_actor import REFLECT
from robots import BOTH, OPEN, Robot, band, direction, hand, hoop, on, pipe, rib, slat

# as in robot_paint.MATERIAL: ramp, brightness, mirrored sky, gloss, wear, grain, share of the original's paint, darker rim
robot_paint.MATERIAL.update({
    'crimson': ('crimson', 55, 0.24, 26, 20, 0.03, 0.70, 0.42),               # the demon's muscled plates
    'shell': ('shell', 42, 0.42, 62, 50, 0.022, 0.45, 0.30),                  # and the lacquer of his armour, its edges worn bright
    'plate': ('metal', 66, 0.34, 62, 42, 0.022, 0.30, 0.30),                  # his steel
    'hood': ('hood', 44, 0.26, 40, 26, 0.025, 0.66, 0.40),                    # the walker's orange (or green) shell
    'vambrace': ('shell', 30, 0.32, 24, 42, 0.022, 0.45, 0.30),               # the same on his forearms, which lie face up in the paint's pose
    'night': ('shell', 17, 0.34, 30, 34, 0.025, 0.0, 0.0),                    # what lies between the plates
})


def curve(points, n):
    """n points on a smooth curve through these."""
    p = np.asarray(points, float)
    t = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
    return CubicSpline(t, p)(np.linspace(0, t[-1], n))


def lame(w, h):
    """One of a row of lames, each with its thin edge under the next."""
    return [(-w / 2, -0.5), (-w / 2 + 0.15, h - 0.3), (-w / 2 + 0.6, h), (w / 2, 0.05), (w / 2, -0.5)]


def horn(k, name, node, material, points, r, n, seg, rings=0.0, tip=0.04, power=0.8, flat=1.0, **kw):
    """A horn along a curve, pointed, with growth rings on its first two thirds."""
    path = curve(points, n)
    t = np.linspace(0, 1, n)
    w = np.maximum((1 - t) ** power, tip)
    if rings:
        w = w * (1 + rings * (np.arange(n) % 2) * (t < 0.7))
    a = np.arange(seg) * 2 * np.pi / seg
    return k.sweep(name, node, material, path, np.stack([np.cos(a) * flat, np.sin(a)], 1) * r, widths=w, ends=(False, True), **{'crease': 60, 'rim': False, **kw})


def loft(k, name, node, material, sections, **kw):
    """A skin over outlines given point by point."""
    return k.rings(name, node, material, np.asarray(sections, float), **kw)


def spike(k, name, node, material, base, tip, w, h, up, seg=4, waist=0.55, **kw):
    """A blade: a diamond w wide and h high at its base that runs out to a point; `up` is the way h goes."""
    base, tip = np.asarray(base, float), np.asarray(tip, float)
    y = direction(base, tip)
    x = np.cross(y, up)
    x /= np.linalg.norm(x)
    z = np.cross(x, y)
    long = np.linalg.norm(tip - base)
    a = np.arange(seg) * 2 * np.pi / seg
    o = np.outer(np.cos(a), x) * w / 2 + np.outer(np.sin(a), z) * h / 2
    return k.rings(name, node, material, [base + o, base + y * long * 0.5 + o * waist, base + y * long + o * 0.02], ends=(False, True), **{'crease': 25, 'rim': False, **kw})


def demon(k):
    """The horned demon: a muscled crimson trunk split by dark clefts, lacquered armour, a wide beak of a helmet with two curling
    horns, a horn on either shoulder."""
    pc, close = k.level == 0, k.level <= 1

    # ---- the trunk: the same muscles front, back and sides, a dark cleft down each that opens into a vent
    t = H.TORSO
    c = k.carrier('trunk', t, 'y', -24.6, 0.8, soft=9, along=0.6)
    k.hull('trunk', t, 'night', c, k.pick([-24.4, -22, -16, -10, -4.5, 0.6], [-24.2, -20.5, -13, -4.6, 0.6], [-24.2, -20, -11, 0.6]),
           k.pick(18, 9, 6), out=k.pick(-0.5, 0.2, 2.3), scale=k.pick(0.6, 1), ends=(pc, True))
    half = [(0.75, -20.4), (2.2, -23.0), (8.0, -23.8), (15.4, -22.6), (16.8, -19.6), (15.2, -13.0), (11.6, -9.0), (6.4, -9.1), (3.4, -10.2), (1.7, -13.0), (0.9, -16.6)]
    for s in BOTH:
        with k.side(s):
            if close:
                for name, v in (('chest', '-z'), ('blades', '+z')):
                    k.plate(name, t, 'crimson', c, v, half, k.pick(20, 6), high=k.pick(1.0, 0.8), bevel=k.pick(0.55, 0.9), bulge=k.pick(0.7, 0.5), rows=k.pick(3, 1), soft=k.pick(0.8, 0), mid=(8.6, -16.8), deep=k.pick(0.8, 0.8))
            if pc:
                for name, a in (('sidefore', [(7.0, -19.6), (6.4, -17.0), (5.0, -12.6), (2.0, -9.9), (0.2, -9.9), (-0.4, -14.0), (1.4, -18.6), (3.2, -20.8)]),
                                ('sideaft', [(9.4, -20.4), (13.0, -21.2), (16.4, -19.2), (17.4, -14.0), (14.8, -9.8), (12.6, -9.8), (10.4, -12.6), (9.2, -17.0)])):
                    k.plate(name, t, 'crimson', c, '+x', a, 12, high=0.8, bevel=0.45, bulge=0.9, rows=2, soft=1.2)
                pipe(k, 'sidecleft', t, 'shell', c, '+x', [(8.2, -20.4), (8.1, -15.0), (7.8, -9.6)], 6, r=0.5, lift=0.1)
                for v in ('-z', '+z'):                                        # the vents at the foot of the clefts: a fan of blades
                    for i, (x0, x1) in enumerate(((0.9, 1.0), (1.8, 3.0))):
                        rib(k, f'vent{i}' + v, t, 'shell', c, v, [(x0, -13.4 + 1.6 * i), (x1, -9.8)], 3, w=0.7, h=0.5)
    if pc:
        for v in ('-z', '+z'):
            pipe(k, 'cleft' + v, t, 'shell', c, v, [(0, -20.0), (0, -9.7)], 7, r=0.55, lift=0.1)
            k.lathe('eyelet' + v, t, 'shell', c.view(v, [(0, -21.7)])[0][0], c.view(v, [(0, -21.7)])[1][0], [(-0.3, 1.25), (0.45, 1.25), (0.7, 1.0), (0.6, 0.7), (0.0, 0.6)], 12, ends=(False, True), crease=40)
        hoop(k, 'girdle', t, 'crimson', c, -7.4, 22, w=4.0, h=0.95, section=lambda w, h: [(-w / 2, -0.6), (-w / 2 + 0.25, h - 0.35), (-w / 2 + 0.7, h), (0, h + 0.25), (w / 2 - 0.7, h), (w / 2 - 0.25, h - 0.35), (w / 2, -0.6)])
        hoop(k, 'girdlerim', t, 'shell', c, -5.0, 22, w=0.8, h=0.6)
        for i in range(16):                                                   # the teeth of the lower rim
            a = 11.25 + 22.5 * i
            rib(k, 'tooth', t, 'shell', c, 'wrap', [(a, -4.9), (a, -0.3)], 2, w=1.5, h=0.75, section=band)
        hoop(k, 'trunkrim', t, 'shell', c, 0.0, 22, w=1.1, h=0.55, section=band)
    for s in BOTH:                                                            # the muscles' own lines, engraved
        for v in ('-z', '+z'):
            k.mark('seam', t, c, v, [(2.4 * s, -13.6), (6.0 * s, -12.2), (11.0 * s, -13.0), (15.6 * s, -17.4)], 0.2, lift=1.5)
            k.mark('seam', t, c, v, [(2.6 * s, -21.2), (7.0 * s, -20.4), (12.0 * s, -21.0), (16.6 * s, -20.4)], 0.2, lift=1.5)
    k.mark('bolt', t, c, '-z', [(x * s, y) for s in BOTH for x, y in ((13.6, -20.4), (12.6, -14.2), (3.4, -21.6))], 0.34, lift=1.6)
    k.mark('bolt', t, c, '+z', [(x * s, y) for s in BOTH for x, y in ((13.6, -20.4), (12.6, -14.2), (3.4, -21.6))], 0.34, lift=1.6)

    # ---- the cowl round the neck: it lies on the shoulders and hangs down front and back
    n = H.NECK
    c = k.carrier('cowl', n, 'y', -3.4, 11.9, soft=9, along=0.5)
    k.hull('cowl', n, 'crimson', c, k.pick([(-3.3, -0.4), 1, 6.5, 11.6], [-3.2, 8.0, 11.6], [-3.2, 8.0, 11.6]), k.pick(18, 8, 5), out=k.pick(-0.5, 0.2, 0.7), scale=k.pick(0.5, 1), ends=(False, False) if pc else (True, False))
    for s in BOTH:
        with k.side(s):
            if pc:
                for name, v in (('cowlfront', '-z'), ('cowlback', '+z')):
                    k.plate(name, n, 'crimson', c, v, [(0.8, 3.6), (3.4, 0.6), (6.0, 0.4), (11.0, 3.8), (15.8, 7.8), (13.6, 11.4), (2.6, 11.4), (0.8, 9.0)], 14, high=0.7, bevel=0.4, bulge=0.8, rows=2, soft=k.pick(1.2, 0), mid=(7.2, 6.8))
            if pc:
                for v in ('-z', '+z'):                                        # the slits
                    k.mark('seam', n, c, v, [(8.6 * s, 2.8), (8.6 * s, 4.6), (7.4 * s, 8.0), (7.4 * s, 11.2)], 0.3, lift=1.4)
    if pc:
        hoop(k, 'collar', n, 'shell', c, -2.0, 20, w=1.5, h=0.7, section=band)
        hoop(k, 'collarlow', n, 'crimson', c, -0.3, 20, w=1.2, h=0.5, section=band)
        k.cable('gorge', (n, (0, 1.6, 2.0)), (H.HEAD, (0, 3.6, 0.6)), 'rubber', 4.2, 9, 10, rings=0.13, lead=0.1, crease=40)
    else:
        k.cable('gorge', (n, (0, 0, 2.0)), (H.HEAD, (0, 3.6, 0.6)), 'rubber', k.pick(0, 4.2, 4.2), 2, k.pick(0, 6, 4), lead=0.05, crease=100)

    demon_head(k)

    # ---- the waist: a long lacquered spine that ends in the hips' point
    r = H.ROOT
    c = k.carrier('waist', r, 'y', -25.4, 5.6, soft=9, along=0.6)
    k.hull('waist', r, 'night', c, k.pick([(-24.6, -1.4), -21, -14, -7.5, -5, -1, 2, 5.4], [-24.6, -19.5, -6, -1, 5.4], [-24.6, -1, 5.4]), k.pick(14, 6, 4), out=k.pick(-0.5, 0.3, 1.2), scale=k.pick(0.6, 1), ends=(pc, True))
    if pc:
        for v in ('-z', '+z'):
            rib(k, 'keel' + v, r, 'shell', c, v, [(0, -21.5), (0, -14), (0, -6.8)], 7, w=1.7, h=0.9, section=slat)
            for s in BOTH:
                with k.side(s):
                    pipe(k, 'spine' + v, r, 'shell', c, v, [(1.7, -21.6), (2.0, -14), (2.3, -8.5), (4.2, -5.6)], 8, r=0.62, lift=0.3)
                    k.plate('hip' + v, r, 'shell', c, v, [(0.45, -5.8), (2.4, -6.2), (4.4, -4.6), (4.7, -1.4), (2.6, 2.4), (0.45, 4.6)], 12, high=0.8, bevel=0.4, bulge=0.5, rows=1, soft=0.6, mid=(2.2, -1.8))
        for s in BOTH:
            with k.side(s):
                for i in range(6):                                            # the slats of the flanks, swept upward
                    y = -19.8 + 2.5 * i
                    rib(k, f'flank{i}', r, 'shell', c, '+x', [(-2.6, y + 1.7), (1.4, y + 0.6), (5.8, y - 0.8)], 3, w=1.3, h=0.65, section=band)
                k.plate('haunch', r, 'shell', c, '+x', [(-2.6, -4.4), (5.8, -5.2), (6.0, 0.4), (4.0, 3.6), (-1.6, 3.6), (-2.8, 0.2)], 12, high=0.55, bevel=0.35, bulge=0.3, rows=1, soft=0.8)
                p = k.pivot(H.LUPLEG, r)
                k.lathe('hipsocket', r, 'night', p - [1.6, 0, 0], (1, 0.06, 0), [(-1.4, 4.0), (1.6, 4.0), (2.1, 3.6), (2.1, 2.6)], 16, ends=OPEN, crease=40)
        hoop(k, 'waistrim', r, 'shell', c, -6.6, 18, w=0.9, h=0.6)
        k.cable('bellows', (r, (0, -20.0, 2.6)), (t, (0, -4.0, 1.6)), 'rubber', 4.5, 6, 10, rings=0.12, lead=0.1, crease=40, scale=0.4)

    for s in BOTH:
        with k.side(s):
            demon_arm(k)
            demon_leg(k)


def beak(z, side, top, crown, edge, chin, low, n):
    """One outline of the demon's beak at depth z: half width and height of its upper edge, how far its middle rises, its lower
    corner and its underside. n points, symmetrical."""
    half = [(0, top - crown), (side * 0.5, top - crown * 0.55), (side * 0.93, top - 0.25), (side, top + 0.35), (edge * 1.02, (top + chin) / 2 + 0.3), (edge * 0.93, chin - 0.3), (edge * 0.72, low), (0, low + 0.2)]
    if n < 12:
        half = [half[i] for i in (0, 3, 6, 7)] if n < 8 else [half[i] for i in (0, 2, 3, 5, 6, 7)]
    p = half + [(-x, y) for x, y in half[-2:0:-1]]
    return [(x, y, z) for x, y in p]


def demon_head(k):
    pc, close = k.level == 0, k.level <= 1
    n = H.HEAD
    m = k.pick(14, 10, 6)
    # the beak: a wide jaw like a stag beetle's, flat on top, cut off in front
    st = [(-15.9, 9.4, 3.3, 0.2, 8.8, 5.4, 6.4), (-15.3, 10.0, 2.9, 0.4, 9.4, 6.0, 7.2), (-12.5, 10.5, 2.8, 0.7, 9.4, 6.8, 8.0), (-9.4, 10.9, 2.8, 1.2, 9.0, 7.6, 8.8),
          (-8.6, 10.8, 2.6, 5.4, 8.8, 7.6, 8.8), (-6.4, 10.3, 2.3, 5.6, 8.2, 7.6, 8.7), (-3.0, 7.6, 1.6, 5.4, 6.4, 6.2, 7.0), (0.5, 5.6, 0.8, 4.4, 4.6, 4.8, 5.2)]
    if not pc:
        st = [st[i] for i in k.pick([], [0, 3, 4, 7], [0, 3, 4, 7])]
    loft(k, 'beak', n, 'shell', [beak(*q, m) for q in st], crease=k.pick(28, 50))
    # the skull behind it: two lobes and a dark valley between them, running out in a point
    c = k.carrier('skull', n, 'z', -4.0, 8.4, sections=(1,), soft=8, along=0.4)
    if close:
        k.hull('skull', n, 'shell', c, k.pick([-3.6, 2, 7.4, 8.3], [-3.6, 2, 8.3], [-3.6, 8.3]), k.pick(14, 6, 5), out=k.pick(-0.5, 0.2, 0.3), scale=k.pick(0.6, 1))
    # the light: a chevron over the beak's root, in a frame
    x = np.linspace(-10.0, 10.0, k.pick(11, 3, 3))
    up, low, z = -2.5 + 0.47 * abs(x), 0.7 + 0.17 * abs(x), -9.95 + 0.1 * abs(x)
    face = [np.stack([x, up, z + 1.4], 1), np.stack([x, up, z], 1), np.stack([x, (up + low) / 2, z - 0.35], 1), np.stack([x, low, z], 1), np.stack([x, low + 0.3, z + 1.4], 1)]
    if not pc:
        face = [face[0], face[1], face[3]]
    k.rings('visor', n, 'visor', np.stack(face, 1), sheet=True, crease=60)
    if pc:
        e = np.array([(0, -3.0), (3.6, -1.3), (7.4, 0.5), (11.0, 2.4), (7.4, 2.5), (3.6, 1.9), (0, 1.25), (-3.6, 1.9), (-7.4, 2.5), (-11.0, 2.4), (-7.4, 0.5), (-3.6, -1.3)])
        path = np.c_[e, -9.5 + 0.1 * abs(e[:, 0])]
        k.sweep('browframe', n, 'shell', path, [(0.5, -0.8), (0.55, 0.7), (0.2, 1.1), (-0.2, 1.1), (-0.55, 0.7), (-0.5, -0.8)], normals=np.repeat([[0, 0, -1.0]], 12, 0), closed=True, sheet=True, crease=30)
    if pc:
        # the crest between the horns, back to the point
        path, nn = on(c, 'wrap', [(-90, -3.0), (-90, 0.5), (-90, 4.0), (-90, 7.6)], 9, 0.1)
        k.sweep('crest', n, 'shell', path, slat(1.5, 1.0), normals=nn, sheet=True, crease=44)
        for i, (y, w) in enumerate(((4.5, 7.6), (5.6, 7.0), (6.7, 6.2))):       # the slats of the mouth
            k.block(f'mouth{i}', n, 'night', (0, y, -15.7), (2 * w, 0.55, 1.0), 0.2, edges='none')
    for s in BOTH:
        with k.side(s):
            if pc:
                k.ball('lobe', n, 'shell', (3.1, 1.2, 4.3), 3.3, 10, 6)
                k.lathe('lobering', n, 'shell', (3.1, 1.2, 4.3), (0.72, -0.35, 0.62), [(2.2, 2.65), (2.6, 2.7), (2.95, 2.3), (2.5, 1.2)], 12, ends=OPEN, crease=30)
                k.ball('lobelens', n, 'violet', np.array((3.1, 1.2, 4.3)) + np.array((0.72, -0.35, 0.62)) * 1.75, 1.7, 8, 5)
                # the beak's upper lip, and a cheek with bolts
                p = np.array([(9.6, 3.0, -15.5), (10.3, 2.6, -12.5), (10.7, 2.45, -9.0), (10.3, 2.5, -6.2), (7.9, 1.6, -2.8)])
                k.sweep('lip', n, 'shell', curve(p, 9), [(-0.5, -0.5), (-0.55, 0.3), (0, 0.6), (0.55, 0.3), (0.5, -0.5)], normals=np.repeat([[0.5, -1, 0]], 9, 0), crease=30)
                k.lathe('cheek', n, 'shell', (7.9, 4.0, -5.6), (0.92, -0.1, 0.38), [(-1.0, 3.2), (0.9, 3.1), (1.5, 2.5), (1.8, 1.4)], 12, squash=(1.0, 0.8), ends=(False, True), crease=50)
            # the horn: out, up and round to the front
            horn(k, 'horn', n, 'violet', [(3.6, -1.6, 0.6), (6.4, -3.4, 1.8), (10.2, -4.9, 1.6), (14.0, -4.0, -0.8), (16.4, -1.8, -5.0), (17.4, 0.6, -12.8)], k.pick(2.05, 2.2, 2.3), k.pick(18, 5, 3), k.pick(7, 3, 3), rings=k.pick(0.13, 0), power=0.7)
            if pc:
                k.lathe('hornroot', n, 'shell', (4.6, -2.2, 1.1), direction((3.6, -1.6, 0.6), (6.4, -3.4, 1.8)), [(-1.2, 2.5), (0.3, 2.75), (0.9, 2.5), (1.0, 1.7)], 12, ends=OPEN, crease=30)


def demon_arm(k):
    pc = k.level == 0
    # the shoulder: a cap with a brow like a mask's, lames sweeping down under it, a horn on top
    n = H.LSHOULDER
    c = k.carrier('pauldron', n, 'y', -10.6, 8.8, sections=None, soft=10, along=0.6)
    k.hull('pauldron', n, 'shell', c, k.pick([(-9.4, -1.0), -4, 2, 8.7], [-10.0, -5.0, 2.5, 8.7], [-9.8, -3.5, 8.7]), k.pick(16, 6, 4), out=k.pick(-0.4, 0.5, 1.2), scale=k.pick(0.6, 1))
    if pc:
        cap = [(-175, -5.0), (-140, -5.6), (-100, -5.6), (-60, -4.6), (-30, -3.0), (0, -0.4), (30, -3.0), (60, -4.6), (100, -5.6), (140, -5.6), (175, -5.0)]
        for j, (y0, h) in enumerate(((0.0, 1.35), (-2.2, 1.35))):       # the brow: three lips, one over the other
            rib(k, f'brow{j}', n, 'shell', c, 'wrap', [(a, y + y0 * (1 - 0.25 * abs(a) / 175)) for a, y in cap], 13, w=2.6, h=h * 0.75, section=slat)
        k.hull('cap', n, 'shell', c, [(-9.9, 0.5), (-8.8, 0.7), (-7.2, 0.75), (-6.0, 0.7)], 16, ends=(True, False), crease=40)
        for j in range(4):                                                    # the lames, front and back, falling away from the middle
            for v, d in (('fore', -1), ('aft', 1)):
                a0 = 10 + 30 * j
                rib(k, f'lame{j}{v}', n, 'shell', c, 'wrap', [(d * a0, 0.4 - 1.05 * j), (d * (a0 + 14), 3.2 - 0.9 * j), (d * (a0 + 34), 6.0 - 0.7 * j), (d * (a0 + 46), 8.2 - 0.6 * j)], 7, w=5.6, h=1.25, section=lame if d < 0 else lambda w, h: [(-a, b) for a, b in lame(w, h)[::-1]])
        rib(k, 'stem', n, 'shell', c, 'wrap', [(0, 1.2), (0, 4.6), (0, 8.2)], 5, w=2.0, h=0.9, section=slat)
        k.lathe('hornseat', n, 'shell', (11.6, -7.0, 3.0), (0.25, -1, 0.0), [(-0.6, 2.7), (1.0, 2.5), (1.7, 2.1), (1.7, 1.4)], 12, ends=OPEN, crease=30)
    horn(k, 'shoulderhorn', n, 'violet', [(11.3, -6.2, 3.0), (13.2, -10.6, 3.2), (14.2, -14.4, 3.4), (13.2, -21.8, 3.0)], k.pick(1.85, 2.0, 2.2), k.pick(13, 3, 3), k.pick(7, 3, 3), rings=k.pick(0.12, 0), power=0.75)

    # the upper arm: a fluted spindle
    u = H.LUPARM
    c = k.carrier('spindle', u, 'y', 0.6, 19.8, soft=9, along=0.6)
    if pc:
        k.ball('armball', u, 'night', (-0.6, 0.6, -0.6), 3.4, 8, 5)
        k.hull('spindle', u, 'night', c, [2, 9, 19.6], 10, out=-0.9, scale=0.5)
        for i, (a, w) in enumerate(((0, 2.6), (72, 2.4), (144, 2.4), (216, 2.4), (288, 2.4))):
            rib(k, f'flute{i}', u, 'shell', c, 'wrap', [(a - 4, 2.6), (a, 6.0), (a + 2, 11.0), (a, 17.4)], 5, w=w, h=0.5, section=band, taper=1.6)
        for y, w in ((3.4, 1.3), (16.8, 1.3)):
            hoop(k, 'armring', u, 'night', c, y, 10, w=w, h=0.75, section=band)
        e = k.pivot(H.LLOWARM, u)
        k.block('fork', u, 'violet', e + (-0.4, -2.0, 0.4), (5.0, 3.4, 3.8), 0.6)
    else:
        k.hull('spindle', u, 'shell', c, k.pick([], [0.8, 10.5, 19.6], [0.8, 19.6]), k.pick(0, 6, 4), out=k.pick(0, 0.2, 1.2), ends=OPEN, crease=60)

    # the forearm: a gauntlet of four lames under two great plates, the outer one drawn out into a spur past the elbow
    n = H.LLOWARM
    c = k.carrier('gauntlet', n, 'y', 0.4, 20.8, soft=8, along=0.6)
    k.hull('gauntlet', n, 'night', c, k.pick([(0.5, -1.0), 7, 15, 20.7], [0.6, 6, 20.7], [0.6, 20.7]), k.pick(14, 6, 5), out=k.pick(-0.6, 0.6, 1.5), scale=k.pick(0.5, 1))
    if pc:
        for name, a, low in (('guard', 0, 9.9), ('guardin', 180, 8.6)):          # two shells, a dark slit between them front and back
            k.plate(name, n, 'vambrace', c, 'wrap', [(a - 80, 1.0), (a - 30, 0.6), (a + 30, 0.6), (a + 80, 1.0), (a + 76, low - 2.6), (a + 34, low - 1.0), (a, low + 0.8), (a - 34, low - 1.0), (a - 76, low - 2.6)], 18, high=0.8, bevel=0.45, bulge=0.7, rows=2, soft=0.8, mid=(a, 4.8), deep=0.8)
        for i, y in enumerate((11.2, 13.9, 16.6, 19.3)):                            # the lames of the wrist, pointed like the guard above them
            rib(k, f'wristlame{i}', n, 'vambrace', c, 'wrap', [(-160, y - 0.4), (-115, y - 1.4), (-55, y - 0.9), (0, y + 1.0), (55, y - 0.9), (115, y - 1.4), (160, y - 0.4)], 12, w=2.7, h=0.95 - 0.08 * i, section=band)
        k.lathe('elbow', n, 'night', (-0.6, 0, -4.4), (0, 0, 1), [(0, 1.7), (0.3, 2.4), (8.4, 2.4), (8.7, 1.7)], 12, ends=OPEN)
        for z, w in ((-4.4, -1), (4.3, 1)):
            k.lathe('elbowpin', n, 'chrome', (-0.6, 0, z), (0, 0, w), [(-0.1, 1.7), (0.5, 1.6), (0.9, 0.9)], 10, ends=(False, True), crease=35)
        k.cable('armhose', (u, (1.6, 12.0, -3.6)), (n, (3.6, 4.6, -4.4)), 'rubber', 0.6, 8, 5, sag=(0.6, 0, -2.0), lead=0.15, crease=70)
    blade = []                                                                # keel outward, flat inward, wide where the guard ends
    for y, z, x0, x1 in k.pick([(6.6, 4.6, 5.0, 9.0), (4.0, 6.0, 4.2, 10.0), (0.8, 6.3, 3.4, 10.4), (-2.4, 3.9, 5.4, 10.7), (-5.8, 0.15, 10.0, 10.6)],
                               [(5.0, 5.4, 4.4, 10.0), (0.8, 6.3, 3.4, 10.4), (-5.8, 0.15, 10.0, 10.6)], [(3.0, 6.0, 3.8, 10.4), (-5.8, 0.15, 10.0, 10.6)]):
        q = [(x1, 0), ((x0 + x1) / 2 + 0.6, z * 0.62), (x0 + 0.9, z), (x0, z * 0.8), (x0, -z * 0.8), (x0 + 0.9, -z), ((x0 + x1) / 2 + 0.6, -z * 0.62)]
        q = q if pc else [q[0], q[2], q[5]]
        blade.append([(x, y, w) for x, w in q])
    loft(k, 'spur', n, 'vambrace', blade, ends=(True, True) if pc else (False, True), crease=30)
    if pc:
        spike(k, 'spurin', n, 'vambrace', (-4.6, 3.6, 0), (-7.6, -1.2, 0), 5.0, 3.2, (1, 0.3, 0), seg=8, waist=0.62)
    hand(k, H.LHAND, 'violet')


def demon_leg(k):
    pc, close = k.level == 0, k.level <= 1
    # the thigh: long polished shells round a piston
    n = H.LUPLEG
    knee = k.pivot(H.LLOWLEG, n)
    c = k.carrier('thigh', n, 'y', -4.4, 36.6, soft=8, along=0.8)
    if pc:
        k.ball('hipball', n, 'night', (0.6, 0.6, 0.2), 4.2, 9, 5)
        k.hull('thigh', n, 'night', c, [-1, 10, 24, 35.5], 12, out=-1.1, scale=0.5)
        for name, a0 in (('front', -100), ('out', -20), ('back', 80), ('in', 170)):
            wide = {'front': 36, 'out': 34, 'back': 42, 'in': 34}[name]
            top = -4.6 if name == 'out' else -0.6
            k.plate('cuisse' + name, n, 'violet', c, 'wrap', [(a0 - wide, top + 3), (a0 - wide * 0.4, top), (a0 + wide * 0.4, top), (a0 + wide, top + 3), (a0 + wide, 20), (a0 + wide * 0.55, 31.5), (a0, 33.6), (a0 - wide * 0.55, 31.5), (a0 - wide, 20)],
                    14, high=0.35, bevel=0.3, bulge=0.5, rows=2, soft=1.4, mid=(a0, 14), deep=1.4, crease=50)
        for y, h in ((13.0, 0.75), (32.0, 0.9)):
            hoop(k, f'garter{int(y)}', n, 'night', c, y, 16, w=1.7, h=h, section=band)
        k.block('kneefork', n, 'violet', knee + (0.2, -2.2, 0.0), (5.4, 4.8, 5.6), 0.7)
        k.cable('thighhose', (n, (-0.6, 22.0, 5.2)), (H.LLOWLEG, (-1.6, 3.0, 7.4)), 'rubber', 0.65, 8, 5, sag=(0, 0, 1.4), lead=0.2, crease=70)
    else:
        k.hull('thigh', n, 'violet', c, k.pick([], [-4.2, 3.0, 36.6], [-4.0, 5, 36.6]), k.pick(0, 6, 4), out=k.pick(0, 0.7, 1.9), ends=(True, False), crease=60)

    # the greave: a keeled blade in front, drawn out into a spike above the knee, a fluted calf behind
    n = H.LLOWLEG
    c = k.carrier('greave', n, 'y', -2.8, 29.6, soft=6, along=0.5)
    k.hull('greave', n, 'shell', c, k.pick([(-2.6, -0.8), 1, 9, 19, 29.5], [-4.2, 4, 13, 29.5], [-4.0, 9, 29.5]), k.pick(16, 6, 4), out=k.pick(-0.5, 0.5, 2.1), scale=k.pick(0.6, 1))
    keel = [(1.0, -12.0, -13.0), (1.0, -5.0, -11.8), (1.0, 2.0, -10.4), (1.0, 12.0, -7.6), (1.0, 21.0, -5.0), (1.0, 29.4, -2.9)]
    wing = [(1.0, -11.0, -12.0), (4.4, -6.0, -8.0), (6.0, 0.0, -5.4), (6.0, 11.0, -3.6), (5.6, 20.0, -2.4), (5.4, 29.0, -1.0)]
    m = k.pick(10, 4, 3)
    a, b = curve(keel, m), curve(wing, m)
    d = b * [-1, 1, 1] + [2.0, 0, 0]
    back = np.array([0, 0, k.pick(1.5, 2.0, 2.0)])
    mid = lambda p, q, f: p + (q - p) * f
    if pc:                                                                    # a keel, a face, a rim, and round to the back
        rows = [mid(a, b, 0.0) + [0, 0, -0.5], mid(a, b, 0.14), mid(a, b, 0.82) + [0.25, 0, -0.35], b + [0.3, 0, 0], b + back, a + back * 1.2, d + back, d - [0.3, 0, 0], mid(a, d, 0.82) + [-0.25, 0, -0.35], mid(a, d, 0.14)]
    else:
        rows = [a, b, b + back, d + back, d]
    loft(k, 'shin', n, 'shell', np.stack(rows, 1), crease=k.pick(24, 40))
    calf = [(20, 1.6), (50, -1.6), (90, -2.6), (130, -1.6), (160, 1.6), (163, 12.0), (155, 22.0), (90, 25.6), (25, 22.0), (17, 12.0)]
    if pc:
        k.plate('calf', n, 'shell', c, 'wrap', calf, 20, high=0.7, bevel=0.45, bulge=0.9, rows=2, soft=1.6, mid=(90, 11.0))
        for s in BOTH:                                                        # the groove between blade and calf, with its two pipes
            v = '+x' if s > 0 else '-x'
            for j, z in enumerate((0.4, 2.2)):
                pipe(k, f'shinpipe{j}{v}', n, ('shell', 'chrome')[j], c, v, [(z - 0.6, 0.0), (z, 12.0), (z + 0.7, 26.0)], 5, r=0.55, lift=0.2)
            k.plate('kneeboss' + v, n, 'shell', c, v, [(-1.6, -1.6), (3.0, -2.6), (4.8, 0.6), (3.2, 3.6), (-0.6, 3.6), (-2.4, 1.0)], 12, high=1.5, bevel=0.5, bulge=0.3, rows=1, soft=1.2)
        rib(k, 'anklearch', n, 'shell', c, 'wrap', [(-165, 28.6), (-190, 25.4), (-220, 24.4), (-255, 28.2), (-270, 28.8), (-285, 28.2), (-320, 24.4), (-350, 25.4), (-375, 28.6)], 22, w=1.5, h=0.9, section=band)
        hoop(k, 'anklerim', n, 'night', c, 29.0, 16, w=1.0, h=0.6, section=band)
    k.mark('line', n, c, 'wrap', [(90, 0.6), (112, 7.5), (112, 17.0), (98, 22.5), (82, 22.5), (68, 17.0), (68, 7.5), (90, 0.6)], 0.3, lift=1.4)
    k.mark('bolt', n, c, 'wrap', [(90 + x, y) for x in (-58, 58) for y in (3.0, 19.0)], 0.34, lift=1.0)

    # the boot: crimson, a lacquered instep down to the toes, three studs a side, a welt round the sole
    f = H.LFOOT
    c = k.carrier('boot', f, 'z', -12.8, 4.6, soft=7, along=0.4)
    k.hull('boot', f, 'crimson', c, k.pick([(4.4, -0.9), (2.4, 0), (-3.4, 0), (-10.0, 0), (-10.4, 0.55), (-12.0, 0.6), (-12.7, 0.1)], [4.2, -2.5, -8.6, -12.7], [4.2, -8.2, -12.7]), k.pick(16, 6, 4), out=k.pick(0, 0.6, 2.3), crease=k.pick(30, 34), ends=(False, True))
    if pc:
        k.cable('ankle', (H.LLOWLEG, (0.8, 26.0, 6.0)), (f, (0.9, -0.6, -1.6)), 'rubber', 4.0, 6, 10, rings=0.1, lead=0.2, crease=60, scale=0.4)
        for v in ('+x', '-x'):
            for i, (y, z, q) in enumerate(((0.0, 0.0, 1.9), (-5.6, -4.4, 1.6), (-10.6, -7.9, 1.2))):
                p, nn = c.view(v, [(y, z)])
                k.lathe(f'stud{i}', f, 'crimson', p[0] - nn[0] * 0.3, nn[0], [(0, q), (0.9, q), (1.25, q * 0.84), (0.5, q * 0.52)], 10, ends=OPEN, crease=35)
                k.lathe(f'studeye{i}', f, 'night', p[0], nn[0], [(0.2, q * 0.6), (0.75, q * 0.3)], 8, ends=(False, True), crease=60)
        # the instep: three ridges that spread toward the toes
        top = lambda q, m_, up: np.array([(x, y, z + up) for x, y, z in curve(q, m_)])
        for i, (x0, x1) in enumerate(((0.7, -3.6), (1.0, 1.0), (1.3, 5.6))):
            q = [(x0, -2.6, 2.3), ((x0 * 2 + x1) / 3, -7.5, -1.6), ((x0 + 2 * x1) / 3, -13.0, -6.2), (x1, -18.2, -8.6)]
            k.sweep(f'instep{i}', f, 'shell', top(q, 9, 0.0), [(-1.9, -1.8), (-1.6, 0.5), (0, 1.35), (1.6, 0.5), (1.9, -1.8)], normals=np.repeat([[0, -0.55, 0.83]], 9, 0), widths=np.r_[np.linspace(0.6, 1.2, 8), 0.95], crease=28)
    elif close:
        loft(k, 'instep', f, 'shell', [[(-0.2, -2.6, 2.4), (2.2, -2.6, 2.4), (2.2, -2.8, 0.0), (-0.2, -2.8, 0.0)], [(-4.4, -18.8, -7.6), (6.4, -18.8, -7.6), (6.4, -18.8, -11.6), (-4.4, -18.8, -11.6)]], ends=(False, True), crease=30)


class Demon(Robot):
    """Models 17 and 24: the same parts, told apart by the paint. His shell, horns and staff mirror one picture, the staff's claws
    the chrome all robots share; its yellow knot stays the original's."""
    painted, groups, metal, seam = ('body',), 3, 1, True
    mirrors = {'violet': (1, 994), 'chrome': (2, 735)}
    lamp, near = (255, 226, 0), 42
    PALETTE = {'crimson': ((993, 997), True), 'shell': ((996, 998, 999, 1000), True), 'metal': ((735,), False)}
    CHANGING = {993, 994, 995, 996, 997, 998, 999, 1000}

    def __init__(self):
        super().__init__('demon', 17, 2, weapon=True, paints=2, lights=None)

    def frames(self, texset):
        return range(2 if texset in self.CHANGING else 1)

    def group(self, node):
        return 0

    def is_body(self, node, s):
        return node != H.RHAND or s.texset in (994, 735) and bool(s.flags & REFLECT)

    def representatives(self, group):
        return ((H.TORSO,), (H.LUPLEG,), (H.RHAND,))[group]


# ---- the hooded walker ----

def oval(w, f, b, n, flat=2.6):
    """An outline (x, z) w wide to either side and from f in front to b behind: between an ellipse and a box. Starts in front."""
    a = np.arange(n) * 2 * np.pi / n
    c, s = np.sin(a), -np.cos(a)
    p = 2.0 / flat
    return np.stack([np.sign(c) * abs(c) ** p * w, (f + b) / 2 + np.sign(s) * abs(s) ** p * (b - f) / 2], 1)


def clipped(c, k, at, sign=-1):
    """A carrier cut off flat: nothing of it lies past `at` on its axis k ('x', 'y' or 'z') toward sign (-z is the front)."""
    j = c.o.index('xyz'.index(k))
    d = np.maximum((np.cos, np.sin)[j](c.th) * sign, 1e-3)
    c.r = np.where(d > 1e-3, np.minimum(c.r, (at - c.c[:, j:j + 1]) * sign / d), c.r)
    return c


def slope(a, b):
    """The direction from a to b in the plane of the body, given as (y, z)."""
    d = np.array([0, b[0] - a[0], b[1] - a[1]], float)
    return d / np.linalg.norm(d)


def walker(k):
    """The hooded walker: one shell for head and shoulders over an open cage of ribs, ribbed plates down the front and rollers on the
    back, bare chrome limbs between heavy orange gauntlets and greaves."""
    pc = k.level == 0
    t = H.TORSO
    # ---- the cage: a dark core with chrome bars in both flanks
    c = k.carrier('cage', t, 'y', -24.0, 5.6, soft=5, along=0.5)
    k.hull('cage', t, 'dark', c, k.pick([(-23.5, -1.5), (-19, -1.2), (-12, -0.8), (-5, -0.8), (0, -0.8), (4.6, -1.0)], [-18, -4, 4.6], [-18, 4.6]), k.pick(18, 8, 6), out=k.pick(0, -1.6, -1.6), scale=k.pick(0.6, 1))
    # ---- the hood
    n = k.pick(24, 12, 8)
    e = k.pick(0, 0.2, 0.7)                                                  # a coarse outline cuts the corners
    ring = lambda y, w, f, b, flat=2.6: np.insert(oval(w + e, f - e, b + e, n, flat), 1, y, 1)
    tall = [(-41.9, 4.4, 1.0, 5.8, 2.4), (-41.4, 5.6, -0.4, 7.0, 2.5), (-39.4, 7.2, -2.4, 8.6, 2.6), (-36.6, 8.3, -4.2, 10.0, 2.7), (-34.7, 8.9, -5.2, 11.0, 2.8), (-30.4, 10.4, -7.6, 13.0, 2.8),
            (-27.5, 11.8, -9.2, 14.6, 2.9), (-24.0, 12.0, -10.8, 16.4, 3.0), (-19.0, 11.0, -11.4, 16.6, 3.2), (-14.6, 8.4, -11.8, 16.2, 3.4)]
    loft(k, 'hood', t, 'hood', [ring(*q) for q in (tall if pc else [tall[i] for i in k.pick([], [0, 2, 5, 7, 9], [0, 3, 7, 9])])], ends=(True, False), crease=k.pick(36, 55))
    # the light: a slit across the brow, in a deep dark slot
    if pc:
        x = np.linspace(-7.9, 7.9, 11)
        z = lambda y, d: np.interp(y, [q[0] for q in tall], [q[2] for q in tall]) + 0.055 * abs(x) ** 1.6 * 0.6 - d
        row = lambda y, d, e=0.0: np.stack([x, np.full(11, y) + e * abs(x) / 8, z(y, d)], 1)
        k.rings('visor', t, 'visor', np.stack([row(-34.0, -1.0), row(-33.8, 0.55), row(-32.4, 0.85), row(-31.1, 0.55), row(-30.9, -1.0)], 1), sheet=True, crease=60)
        path = np.concatenate([row(-34.6, 0.1), row(-30.4, 0.1)[::-1]])
        k.sweep('slot', t, 'dark', path, [(0.7, -0.9), (0.7, 0.9), (0.35, 1.25), (-0.35, 1.25), (-0.7, 0.8), (-0.7, -0.9)], normals=np.repeat([[0, -0.45, -0.9]], 22, 0), closed=True, sheet=True, crease=30)
        x = np.linspace(-9.0, 9.0, 13)
        z = lambda y, d: np.interp(y, [q[0] for q in tall], [q[2] for q in tall]) + 0.012 * abs(x) ** 2.35 - d
        for i, (y, w) in enumerate(((-35.9, 1.9), (-28.2, 3.3), (-24.0, 3.5), (-19.8, 3.4), (-16.0, 2.6))):    # the brow's edge, then the lames of the jaw
            path = np.stack([x * (1, 1.05, 1.1, 1.0, 0.86)[i], y - 0.9 * (abs(x) / 9) ** 2 * (1 if i else -1.6), z(y, 0.0)], 1)
            nn = np.stack([x * 0.075, np.full(13, -0.45 if i < 3 else -0.05), np.full(13, -1.0)], 1)
            k.sweep(f'jaw{i}', t, 'hood', path, slat(w, 1.15 if i else 0.8), normals=nn, sheet=True, crease=44, taper=1.6)
        # panel lines over the crown and a spine of three vents behind it
        for i in range(3):
            y = -36.0 + 3.4 * i
            b = np.interp(y, [q[0] for q in tall], [q[3] for q in tall])
            k.block(f'vent{i}', t, 'dark', (0, y, b - 0.1), (7.4 + 1.2 * i, 1.5, 1.4), 0.3, y=slope((-39.4, 8.6), (-24.0, 16.4)))
    else:
        k.rings('visor', t, 'visor', np.stack([np.array([(-7.6, y, z + 1.7), (0, y, z), (7.6, y, z + 1.7)]) for y, z in k.pick([], [(-34.0, -4.6), (-34.0, -6.4), (-30.7, -8.2), (-30.7, -6.0)], [(-34.0, -4.6), (-34.0, -6.4), (-30.7, -8.2), (-30.7, -6.0)])], 1), sheet=True, crease=60)

    # ---- the breastplate's keel: a frame that narrows downward with three plates in it
    a, b = np.array((-14.6, -12.7)), np.array((6.6, -5.0))                       # (y, z) of its face, top and bottom
    down = slope(a, b)
    out = np.array([0, down[2], -down[1]])
    face = lambda f: np.array([0, *(a + (b - a) * f)])
    wide = lambda f: 7.4 - 2.7 * f
    rows = []
    for f in k.pick([-0.03, 0.02, 0.5, 0.97, 1.0], [0, 1], [0, 1]):
        w, m = wide(f), face(f)
        e = 0.5 if pc and f in (-0.03, 1.0) else 0
        o = [(-w + e, -5.6), (-w + e, -0.8), (-w + 0.8 + e, -e), (w - 0.8 - e, -e), (w - e, -0.8), (w - e, -5.6)] if pc else [(-w, -5.6), (-w, 0), (w, 0), (w, -5.6)]
        rows.append([m + np.array([x, 0, 0]) + out * h for x, h in o])
    loft(k, 'keel', t, 'hood', rows, crease=28)
    if pc:
        k.block('keelbed', t, 'dark', face(0.48), (10.4, 20.6, 1.0), 0.2, y=down, taper=(0.68, 1))
        for i, (f, h, g) in enumerate(((0.16, 6.0, 0.0), (0.465, 4.4, 0.0), (0.72, 4.0, 0.0))):
            w = wide(f) * 2 - 5.4
            k.block(f'keelplate{i}', t, 'plate', face(f) + out * 0.35, (w, h, 1.7), 0.5, y=down, taper=(0.92, 1))
        for s in BOTH:
            with k.side(s):
                k.block('keelrail', t, 'hood', face(0.47) + [5.35, 0, 0] + out * 0.3, (1.5, 21.6, 1.6), 0.4, y=down + [-0.115, 0, 0], x=(1, 0.1, 0))
                k.lathe('keelbolt', t, 'plate', face(0.01) + [6.1, 0, 0] + out * 0.9, out, [(0, 0.75), (0.4, 0.7), (0.55, 0.4)], 8, ends=(False, True), crease=40)

    # ---- the back: a slab from wing to wing with four rollers let into it
    slab = [(-23.0, 20.5, 14.8, 19.0), (-20.4, 20.8, 14.6, 20.2), (-10.5, 15.2, 13.8, 18.4), (-1.0, 9.4, 12.8, 16.4), (0.2, 8.8, 12.6, 15.6)]
    rows = []
    for y, w, z0, z1 in (slab if pc else [slab[i] for i in (0, 2, 4)]):
        q = min(9.4, w - 0.6)
        rows.append([(-w, y, z0), (-w, y, z0 - 2.0), (w, y, z0 - 2.0), (w, y, z0), (q, y, z1), (-q, y, z1)])
    loft(k, 'slab', t, 'hood', rows, crease=30)
    if pc:
        m = lambda y: np.array([0, y, np.interp(y, [q[0] for q in slab], [q[3] for q in slab])])
        k.block('rollerbed', t, 'dark', (m(-19.6) + m(-1.8)) / 2 + [0, 0, 0.1], (16.6, 19.2, 1.0), 0.2, y=slope((-20.4, 20.2), (-1.0, 16.4)))
        for i, y in enumerate((-18.0, -12.9, -7.9, -3.2)):
            r = (2.35, 2.25, 2.1, 1.8)[i]
            q = m(y) + [0, 0, -0.3]
            k.lathe('roller', t, 'plate', q - [7.6, 0, 0], (1, 0, 0), [(0, r * 0.6), (0.4, r), (4.8, r), (5.05, r * 0.86), (5.3, r), (9.9, r), (10.15, r * 0.86), (10.4, r), (14.8, r), (15.2, r * 0.6)], 10, ends=OPEN, crease=40)
        path = np.array([(-9.0, -21.2), (9.0, -21.2), (9.0, -11.0), (8.7, -0.7), (-8.7, -0.7), (-9.0, -11.0)])
        k.sweep('rollerframe', t, 'hood', np.array([m(y) + [x, 0, 0] for x, y in path]), [(1.0, -0.8), (0.95, 0.8), (0.45, 1.3), (-0.45, 1.3), (-0.95, 0.8), (-1.0, -0.8)], normals=np.repeat([[0, -0.2, 1.0]], 6, 0), closed=True, sheet=True, crease=30)
    for s in BOTH:
        with k.side(s):
            walker_side(k, c, pc)

    # ---- the waist: a ringed column that bends, chrome rods round it
    r = H.ROOT
    k.cable('column', (r, (0, -2.0, 1.0)), (t, (0, -1.0, 1.6)), 'chrome', k.pick(5.2, 5.6, 5.8), k.pick(13, 2, 2), k.pick(14, 6, 4), rings=k.pick(0.13, 0), lead=k.pick(0.12, 0.05), crease=k.pick(40, 100))
    c = k.carrier('bowl', r, 'y', -3.0, 6.8, sections=(1, 2), soft=7, along=0.5)
    k.hull('bowl', r, 'dark' if pc else 'hood', c, k.pick([(-2.8, -1.2), (0, -0.7), (4, -0.6), (6.6, -0.9)], [-3.6, 1.0, 6.8], [-3.6, 6.8]), k.pick(20, 8, 6), out=k.pick(0, 0.2, 0.4), scale=k.pick(0.6, 1))
    if pc:
        k.hull('bowlrim', r, 'hood', c, [(-4.6, -0.9), (-4.6, 0.7), (-4.0, 1.0), (-2.4, 0.9), (-2.0, 0.3), (-2.0, -0.9)], 24, ends=OPEN, crease=30)
        k.lathe('seat', r, 'steel', (0, -5.4, 1.0), (0, 1, 0), [(0, 5.9), (0.4, 6.5), (1.4, 6.5), (3.0, 7.4)], 20, ends=OPEN, crease=35)
        for v in ('-z', '+z'):                                                # the shield in front and behind: louvres in an orange frame
            k.plate('shield' + v, r, 'hood', c, v, [(-4.8, -3.4), (4.8, -3.4), (5.0, 0.6), (3.4, 6.4), (-3.4, 6.4), (-5.0, 0.6)], 14, high=1.3, bevel=0.45, soft=0.8, rows=1, dish=0.0)
            for i, (y, w) in enumerate(((-0.8, 3.3), (2.0, 2.9), (4.7, 2.3))):
                p, nn = c.view(v, [(0, y)])
                k.block(f'louvre{i}', r, 'plate', p[0] + nn[0] * 1.3, (2 * w, 1.5, 1.6), 0.45, y=np.cross(nn[0], (1, 0, 0)) * (1 if v == '+z' else 1), crease=30)
                k.block(f'louvrebed{i}', r, 'dark', p[0] + nn[0] * 1.1, (2 * w + 1.0, 2.3, 0.9), 0.2, y=np.cross(nn[0], (1, 0, 0)))
    for s in BOTH:
        with k.side(s):
            # the hip guards: thick plates that lean outward
            st = [(-8.6, 0.6), (-7.8, 0.0), (8.6, 0.0), (9.4, 0.6)] if pc else [(-8.4, 0.2), (9.2, 0.2)]
            rows = []
            for z, e in st:
                f = 1.0 if z < 0 else 0.92
                q = [(4.6, -1.2), (9.9, -7.6), (11.6, -7.8), (14.2 * f, -4.4), (13.7 * f, -3.2), (6.0, 5.2), (4.4, 4.6)] if pc else [(4.6, -1.2), (10.6, -7.8), (14.2 * f, -4.0), (5.2, 5.4)]
                m = np.mean(q, 0)
                rows.append([(*(np.array(p) + (m - p) * 0.12 * (e > 0)), z) for p in q])
            loft(k, 'hipguard', r, 'hood', rows, crease=28)
            if pc:
                k.lathe('hipsocket', r, 'dark', k.pivot(H.LUPLEG, r) + [-0.4, -0.4, 0], (0.25, 1, 0), [(-2.0, 4.4), (1.6, 4.6), (2.2, 4.2), (2.2, 3.0)], 16, ends=OPEN, crease=40)
            walker_arm(k)
            walker_leg(k)


def walker_side(k, c, pc):
    """One wing of the hood and the flank under it."""
    t = H.TORSO
    ridge_ = lambda x: np.interp(x, [9.0, 12.4, 16.6, 22.4], [-27.6, -27.6, -32.4, -28.0])
    foot = lambda x: np.interp(x, [9.0, 14.0, 22.4], [-15.4, -18.4, -24.4])
    rows = []
    for x, e in ([(8.6, 0), (12.4, 0), (14.6, 0), (16.6, 0), (19.6, 0), (22.0, 0), (22.6, 0.7)] if pc else k.pick([], [(9.0, 0), (12.4, 0), (16.6, 0), (22.5, 0)], [(9.0, 0), (16.6, 0), (22.5, 0)])):
        y, f = ridge_(x) + e, foot(x) - e
        if pc:
            q = [(-7.0 + e, f), (-6.9 + e, y + 2.6), (-5.0, y + 0.7), (-1.0, y), (5.0, y - 0.1), (11.0, y + 0.6), (14.0, y + 1.8), (15.4 - e, y + 4.0), (15.2 - e, min(f + 3.0, -20.0)),
                 (12.6, min(f + 3.0, -20.0) - 0.2), (11.8, y + 5.0), (8.0, y + 3.7), (-1.0, y + 3.5), (-4.0, y + 5.0), (-4.6, f)]
        else:
            q = [(-7.0, f), (-6.4, y + 1.2), (14.0, y + 1.0), (15.4, -20.6), (12.0, y + 5.0), (-4.0, y + 5.0)]
        rows.append([(x, v, z) for z, v in q])
    loft(k, 'wing', t, 'hood', rows, ends=(False, True), crease=k.pick(34, 40))
    if not pc:
        return
    # the arch' rim, a joint for the arm, a rib over the wing
    k.lathe('armseat', t, 'dark', (12.6, -17.6, 6.7), (1, 0.05, 0), [(-3.0, 5.2), (0.0, 5.2), (0.6, 4.7), (0.6, 3.6), (-0.6, 3.2)], 18, ends=OPEN, crease=35)
    k.lathe('armseatring', t, 'chrome', (12.8, -17.6, 6.7), (1, 0.05, 0), [(-0.4, 3.6), (0.9, 3.6), (1.2, 3.2), (1.0, 2.6)], 16, ends=OPEN, crease=40)
    for i, x in enumerate((15.2, 18.4)):
        y = ridge_(x)
        path = np.array([(x, y + 3.0, -7.0), (x, y + 0.8, -5.2), (x, y - 0.1, -1.0), (x, y - 0.2, 5.0), (x, y + 0.5, 11.0), (x, y + 1.8, 14.2), (x, y + 4.0, 15.5)])
        k.sweep(f'wingrib{i}', t, 'hood', path, band(1.7, 0.65), normals=np.array([(0, -0.3, -1), (0, -0.8, -0.6), (0, -1, -0.15), (0, -1, 0.05), (0, -1, 0.2), (0, -0.6, 0.7), (0, -0.1, 1.0)]), sheet=True, crease=44)
    # the flank: bars, a cross rail, framed panes below it, the edge of the shell
    for i in range(8):
        z = 0.0 + 1.35 * i
        pipe(k, 'bar', t, 'chrome', c, '+x', [(z, -21.0), (z, -13.0), (z, -6.6)], 4, r=0.5, lift=0.0)
    rib(k, 'rail', t, 'plate', c, '+x', [(-3.4, -5.0), (4.0, -4.9), (11.6, -4.8)], 5, w=1.7, h=0.8, section=slat)
    for z, name in ((-2.7, 'fore'), (11.4, 'aft')):
        for j, (y0, y1) in enumerate(((-20.0, -15.6), (-14.8, -11.0), (-10.2, -6.6))):
            rib(k, f'post{j}{name}', t, 'plate', c, '+x', [(z, y0), (z, y1)], 3, w=1.9, h=0.7, section=slat)
    for j, q in enumerate(([(-3.0, -3.4), (0.4, -3.4), (0.4, 2.6), (-2.6, 4.0)], [(1.2, -3.4), (4.8, -3.4), (4.8, 0.9), (1.2, 2.3)], [(5.6, -3.4), (9.8, -3.4), (9.8, -1.2), (5.6, 0.6)])):
        k.plate(f'pane{j}', t, 'plate', c, '+x', q, 8, high=0.6, bevel=0.35, bulge=0.15, rows=1)
    pipe(k, 'sill', t, 'hood', c, '+x', [(-4.0, 5.0), (3.6, 3.2), (12.0, -0.4)], 6, r=0.95, lift=0.2)


def walker_arm(k):
    pc = k.level == 0
    # the shoulder has no part of its own in the original: the ball sits in the wing's joint and moves with the arm
    u = H.LUPARM
    e = k.pivot(H.LLOWARM, u)
    a = np.array((1.4, 0.0, -0.6))
    d = e + (0.6, 0, 0.4) - a
    long = np.linalg.norm(d)
    if pc:
        k.ball('armball', u, 'chrome', (1.2, 0.0, -0.4), 3.3, 10, 6)
        k.lathe('armtube', u, 'chrome', a, d, [(1.6, 2.2), (2.4, 2.8), (4.1, 2.8), (4.5, 2.3), (4.9, 2.7), (11.4, 2.55), (11.8, 2.1), (12.2, 2.5), (16.0, 2.35), (17.0, 1.7)], 10, ends=OPEN, crease=30)
        k.lathe('armshaft', u, 'chrome', a, d, [(16.0, 1.5), (long - 0.8, 1.5)], 10, ends=OPEN)
        for y in (4.5, 11.8):
            k.lathe('armseal', u, 'rubber', a, d, [(y - 0.35, 2.2), (y - 0.3, 2.55), (y + 0.3, 2.55), (y + 0.35, 2.2)], 10, ends=OPEN, crease=40)
        k.block('fork', u, 'steel', e + (0.6, -1.9, 0.4), (4.6, 3.2, 4.4), 0.6, y=d)
        k.cable('armhose', (u, (3.4, 5.0, 1.4)), (H.LLOWARM, (3.0, 3.6, 5.2)), 'rubber', 0.62, 10, 6, sag=(0.6, 0, 1.6), lead=0.15, crease=70)
    else:
        k.lathe('armtube', u, 'chrome', a, d, [(-1.6, 2.8), (long, 2.4)], k.pick(0, 6, 4), ends=OPEN, crease=100)

    # the gauntlet: bands of orange and grey, a chrome fin on the outside, triangles of grey under it
    n = H.LLOWARM
    c = k.carrier('gauntlet', n, 'y', 0.3, 20.8, sections=(1,), soft=7, along=0.35)
    k.hull('gauntlet', n, 'dark' if pc else 'hood', c, k.pick([(0.4, -1.6), 7, 14, (20.8, -1.2)], [0.3, 7.0, 14, 20.8], [0.3, 7.0, 20.8]), k.pick(14, 8, 6), out=k.pick(-1.0, 0.3, 0.9), scale=k.pick(0.5, 1))
    if pc:
        d = clipped(k.carrier('bands', n, 'y', 0.3, 20.8, sections=(1,), soft=7, along=0.35), 'x', 6.2, 1)
        bands = ((0.4, 6.4, 'hood', 0.35), (7.2, 9.6, 'plate', 0.0), (10.0, 12.7, 'hood', 0.35), (13.1, 15.4, 'plate', 0.0), (15.8, 18.2, 'hood', 0.35), (18.6, 20.8, 'hood', 0.1))
        for i, (y0, y1, m, up) in enumerate(bands):
            st = [(y0, -1.0), (y0 + 0.35, up), (y1 - 0.35, up), (y1, -1.0)]
            if not i:
                st.insert(2, (3.4, up + 0.3))
            k.hull(f'band{i}', n, m, d, st, 18, ends=OPEN, crease=24)
        k.plate('cap', n, 'hood', c, 'wrap', [(140, 1.4), (220, 1.4), (228, 5.4), (180, 6.2), (132, 5.4)], 14, high=1.1, bevel=0.45, bulge=0.3, rows=1, soft=0.8, mid=(180, 3.6))
        for i, (y0, y1) in enumerate(((8.6, 11.4), (12.0, 14.6), (15.2, 17.6))):      # the grey shield under the fin: chevrons
            rows = []
            for y, d in ((y0, -0.5), (y0 + 0.35, 0.0), (y1 - 0.35, 0.0), (y1, -0.5)):
                w, keel, side, m = np.interp(y, [7, 21], [7.8, 2.0]) + d, np.interp(y, [7, 21], [16.6, 9.4]) + d, np.interp(y, [7, 21], [7.0, 6.0]), np.interp(y, [7, 21], [0.8, 0.0])
                u = np.array([-1, -0.5, 0, 0.5, 1])
                q = np.stack([keel + (side - keel) * abs(u) ** 1.15, y - 1.7 * (1 - abs(u)), m + w * u], 1)
                rows.append(np.concatenate([q, [[side - 2.2, y, m + w * 0.8], [side - 2.2, y, m - w * 0.8]]]))
            loft(k, f'wedge{i}', n, 'plate', rows, crease=26)
        k.lathe('elbow', n, 'dark', (-1.4, 0.2, -4.0), (0, 0, 1), [(0, 1.8), (0.3, 2.7), (7.7, 2.7), (8.0, 1.8)], 12, ends=OPEN)
        for z, w in ((-4.0, -1), (4.0, 1)):
            k.lathe('elbowpin', n, 'chrome', (-1.4, 0.2, z), (0, 0, w), [(-0.1, 1.9), (0.6, 1.8), (1.0, 1.0)], 10, ends=(False, True), crease=35)
        k.lathe('cuff', n, 'dark', k.pivot(H.LHAND, n) + [0, -2.8, 0], (0, 1, 0), [(0, 3.2), (0.4, 3.9), (1.6, 3.9), (2.0, 3.3), (2.0, 2.0)], 14, ends=OPEN, crease=35)
    fin = []
    for y, z0, z1, x0, x1 in k.pick([(7.2, -6.2, 7.8, 6.6, 15.4), (5.6, -5.6, 7.0, 6.0, 15.8), (0.6, -3.8, 4.8, 5.6, 15.9), (-4.4, -1.9, 2.4, 10.6, 16.0), (-8.7, -0.08, 0.08, 15.85, 16.0)],
                                    [(7.0, -6.6, 8.2, 6.4, 15.8), (0.6, -3.8, 4.8, 5.6, 15.9), (-8.8, -0.1, 0.1, 15.7, 16.0)], [(7.0, -6.6, 8.2, 6.4, 15.8), (-8.8, -0.1, 0.1, 15.7, 16.0)]):
        m = (z0 + z1) / 2
        q = [(x1, m), (x0 + (x1 - x0) * 0.42, z1 * 0.72 + m * 0.28), (x0 + 0.5, z1), (x0, z1 - 0.9), (x0, z0 + 0.9), (x0 + 0.5, z0), (x0 + (x1 - x0) * 0.42, z0 * 0.72 + m * 0.28)] if pc else [(x1, m), (x0, z1), (x0, z0)]
        fin.append([(x, y, z) for x, z in q])
    loft(k, 'fin', n, 'chrome', fin, crease=k.pick(26, 60))
    if pc:
        k.lathe('finbolt', n, 'dark', (9.4, 3.6, 5.2), (0.45, -0.1, 0.9), [(-1.0, 1.5), (0.4, 1.5), (0.7, 1.1)], 10, ends=(False, True), crease=35)
        k.lathe('finbolt', n, 'dark', (9.4, 3.6, -4.0), (0.45, -0.1, -0.9), [(-1.0, 1.5), (0.4, 1.5), (0.7, 1.1)], 10, ends=(False, True), crease=35)
    hand(k, H.LHAND)


def walker_leg(k):
    pc, close = k.level == 0, k.level <= 1
    # the thigh: one fat ram, two thin ones beside it
    n = H.LUPLEG
    knee = k.pivot(H.LLOWLEG, n)
    a = np.array((3.6, 0.4, -0.4))
    d = knee + (0.8, 0.2, 0.4) - a
    long = np.linalg.norm(d)
    if pc:
        k.ball('hipball', n, 'chrome', (3.0, 0.4, -0.2), 4.7, 12, 7)
        k.lathe('ram', n, 'chrome', a, d, [(2.4, 3.4), (3.2, 4.8), (6.1, 4.8), (6.65, 4.0), (7.2, 4.8), (21.7, 4.1), (22.35, 3.3), (23.0, 4.0), (28.6, 3.7), (29.4, 2.7)], 14, ends=OPEN, crease=30)
        k.lathe('ramshaft', n, 'chrome', a, d, [(28.0, 2.35), (long - 1.0, 2.35)], 12, ends=OPEN)
        for y, r in ((6.65, 4.65), (22.35, 3.85)):
            k.lathe(f'seal{int(y)}', n, 'rubber', a, d, [(y - 0.4, r - 0.5), (y - 0.3, r), (y + 0.3, r), (y + 0.4, r - 0.5)], 14, ends=OPEN, crease=40)
        for s in BOTH:
            o = np.array((0.4, 0, 4.1 * s))
            k.lathe('sideram', n, 'steel', a + o, d, [(5.0, 0.9), (5.4, 1.15), (18.0, 1.1), (18.4, 0.8)], 8, ends=(True, False), crease=40)
            k.lathe('sideshaft', n, 'chrome', a + o * 0.96, d - o * 0.35, [(17.0, 0.6), (long - 2.6, 0.6)], 7, ends=OPEN)
        for i, y in enumerate((9.4, 26.0)):
            q = (5.6, 4.7)[i]
            k.lathe('clamp', n, 'dark', a + d / long * y, d, [(-1.1, q - 1.2), (-1.0, q - 0.3), (-0.6, q), (0.6, q), (1.0, q - 0.3), (1.1, q - 1.2)], 16, ends=OPEN, crease=35)
        k.block('kneefork', n, 'steel', knee + (0.6, -2.4, 0.4), (6.4, 4.6, 6.4), 0.8, y=d)
    else:
        k.lathe('thigh', n, 'chrome', a, d, [(-3.4, 2.6), (3.0, 4.7), (long, 3.6)] if close else [(-2.0, 4.6), (long, 3.8)], k.pick(0, 7, 5), ends=OPEN, crease=100)

    # the greave: an orange shell with raised panels behind, a chrome knee blade before, louvres under it
    n = H.LLOWLEG
    c = clipped(k.carrier('greave', n, 'y', -0.8, 29.6, sections=(1,), soft=6, along=0.5), 'z', -3.0)
    st = [(-0.9, -0.9), (-0.4, 0.45), (2.0, 0.6), (2.7, 0.0), (3.4, 0.6), (5.5, 0.5), (6.1, -0.35), (12.0, -0.35), (26.4, -0.35), (26.9, 0.35), (29.4, 0.2)]
    k.hull('greave', n, 'hood', c, st if pc else k.pick([], [-0.8, 5.0, 11.0, 29.6], [-0.8, 11.0, 29.6]), k.pick(18, 8, 6), out=k.pick(0, 0.4, 1.1), crease=k.pick(28, 34))
    if pc:
        for v, x in (('+x', 1), ('-x', -1)):
            k.plate('sidepanel', n, 'hood', c, v, [(0.0, 8.2), (7.4, 8.2), (9.0, 11.0), (8.2, 19.0), (6.0, 24.2), (1.0, 24.2), (-0.8, 19.0), (-1.2, 11.0)], 14, high=0.75, bevel=0.5, bulge=0.5, rows=2, soft=1.4, mid=(3.8, 15.0))
            p, nn = c.view(v, [(3.6, 2.8)])
            k.lathe('kneeboss', n, 'plate', p[0] - nn[0] * 0.2, nn[0], [(0, 2.7), (0.9, 2.7), (1.3, 2.2), (0.9, 1.4)], 12, ends=(False, True), crease=35)
        k.plate('calf', n, 'hood', c, '+z', [(-5.0, 7.0), (1.2, 10.4), (7.4, 7.0), (9.4, 12.0), (6.4, 21.0), (3.6, 25.0), (-1.2, 25.0), (-4.0, 21.0), (-7.0, 12.0)], 14, high=0.75, bevel=0.45, bulge=0.5, rows=2, soft=1.0, mid=(1.2, 16.4))
        k.lathe('knee', n, 'dark', (-3.6, 0.2, 1.0), (1, 0, 0), [(0, 2.4), (0.3, 3.3), (9.0, 3.3), (9.3, 2.4)], 14, ends=OPEN)
        k.cable('legpipe', (H.LUPLEG, (2.4, 28.0, 4.4)), (n, (1.2, 2.0, 9.0)), 'rubber', 0.9, 10, 7, sag=(0, 0, 1.6), lead=0.18, crease=70)
    # the blade: (y, half width, z of its keel, z where it meets the shell, x of its middle)
    blade = []
    for y, w, z0, z1, x in k.pick([(-7.7, 0.15, -14.7, -14.4, 1.0), (-4.2, 3.0, -14.5, -9.6, 1.0), (0.0, 5.7, -14.0, -4.0, 1.1), (5.4, 8.0, -13.6, -3.2, 1.3), (10.4, 10.1, -13.0, -2.6, 1.5), (11.2, 10.1, -12.6, -2.4, 1.5)],
                                  [(-7.8, 0.12, -14.8, -14.5, 1.0), (0.0, 5.8, -14.2, -3.6, 1.1), (11.2, 10.3, -13.2, -2.4, 1.5)], [(-7.8, 0.12, -14.8, -14.5, 1.0), (11.2, 10.3, -13.2, -2.4, 1.5)]):
        m = z0 * 0.45 + z1 * 0.55
        q = [(0.0, z0), (w * 0.62, m - 0.4), (w, z1 - 0.7), (w * 0.94, z1), (-w * 0.94, z1), (-w, z1 - 0.7), (-w * 0.62, m - 0.4)] if pc else [(0, z0), (w, z1), (-w, z1)]
        blade.append([(x + u, y, z) for u, z in q])
    loft(k, 'blade', n, 'chrome', blade, crease=k.pick(26, 60))
    if pc:
        for i in range(4):                                                    # the louvres: each a wedge, the keel leaning back
            y = 13.1 + 3.7 * i
            f = i / 3.0
            w, z0, z1 = 9.3 - 6.6 * f, -12.0 + 6.8 * f, -2.8 + 0.4 * f
            rows = []
            for dy, g in ((-1.5, 0.93), (-1.1, 1.0), (1.1, 0.88), (1.5, 0.8)):
                rows.append([(1.4 + u * g, y + dy, z1 + (z - z1) * g) for u, z in ((0, z0), (w * 0.62, z0 * 0.45 + z1 * 0.55 - 0.3), (w, z1 - 0.5), (w, z1 + 1.4), (-w, z1 + 1.4), (-w, z1 - 0.5), (-w * 0.62, z0 * 0.45 + z1 * 0.55 - 0.3))])
            loft(k, f'louver{i}', n, 'plate', rows, crease=26)
        core = [[(1.4 + u, y, z) for u, z in ((0, z0), (w, -2.6), (w, 0), (-w, 0), (-w, -2.6))] for y, w, z0 in ((11.0, 8.0, -10.4), (26.0, 2.0, -4.0), (28.4, 1.2, -3.0))]
        loft(k, 'louverbed', n, 'dark', core, crease=30)
    else:
        loft(k, 'louvers', n, 'plate', [[(1.4, y, z0), (1.4 + w, y, -2.6), (1.4 - w, y, -2.6)] for y, w, z0 in ((11.0, 9.4, -12.2), (28.0, 1.0, -3.4))], ends=(False, True), crease=60)

    # the boot: polished lames over a dark sole
    f = H.LFOOT
    c = k.carrier('boot', f, 'z', -12.9, 4.6, soft=8, along=0.4)
    if pc:
        k.cable('ankle', (n, (0.6, 26.0, 6.2)), (f, (0.9, -1.4, -1.6)), 'rubber', 3.8, 8, 12, rings=0.11, lead=0.2, crease=60, scale=0.4)
        k.hull('boot', f, 'chrome', c, [(4.4, -0.8), (3.4, 0.0), (0.2, 0.35), (-0.2, -0.1), (-3.8, 0.5), (-4.2, -0.1), (-7.8, 0.5), (-8.2, -0.1), (-10.4, 0.3)], 18, crease=30, ends=(True, False))
        k.hull('sole', f, 'dark', c, [(-10.2, -0.5), (-10.4, 0.5), (-12.4, 0.6), (-12.9, 0.1)], 18, crease=30, ends=(False, True), scale=0.5)
        k.plate('toecap', f, 'steel', c, '-y', [(-3.6, -11.6), (5.6, -11.6), (5.4, -9.0), (3.8, -7.8), (-1.8, -7.8), (-3.4, -9.0)], 12, high=0.6, bevel=0.35, rows=1, soft=0.6)
        for v in ('+x', '-x'):
            p, nn = c.view(v, [(-1.4, -3.0)])
            k.lathe('anklebolt', f, 'dark', p[0] - nn[0] * 0.3, nn[0], [(0, 2.0), (1.0, 2.0), (1.4, 1.6), (0.9, 0.9)], 10, ends=(False, True), crease=35)
    else:
        k.hull('boot', f, 'chrome', c, k.pick([], [4.4, -2.0, -7.6, -12.9], [4.4, -7.0, -12.9]), k.pick(0, 7, 5), out=k.pick(0, 0.5, 1.2), crease=60)


class Walker(Robot):
    """Models 18 to 20. The head is part of the trunk; the light in the slit is painted, so one picture does for all of him."""
    painted, groups, metal, seam = ('body',), 2, 1, True
    mirrors = {'chrome': (1, 735)}
    lamp, near = (255, 16, 8), 60
    spots = dict(Robot.spots, head=H.TORSO)                                  # he has no other
    PALETTE = {'hood': ((1001, 1002, 1003, 1004, 1005, 1006), True), 'metal': ((1002, 1003, 1004, 1007), False)}

    def __init__(self, model, weapon=False):
        super().__init__('walker', model, 2, weapon=weapon, paints=2, lights=None)

    def frames(self, texset):
        return range(2 if 1001 <= texset <= 1007 else 1)

    def group(self, node):
        return 0

    def representatives(self, group):
        return ((H.TORSO,), (H.LUPLEG,))[group]


robots.RECIPES['demon'] = demon
robots.LOOKS['robot_demon'] = Demon()
robots.RECIPES['walker'] = walker
# the weapons that are in the hand's own section first, as in robots.LOOKS; the third serves the gun
robots.LOOKS.update({'robot_walker_blade': Walker(19, weapon=True), 'robot_walker_mace': Walker(20, weapon=True), 'robot_walker': Walker(18)})
