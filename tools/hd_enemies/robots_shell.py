"""Three more robots of the German version: the teal one (models 9-13 and 25), the black knight (14-16) and the disc head (21-23).
They share feet, forearms and the build of hips and waist with each other; see robots.py for how a recipe reads."""
import numpy as np
import human as H
from robot_mesh import Carrier
from robots import BOTH, OPEN, band, direction, hand, hoop, on, pipe, rib, ridge, slat


# ---- parts more than one of them has ----

def loft(k, name, node, material, rows, bevel=0.22, **kw):
    """A shell over rectangles (height, x0, x1, z0, z1) with cut corners; `bevel`: how much of a side the cut takes."""
    rings = []
    for y, x0, x1, z0, z1 in rows:
        a, b = bevel * (x1 - x0), bevel * (z1 - z0)
        if k.level == 0:                                                     # a corner of two cuts
            c = [(x0 + a, z0), (x1 - a, z0), (x1 - 0.3 * a, z0 + 0.3 * b), (x1, z0 + b), (x1, z1 - b), (x1 - 0.3 * a, z1 - 0.3 * b),
                 (x1 - a, z1), (x0 + a, z1), (x0 + 0.3 * a, z1 - 0.3 * b), (x0, z1 - b), (x0, z0 + b), (x0 + 0.3 * a, z0 + 0.3 * b)]
        elif k.level == 1 and kw.get('cut', True) and bevel > 0.3:
            c = [((x0 + x1) / 2, z0), (x1, (z0 + z1) / 2), ((x0 + x1) / 2, z1), (x0, (z0 + z1) / 2)]
        else:
            c = [(x0 + a / 2, z0), (x1 - a / 2, z0), (x1, z1), (x0, z1)]
        rings.append([(x, y, z) for x, z in c])
    kw.pop('cut', None)
    return k.rings(name, node, material, np.array(rings, float), **{'crease': k.pick(38, 80), **kw})


def bowed(k, name, node, material, points, r, other=None, turn=(0, 1), n=None, **kw):
    """A bent rod through points of a node; with another node it follows that one from height turn[0] on, wholly from turn[1]."""
    p = np.asarray(points, float)
    if k.level == 0:                                                         # its bends rounded
        p = np.concatenate([p[:1]] + [[0.75 * a + 0.25 * b, 0.25 * a + 0.75 * b] for a, b in zip(p[:-1], p[1:])] + [p[-1:]])
    seg = k.pick(9, 4, 3)
    a = np.arange(seg) * 2 * np.pi / seg
    share = None
    if other is not None:
        w = np.clip((p[:, 1] - turn[0]) / (turn[1] - turn[0]), 0, 1)
        share = (other, w)
    return k.sweep(name, node, material, k.world(node, p), np.stack([np.cos(a), np.sin(a)], 1) * r * k.pick(1, 1.15, 1.3), share=share, bind=True,
                   ends=OPEN, crease=k.pick(70, 120), **kw)


def chrome_foot(k):
    """The bright boot the other robots stand in: plates round the instep, a heel, a dark sole."""
    f = H.LFOOT
    c = k.carrier('foot', f, 'z', -12.9, 5.4, soft=9, along=0.4)
    if k.level:
        k.hull('foot', f, 'steel', c, k.pick([], [4.0, -2.0, -8.4, -12.8], [4.0, -8.0, -12.8]), k.pick(0, 8, 6), out=k.pick(0, 0.35, 0.8), crease=70)
        return
    k.hull('foot', f, 'chrome', c, [(4.4, -0.5), (3.2, 0.1), -1, -5, -8, (-11.0, 0.1)], 16, ends=(True, False), crease=60)
    k.hull('sole', f, 'dark', c, [(-10.9, -0.3), (-11.1, 0.5), (-12.6, 0.5), (-12.9, 0.1)], 18, crease=30, ends=(False, True), scale=0.6)
    for i, z in enumerate((-1.2, -3.8, -6.4)):                               # the instep's joints
        a = 62 - 6 * i
        rib(k, f'instepgap{i}', f, 'dark', c, 'wrap', [(-90 - a, z - 0.9), (-90, z), (-90 + a, z - 0.9)], 9, w=1.5, h=0.45 + 0.15 * i, section=band)
    hoop(k, 'footcollar', f, 'dark', c, 1.6, 16, w=1.6, h=0.5, section=band)
    rib(k, 'heelstrap', f, 'steel', c, 'wrap', [(28, -5.0), (90, -5.6), (152, -5.0)], 9, w=1.8, h=0.5, section=band)
    for s in BOTH:
        p, nn = c.view('+x' if s > 0 else '-x', [(0.4, -4.4)])
        k.lathe(f'ankle{s}', f, 'dark', p[0], nn[0], [(-0.6, 2.4), (0.75, 2.4), (1.0, 2.1), (1.0, 1.4), (0.6, 1.2)], 10, ends=OPEN)
        k.lathe(f'anklepin{s}', f, 'chrome', p[0], nn[0], [(0.4, 1.4), (0.9, 1.3), (1.2, 0.7)], 9, ends=(False, True), crease=60)
    k.cable('ankleboot', (H.LLOWLEG, (0.6, 27.0, 5.6)), (f, (0.6, -1.2, 0.4)), 'rubber', 3.0, 7, 9, rings=0.12, lead=0.2, crease=60, scale=0.5)


def rod_forearm(k, elbow):
    """Two chrome rods from a faceted elbow to the wrist, the front one bent outward."""
    n = H.LLOWARM
    wrist = k.pivot(H.LHAND, n)
    if k.level:
        k.lathe('elbow', n, 'steel', (0, -2.9, 0.2), (0, 1, 0), [(0, 1.0), (2.6, 5.0), (6.6, 1.8)], k.pick(0, 5, 4), squash=(1.0, 0.95), turn=k.pick(0, 0, 45), ends=(True, False), crease=60)
        bowed(k, 'frontrod', n, 'steel', [(0, 2.0, -2.4), (0, 11.6, -5.6), tuple(wrist + (0, 0.6, -0.4))], 1.25)
        bowed(k, 'backrod', n, 'steel', [(0.3, 1.0, 2.8), tuple(wrist + (0, 0.6, 0.8))], 1.15)
        return
    k.ball('elbowball', n, 'dark', (0, 0.4, 0), 3.0, 10, 6)
    for x, w in ((-2.2, -1), (2.2, 1)):                                      # its two cheeks and the pin through them
        k.lathe(f'cheek{w}', n, elbow, (x, 0.4, 0.2), (w, 0, 0), [(-0.8, 4.0), (0.5, 4.2), (1.3, 3.5), (1.9, 2.2)], 7, ends=(True, True), crease=30, turn=12)
        k.lathe('elbowpin', n, 'chrome', (x + 1.7 * w, 0.4, 0.2), (w, 0, 0), [(0, 1.5), (0.7, 1.4), (1.0, 0.9)], 10, ends=(False, True), crease=50)
    k.lathe('elbowtop', n, elbow, (0, -2.7, -0.2), (0, 1, 0), [(0, 1.5), (1.6, 3.4), (3.2, 3.6)], 8, squash=(1.0, 1.0), ends=(True, False), crease=30)
    bend = np.array((0, 11.6, -5.8))
    bowed(k, 'frontrod', n, 'chrome', [(0, 2.0, -2.4), tuple(bend), tuple(wrist + (0, 0, -0.5))], 1.05)
    d = direction((0, 2.0, -2.4), bend)
    k.lathe('frontsleeve', n, 'steel', (0, 2.0, -2.4), d, [(1.0, 1.0), (1.2, 1.6), (4.6, 1.6), (4.9, 1.2)], 10, ends=OPEN)
    k.lathe('frontjoint', n, 'dark', bend - (1.6, 0, -0.25), (1, 0, 0), [(0, 1.3), (0.2, 1.75), (3.0, 1.75), (3.2, 1.3)], 10)
    a, b = np.array((0.3, 1.0, 2.8)), wrist + (0, 0, 0.8)
    d, long = direction(a, b), np.linalg.norm(b - a)
    k.lathe('backram', n, elbow, a, d, [(0.6, 1.1), (0.9, 1.55), (10.0, 1.55), (10.4, 1.0)], 10, ends=OPEN)
    k.lathe('backshaft', n, 'chrome', a, d, [(10, 0.95), (long, 0.95)], 9, ends=OPEN)
    k.lathe('backring', n, 'dark', a, d, [(8.4, 1.5), (8.6, 1.95), (9.8, 1.95), (10.0, 1.5)], 10, ends=OPEN)
    k.cable('armhose', (H.LUPARM, (0.6, 13.0, -0.4)), (n, (0.8, 8.4, 2.0)), 'rubber', 0.5, 9, 6, sag=(1.4, 0, 1.6), lead=0.15, crease=70)
    k.lathe('cuff', n, 'steel', wrist + (0, -1.8, 0), (0, 1, 0), [(0, 1.9), (0.3, 2.7), (1.6, 2.7), (1.9, 2.2)], 12, ends=OPEN)


def gun_arm(k, shell):
    """The right forearm that is a gun: a long pod of plates with a barrel in it. In the right node's own coordinates."""
    n = H.RLOWARM
    c = k.carrier('gun', n, 'y', -2.6, 36.9, soft=9, along=0.7)
    if k.level:
        k.hull('gun', n, 'black' if shell == 'black' else 'steel', c, k.pick([], [-2.4, 1.2, 19.5, 36.8], [-2.4, 2.0, 19.5, 36.8]), k.pick(0, 8, 6), out=k.pick(0, 0.4, 0.7), crease=60)
        return
    k.hull('gun', n, 'dark', c, [(-2.4, -0.4), (0, -0.5), (8, -0.6), (19.5, -0.6), (30, -0.6), (35.4, -0.6), (35.4, -1.6), (32.4, -1.9)], 16, ends=(True, False))
    for i in range(4):                                                       # four shells round it, with the works showing between them
        a = 45 + 90 * i
        k.plate(f'pod{i % 2}', n, shell, c, 'wrap', [(a - 36, 1.6), (a + 36, 1.6), (a + 38, 19.0), (a + 36, 34.6), (a - 36, 34.6), (a - 38, 19.0)], 12, high=0.55, bevel=0.35,
                bulge=0.2, soft=1.0, rows=2, crease=50)
    for i in range(4):
        pipe(k, f'podpipe{i % 2}', n, 'chrome', c, 'wrap', [(90 * i, 3.0), (90 * i, 33.0)], 6, r=0.55, lift=0.0)
    for i, (y, w) in enumerate(((0.6, 1.6), (17.4, 1.8), (34.9, 1.7))):
        hoop(k, f'podring{i}', n, 'steel' if i != 1 else 'dark', c, y, 16, w=w, h=0.95, section=band)
    k.lathe('barrel', n, 'chrome', (0.3, 30.0, 0.4), (0, 1, 0), [(0, 2.9), (6.4, 2.9), (6.8, 2.5), (6.8, 1.9), (3.0, 1.7)], 12, ends=OPEN, crease=40)
    k.lathe('bore', n, 'dark', (0.3, 32.6, 0.4), (0, 1, 0), [(0, 2.2), (0.4, 2.2)], 10, ends=(False, True))
    for i in range(4):
        a = np.radians(90 * i + 45)
        k.lathe('muzzle', n, 'steel', (0.3 + 3.9 * np.cos(a), 33.0, 0.4 + 3.9 * np.sin(a)), (0, 1, 0), [(0, 0.55), (3.4, 0.55)], 6, ends=(False, True))
    k.ball('gunball', n, 'dark', (0, 0.2, 0.2), 3.6, 10, 5)
    k.cable('gunhose', (H.RUPARM, (-0.6, 12.0, -0.4)), (n, (-3.6, 8.0, 3.4)), 'rubber', 0.6, 9, 6, sag=(-1.6, 0, 2.2), lead=0.15, crease=70)


def hub(k, name, node, at, side, r, material='steel', high=1.5, pads=8):
    """A round joint cover: rim, a ring of pads, a dome. side: which way along x it looks."""
    at = np.asarray(at, float)
    if k.level:
        k.lathe(name, node, material, at, (side, 0, 0), [(-high, r), (high * 0.8, r * 0.92)], k.pick(0, 7, 5), ends=(False, True), crease=40, turn=10)
        return
    k.lathe(name, node, material, at, (side, 0, 0), [(-high, r * 0.98), (high * 0.5, r), (high, r * 0.92), (high, r * 0.72), (high * 0.55, r * 0.68)], 16, ends=OPEN, crease=30)
    k.lathe(name + 'floor', node, 'dark', at, (side, 0, 0), [(high * 0.5, r * 0.75), (high * 0.56, r * 0.74)], 16, ends=(False, True))
    for i in range(pads):
        a = 2 * np.pi * (i + 0.5) / pads
        d = np.array((0, np.cos(a), np.sin(a)))
        k.block(name + 'pad', node, 'silver', at + d * r * 0.56 + (side * high * 0.75, 0, 0), (0.9, r * 0.2, r * 1.9 / pads), 0.25, y=d, edges='long')
    k.lathe(name + 'dome', node, 'chrome', at, (side, 0, 0), [(high * 0.4, r * 0.42), (high * 1.0, r * 0.38), (high * 1.4, r * 0.24), (high * 1.55, r * 0.08)], 12, ends=(False, True), crease=80)


def wedge(k, name, node, material, rows, tip, **kw):
    """A shell with a keel: rows (height, x0, x1, z of the keel, z of its open side). tip: how broad the keel is, of the width."""
    rings = []
    for y, x0, x1, z0, z1 in rows:
        m, w = (x0 + x1) / 2, (x1 - x0) / 2
        q = [(m - tip * w, z0), (m + tip * w, z0), (x1, z1), (x0, z1)]
        if k.level == 0:                                                     # the flanks belly out a little
            q = [(m - tip * w, z0), (m + tip * w, z0), (m + 0.62 * w, z0 + 0.42 * (z1 - z0)), (m + 0.93 * w, z0 + 0.78 * (z1 - z0)), (x1, z1), (x0, z1),
                 (m - 0.93 * w, z0 + 0.78 * (z1 - z0)), (m - 0.62 * w, z0 + 0.42 * (z1 - z0))]
        rings.append([(x, y, z) for x, z in q])
    return k.rings(name, node, material, np.array(rings, float), **{'crease': k.pick(48, 100), **kw})


# ---- the teal robot ----

def teal(k, gun=False):
    """A walking tank: a hood of teal shells over a frame of bright rods, wide shins, a flat head with one light in front."""
    pc = k.level == 0

    # ---- the body: a hood, open below in front, with two spurs behind
    t = H.TORSO
    c = k.carrier('torso', t, 'y', -24.8, -3.2, sections=(1,), soft=9, along=0.7, axis_at=[(-25, 0, 6.5), (-19, 0, 3.5), (-12, 0, 2.0), (-6, 0, 4.2), (-3, 0, 4.6)])
    k.hull('body', t, k.pick('dark', 'cyan'), c, k.pick([-24.4, -22, -18, -13, -9, -6, -3.6], [-24.8, -19.0, -11.8, -3.6], [-24.8, -17, -10.5, -3.6]), k.pick(18, 10, 7), out=k.pick(-0.9, 0.4, 1.3), crease=k.pick(34, 100))
    for s in BOTH:
        with k.side(s):
            if pc:
                k.plate('hood', t, 'cyan', c, '-z', [(0.1, -24.2), (6.0, -23.2), (14.6, -20.0), (15.9, -13.0), (15.9, -5.6), (12.8, -7.0), (7.2, -10.4), (0.1, -10.6), (0.05, -17.0)], 20, high=0.7,
                        bevel=0.4, bulge=0.7, rows=2, soft=0.5, mid=(8.0, -16.0), crease=60, deep=1.2)
                k.plate('backplate', t, 'cyan', c, '+z', [(0.1, -24.2), (6.0, -23.2), (14.6, -20.0), (15.9, -13.0), (15.6, -5.0), (10.0, -3.6), (5.0, -4.6), (0.1, -5.0), (0.05, -14.0)], 18, high=0.7,
                        bevel=0.4, bulge=0.7, rows=2, soft=0.5, mid=(8.0, -13.5), crease=60, deep=1.2)
            loft(k, 'spur', t, 'cyan', k.pick([(-6.4, 5.4, 14.6, -3.4, 13.2), (-4.4, 5.6, 14.2, -2.6, 13.6), (-1.4, 7.0, 12.2, 4.4, 13.0), (0.4, 8.2, 10.4, 9.4, 12.0), (1.0, 8.8, 9.8, 10.2, 11.6)],
                                              [(-4.6, 5.6, 14.0, -2.4, 12.8), (1.0, 8.2, 10.4, 9.6, 12.0)], [(-4.6, 5.6, 14.0, -2.4, 12.8), (1.0, 8.2, 10.4, 9.6, 12.0)]))
            if pc:
                k.plate('flank', t, 'cyan', c, '+x', [(-3.2, -18.6), (3.0, -20.4), (9.4, -20.0), (12.4, -10.0), (10.4, -5.4), (1.0, -5.4), (-5.6, -6.6), (-6.4, -12.6)], 14, high=0.45, bevel=0.35, bulge=0.3, soft=0.9, rows=2, crease=44)
                k.lathe('armport', t, 'dark', (12.6, -16.9, 6.7), (1, 0, 0), [(0, 5.2), (3.4, 5.2), (3.9, 4.6)], 14, ends=(False, True))
                pipe(k, 'lip', t, 'steel', c, '-z', [(0.0, -10.0), (7.0, -9.7), (12.6, -6.4), (15.6, -4.9)], 8, r=0.6, lift=0.5)
                for i in range(3):
                    rib(k, f'vent{i}', t, 'dark', c, '+z', [(5.4, -10.6 + 1.7 * i), (12.2, -10.9 + 1.7 * i)], 4, w=0.8, h=1.9)
                    rib(k, f'gill{i}', t, 'dark', c, '-z', [(9.0, -20.2 + 1.5 * i), (13.6, -18.9 + 1.5 * i)], 4, w=0.7, h=1.45)
    if pc:
        for i in range(4):                                                   # the frame, seen from below and in front
            y = -9.2 + 1.7 * i
            path, nn = on(c, '-z', [(-9.5 + i * 0.6, y + 1.0), (-5, y + 0.1), (0, y), (5, y + 0.1), (9.5 - i * 0.6, y + 1.0)], 9, -0.55)
            k.sweep(f'cage{i}', t, 'chrome', path, slat(1.0, 0.55), normals=nn, sheet=True, crease=44)
        path, nn = on(c, '-z', [(0, -24.2), (0, -11)], 8, 0.35)
        k.sweep('keel', t, 'steel', path, slat(1.9, 0.7), normals=nn, sheet=True, crease=44)
        for i in range(8):
            p, nn = c.view('+z', [(0, -22.6 + 2.4 * i)])
            down = np.cross((1, 0, 0), nn[0])
            k.block('vertebra', t, 'steel', p[0] + nn[0] * 0.5, (2.4, 2.0, 1.6), 0.5, y=down if down[1] > 0 else -down, taper=(0.8, 0.7), edges='long')
        k.lathe('necksocket', t, 'dark', (-0.1, -23.4, 6.3), (0, -1, 0), [(0, 5.4), (1.4, 5.2), (1.9, 4.6), (1.9, 3.6), (0.6, 3.2)], 16, ends=OPEN)

    # ---- the waist: three bent rods round a hose
    r = H.ROOT
    bow = [(0, -8.6, -0.6), (0, -14.6, -5.8), (0, -20.8, -6.6), (0, -26.4, 0.4)]
    bowed(k, 'rodfront', r, 'chrome', bow if pc else [bow[0], bow[2], bow[3]], 1.45, t, (-11, -21))
    for s in BOTH:
        with k.side(s):
            bowed(k, 'rodback', r, 'chrome', [(2.6, -8.6, 3.0), (4.4, -13.0, 5.8), (4.9, -25.6, 6.2)][k.pick(0, 0, 1):], 1.25, t, (-11, -21))
    if pc:
        k.cable('trunk', (r, (0, -8.8, 1.6)), (t, (0, -3.8, 3.2)), 'rubber', 2.1, 15, 11, rings=0.16, lead=0.1, crease=42)
        k.lathe('rodjoint', r, 'dark', (-1.9, -14.6, -5.5), (1, 0, 0), [(0, 1.5), (0.3, 2.0), (3.5, 2.0), (3.8, 1.5)], 11)

    # ---- the hips
    c = k.carrier('hips', r, 'y', -9.8, 6.8, sections=(1,), soft=8, along=0.35)
    k.hull('hips', r, k.pick('dark', 'cyan'), c, k.pick([(-9.0, -3.0), (-9.1, -1.4), (-9.8, -1.0), (-9.8, -0.4), -7, -2, 1, 4, 6.7], [-9.8, -0.4, 6.7], [-9.8, -0.4, 6.7]), k.pick(16, 9, 6), out=k.pick(-0.45, 0.35, 1.2), crease=k.pick(34, 100))
    if pc:
        for s in BOTH:
            with k.side(s):
                k.plate('groin', r, 'cyan', c, '-z', [(0.35, -9.2), (6.2, -9.2), (6.8, -2.0), (5.6, 1.6), (2.0, 6.0), (0.35, 6.2)], 14, high=0.6, bevel=0.35, bulge=0.4, soft=0.8, rows=2, crease=44, mid=(3.0, -3.2))
                k.plate('rump', r, 'cyan', c, '+z', [(0.35, -9.2), (6.2, -9.2), (6.8, -2.0), (5.6, 1.4), (2.2, 5.6), (0.35, 6.0)], 14, high=0.6, bevel=0.35, bulge=0.4, soft=0.8, rows=2, crease=44, mid=(3.0, -3.2))
                k.plate('hipside', r, 'cyan', c, '+x', [(-6.0, -9.2), (6.0, -9.2), (8.2, -4.0), (7.8, -0.6), (-5.4, -0.6), (-6.4, -4.0)], 12, high=0.5, bevel=0.35, bulge=0.3, soft=0.8, rows=1, crease=44)
                for i in range(3):
                    rib(k, f'hipslat{i}', r, 'steel', c, '+x', [(-3.6 + 0.5 * i, 1.0 + 1.6 * i), (6.8 - 0.4 * i, 1.0 + 1.6 * i)], 4, w=1.0, h=0.55)
                k.lathe('hipport', r, 'dark', k.pivot(H.LUPLEG, r) + (-1.4, 0, 0), (1, 0, 0), [(0, 3.8), (2.0, 3.8), (2.4, 3.3)], 14, ends=OPEN)
        hoop(k, 'hiprim', r, 'steel', c, -9.4, 18, w=1.1, h=0.4)
        k.lathe('waistseat', r, 'chrome', (0, -8.0, 1.2), (0, -1, 0), [(0, 4.4), (1.4, 4.0), (2.0, 3.2), (2.0, 2.4)], 14, ends=OPEN, crease=50)

    # ---- the neck: two bent rods and the lines between them
    n = H.NECK
    for s in BOTH:
        with k.side(s):
            bowed(k, 'neckrod', n, 'chrome', [(1.6, -3.4, 0.2), (3.8, 2.0, 4.3), (2.9, 8.6, 0.8)], 1.0, t, (3.0, 8.0))
            if pc:
                k.ball('neckjoint', n, 'dark', (3.8, 2.0, 4.1), 1.5, 9, 5)
                k.cable('neckline', (t, (2.2, -23.6, 3.4)), (H.HEAD, (2.0, 4.4, -0.6)), 'rubber', 0.5, 7, 6, sag=(0.8, 0, -0.6), lead=0.05, crease=70)
    if pc:
        k.cable('gullet', (t, (0, -23.0, 6.0)), (H.HEAD, (0, 3.4, 1.0)), 'rubber', 1.5, 13, 9, rings=0.2, lead=0.1, crease=42)
        k.lathe('headseat', H.HEAD, 'dark', (0, 5.8, 1.0), (0, -1, 0), [(0, 2.6), (0.4, 3.3), (2.0, 3.3)], 12, ends=(True, False))

    # ---- the head: a flat bill, its light across the front
    n = H.HEAD
    c = k.carrier('head', n, 'z', -14.8, 7.8, soft=8, along=0.6)
    k.hull('head', n, 'cyan', c, k.pick([-14.6, -12, -8, -3, 2, 5.5, 7.6], [-14.8, -3.0, 7.8], [-14.8, -3.0, 7.8]), k.pick(16, 8, 6), out=k.pick(-0.1, 0.3, 0.4), crease=k.pick(44, 90))
    if pc:
        for s in BOTH:
            with k.side(s):
                k.plate('skull', n, 'cyan', c, '-y', [(0.35, -13.6), (3.6, -13.6), (5.6, -6.0), (6.8, 2.0), (5.8, 6.8), (0.35, 7.2)], 16, high=0.6, bevel=0.35,
                        bulge=0.5, rows=3, soft=0.9, mid=(3.0, -1.0), crease=60)
    k.block('light', n, 'visor', (0, 0.5, -14.7), (k.pick(9.4, 8.6), k.pick(2.1, 2.6), k.pick(2.2, 1.6)), 0.4, edges=k.pick('all', 'none'))
    if pc:
        for y in (-1.3, 2.3):
            k.block('lightlid', n, 'steel', (0, y, -14.0), (10.4, 1.2, 2.8), 0.4)
        for s in BOTH:
            with k.side(s):
                k.block('lightcheek', n, 'steel', (5.0, 0.5, -13.8), (1.2, 4.0, 3.0), 0.4)
                k.plate('jowl', n, 'cyan', c, '+y', [(0.35, -12.4), (4.2, -11.6), (6.4, -3.0), (5.2, 4.8), (0.35, 6.0)], 12, high=0.4, bevel=0.3, soft=0.7, rows=1, crease=44)
                for i in range(4):
                    rib(k, f'headgill{i}', n, 'dark', c, '+x', [(-0.8, -4.4 + 2.3 * i), (3.0, -4.4 + 2.3 * i)], 3, w=0.9, h=0.5)
                k.lathe('exhaust', n, 'dark', (3.6, 0.8, 6.2), (0.1, 0, 1), [(0, 2.0), (2.4, 2.0), (2.8, 1.7), (2.8, 1.2), (1.6, 1.0)], 11, ends=OPEN)
        path, nn = on(c, '-y', [(0, -12.6), (0, 6.4)], 7, 0.25)
        k.sweep('crest', n, 'steel', path, slat(1.3, 0.75), normals=nn, sheet=True, crease=44)

    for s in BOTH:
        with k.side(s):
            k.tag = '' if s > 0 else 'r'                                     # the right hand is bright, the left one teal
            shell_arm(k, 'cyan', gun and s < 0)
            k.tag = ''
            teal_leg(k)
            chrome_foot(k)
    if gun:
        gun_arm(k, 'cyan')


def shell_arm(k, elbow, gun):
    """Shoulder drum, a bright upper arm, and the forearm of rods unless a gun takes its place."""
    n = H.LSHOULDER
    c = k.carrier('shoulder', n, 'x', -5.6, 9.6, sections=(0,), soft=12, along=0.8)
    k.hull('shoulder', n, k.pick('chrome', 'steel'), c, k.pick([(-5.4, -0.6), (-4.9, 0), (-0.6, 0.1), (-0.2, -0.5), (0.3, 0.1), (4.6, 0.1), (5.0, -0.5), (5.5, 0.1), (9.0, 0.2)], [-5.2, 9.4], [-5.2, 9.4]),
           k.pick(14, 7, 5), crease=k.pick(40, 80), out=k.pick(0, 0.3, 1.0))
    hub(k, 'shoulderhub', n, (10.4, 0.8, 0), 1, 7.2, 'steel', 1.6, 7)
    ram_arm(k, elbow)
    if gun:
        return
    rod_forearm(k, elbow)
    hand(k, H.LHAND, 'cyan' if elbow == 'cyan' and k.s > 0 else 'chrome')


def ram_arm(k, clamp):
    """The bright upper arm: a ram with a thin twin, clamped together."""
    u = H.LUPARM
    e = k.pivot(H.LLOWARM, u)
    a, b = np.array((0.0, 0.0, -1.9)), e + (-0.2, -0.6, 0.4)
    d, long = direction(a, b), np.linalg.norm(b - a)
    if k.level:
        k.lathe('upperarm', u, 'steel', a, d, [(-1.0, 2.6), (long, 2.4)], k.pick(0, 5, 4), ends=OPEN, crease=100)
    else:
        k.ball('armball', u, 'dark', (0, 0.4, -1.6), 3.2, 10, 5)
        k.lathe('armram', u, 'chrome', a, d, [(1.6, 2.1), (11.0, 2.1), (11.5, 1.4)], 12, ends=OPEN)
        k.lathe('armshaft', u, 'chrome', a, d, [(11.0, 1.4), (long - 0.8, 1.4)], 10, ends=OPEN)
        for i, (x, w) in enumerate(((2.4, 1.2), (9.8, 1.5))):
            k.lathe(f'armring{i}', u, 'dark', a + d * x, d, [(0, 2.0), (0.15, 2.5), (w - 0.15, 2.5), (w, 2.0)], 12, ends=OPEN)
        k.lathe('armtwin', u, 'steel', a + (0, 0, 2.6), d, [(3.0, 0.5), (3.2, 0.85), (12.0, 0.85), (12.2, 0.4)], 8, ends=OPEN)
        k.lathe('armtwinshaft', u, 'chrome', a + (0, 0, 2.6), d, [(12, 0.45), (long - 1.2, 0.45)], 6, ends=OPEN)
        k.block('armclamp', u, clamp, a + d * 6.4 + (0, 0, 1.0), (4.8, 1.8, 6.0), 0.5, y=d)
        k.block('armfork', u, 'steel', b + (0.1, -1.6, 0.1), (3.6, 2.6, 4.2), 0.5, y=d)


def teal_leg(k):
    pc = k.level == 0
    n = H.LUPLEG
    knee = k.pivot(H.LLOWLEG, n)
    c = k.carrier('thigh', n, 'y', 5.0, 36.0, sections=(0,), soft=9, along=0.7)
    if pc:
        k.lathe('hipdrum', n, 'steel', (-4.4, -1.0, 0), (1, 0, 0), [(0, 4.6), (0.5, 5.4), (8.6, 5.6), (9.0, 5.0)], 14, crease=40)
        k.hull('thigh', n, 'chrome', c, [(3.0, -0.6), (6.5, 0), 12, 18, 24, 30, (35.0, 0)], 14, crease=60, ends=OPEN)
        for s, v in ((1, '+x'), (-1, '-x')):                                 # a slot in each side with a ram in it
            k.plate('slot', n, 'steel', c, v, [(-1.6, 8.6), (2.2, 8.6), (2.6, 19), (1.9, 31.0), (-1.0, 31.0), (-1.9, 19)], 8, high=0.75, bevel=0.3, rows=1, dish=0.9)
            pipe(k, 'slotram', n, 'chrome', c, v, [(0.3, 10.4), (0.3, 29.6)], 6, r=0.75, lift=0.35)
        for i, (y, w) in enumerate(((7.0, 1.8), (32.6, 2.2))):
            hoop(k, f'thighband{i}', n, 'dark', c, y, 14, w=w, h=0.7, section=band)
        k.block('kneefork', n, 'steel', knee + (0.6, -2.0, 0.2), (5.4, 4.4, 6.0), 0.7)
    else:
        k.hull('thigh', n, 'steel', c, k.pick([], [3.0, 18.0, 35.6], [3.0, 18.0, 35.6]), k.pick(0, 6, 4), out=k.pick(0, 0.7, 1.3), crease=100, ends=(True, False))
        k.lathe('hipdrum', n, 'steel', (-4.6, -1.2, 0), (1, 0, 0), [(0, 5.8), (9.4, 6.0)], k.pick(0, 6, 5), crease=50, turn=30, ends=(False, True))
    if pc:
        hub(k, 'hiphub', n, (5.0, -0.2, 0), 1, 5.0, 'steel', 1.4, 6)

    # the shin: one shell below, a fin before and a calf behind above it, the knee's hinge in the notch between them
    n = H.LLOWLEG
    c = k.carrier('shin', n, 'y', -2.0, 29.8, soft=5, along=0.5)
    k.hull('shin', n, 'cyan', c, k.pick([(-0.6, -1.6), (-0.4, -0.5), 0.2, 3, 6, 9, 12, 16, 20, 25, 29.6], [-1.6, 8.8, 18.0, 29.6], [-1.6, 8.8, 29.6]), k.pick(18, 8, 6), out=k.pick(0.2, 0.4, 1.5), crease=k.pick(60, 100), ends=(pc, not pc))
    fin = [(-8.3, -3.2, 5.2, -12.6, -7.6), (-7.8, -4.0, 6.0, -13.1, -7.0), (-3.6, -4.1, 6.1, -13.7, -3.2), (0.0, -4.1, 6.1, -14.0, 0.8), (4.0, -4.2, 6.2, -11.6, 0.6)]
    calf = [(-6.2, -0.6, 2.6, 5.0, 3.0), (-5.6, -1.4, 3.4, 5.6, 2.4), (0.0, -4.0, 6.0, 8.2, 1.0), (4.0, -4.6, 7.0, 8.8, 1.6)]
    wedge(k, 'fin', n, 'cyan', k.pick(fin, [fin[1], fin[3], fin[4]], [fin[1], fin[3]]), 0.22, ends=(True, False))
    wedge(k, 'calf', n, 'cyan', k.pick(calf, [calf[1], calf[2], calf[3]], [calf[1], calf[2]]), 0.35, ends=(True, False))
    if not pc:
        if k.level == 1:
            k.lathe('knee', n, 'steel', (-3.0, 0.4, -0.6), (1, 0, 0), [(0, 3.4), (8.0, 3.4)], 6, crease=60)
        return
    k.lathe('knee', n, 'dark', (-3.8, 0, 0.0), (1, 0, 0), [(0, 2.8), (0.3, 3.5), (2.0, 3.5), (2.3, 3.0), (7.3, 3.0), (7.6, 3.5), (9.3, 3.5), (9.6, 2.8)], 14, ends=OPEN)
    for x, w in ((-3.8, -1), (5.8, 1)):
        k.lathe('kneepin', n, 'chrome', (x, 0, 0.0), (w, 0, 0), [(-0.2, 2.6), (0.5, 2.6), (1.1, 1.3)], 11, ends=(False, True), crease=60)
    for v in ('+x', '-x'):
        rib(k, 'shinseam', n, 'dark', c, v, [(-1.4, 1.0), (0.6, 10.0), (3.0, 27.0)], 7, w=1.0, h=0.35, section=band)      # where fin and calf part
        pipe(k, 'flute0', n, 'cyan', c, v, [(-6.6, 4.0), (0.4, 25.6)], 6, r=0.75, lift=0.1)
        pipe(k, 'flute1', n, 'cyan', c, v, [(-3.9, 4.0), (1.6, 23.6)], 6, r=0.6, lift=0.1)
        k.plate('calfvent', n, 'steel', c, v, [(4.4, 8.6), (8.6, 9.0), (7.4, 18.4), (4.6, 18.0)], 4, high=0.55, bevel=0.3, rows=1, dish=0.4)
        for i in range(4):
            rib(k, f'ventslat{i}', n, 'dark', c, v, [(5.0, 10.4 + 2.0 * i), (7.8 - 0.2 * i, 10.6 + 2.0 * i)], 2, w=0.8, h=0.65)
    path, nn = on(c, '-z', [(1.0, -1.0), (1.0, 27.5)], 7, 0.2)
    k.sweep('shinkeel', n, 'chrome', path, slat(1.5, 0.75), normals=nn, sheet=True, crease=44)
    hoop(k, 'shincuff', n, 'steel', c, 28.6, 16, w=2.2, h=0.7, section=band)
    for x in (-1.4, 3.2):
        k.cable(f'kneehose{int(x > 0)}', (H.LUPLEG, (x, 30.0, 3.4)), (n, (x, 3.0, 7.0)), 'rubber', 0.6, 8, 6, sag=(0, 0, 2.2), lead=0.15, crease=70)


def teal_gun(k):
    teal(k, True)


# ---- what the knight and the disc head share: they are one frame in two armours ----

def follow(k, p, other, y0, y1):
    """A finished part made to bend: from height y0 (none of it) to y1 (all of it) it goes with another node."""
    m = k.bind[p.node]
    y = ((p.v - m[3, :3]) @ m[:3, :3].T)[:, 1]
    w = np.clip((y - y0) / (y1 - y0), 0, 1)
    p.a, p.b = np.full(len(y), p.node), np.full(len(y), k.node(other))
    turn = w > 0.5
    p.a[turn], p.b[turn], p.w = p.b[turn], p.a[turn].copy(), np.where(turn, 1 - w, w)


def slab(k, name, node, material, points, z0, z1, bevel=0.3, **kw):
    """A flat blade: an outline (x, y) between two depths, its edge ground to both sides."""
    from robot_mesh import inset
    q = np.asarray(points, float)
    m = (z0 + z1) / 2
    rows = [(inset(q, bevel * 3), z0), (q, m - 0.05), (q, m + 0.05), (inset(q, bevel * 3), z1)] if k.level == 0 else [(q, m - 0.3), (q, m + 0.3)]
    return k.rings(name, node, material, np.array([[(x, y, z) for x, y in o] for o, z in rows], float), **{'crease': 24, **kw})


def waist(k, section):
    """A ribbed column from the hips into the chest that bends with both."""
    r, t = H.ROOT, H.TORSO
    c = k.carrier('column', r, 'y', -26.8, -9.4, sections=(section,), soft=12, along=0.6)
    bend = lambda p: follow(k, p, t, -11.5, -21.5)
    bend(k.hull('column', r, 'steel', c, k.pick([-9.4, -12.4, (-13.9, 0), (-14.2, -0.9), (-15.0, -0.9), (-15.3, 0), -18.2, (-21.4, 0), (-21.7, -0.9), (-22.5, -0.9), (-22.8, 0), -26.6], [-9.4, -14.6, -20.4, -26.6], [-9.4, -26.6]),
                k.pick(18, 8, 6), out=k.pick(-0.35, 0.1, 0.9), ends=OPEN, crease=k.pick(36, 60)))
    if k.level:
        return
    for side, v in ((1, '+x'), (-1, '-x')):
        for i in range(5):
            bend(rib(k, f'columnslat{i}', r, 'silver', c, v, [(-2.6, -20.6 + 1.25 * i), (1.0, -20.8 + 1.25 * i), (4.8, -20.6 + 1.25 * i)], 4, w=0.95, h=0.6))
    for v in ('-z', '+z'):
        for i, (a, b) in enumerate(((-26.2, -23.2), (-21.0, -15.8), (-13.6, -9.8))):
            path, nn = on(c, v, [(0, a), (0, b)], 4, 0.0)
            bend(k.sweep(f'columnridge{i}', r, 'silver', path, slat(3.4, 0.5), normals=nn, sheet=True, crease=44))
    for s in BOTH:
        with k.side(s):
            bend(pipe(k, 'columnline', r, 'dark', c, 'wrap', [(-52, -10.4), (-52, -18.0), (-50, -26.0)], 7, r=0.7, lift=-0.25))
            bend(pipe(k, 'columnlineback', r, 'dark', c, 'wrap', [(52, -10.4), (52, -18.0), (50, -26.0)], 7, r=0.7, lift=-0.25))


def pipe_thigh(k):
    """The thigh of painted tubing: a bright spine before and behind, banded."""
    n = H.LUPLEG
    c = k.carrier('thigh', n, 'y', -2.2, 36.6, soft=11, along=0.6)
    if k.level:
        k.hull('thigh', n, 'steel', c, k.pick([], [-2.0, 1.5, 17.0, 36.4], [-2.0, 17.0, 36.4]), k.pick(0, 7, 5), out=k.pick(0, 0.3, 1.1), crease=70, ends=(True, False))
        return
    k.ball('hipball', n, 'dark', (0.4, -0.6, 0), 4.0, 9, 4)
    k.hull('thigh', n, 'steel', c, [(-1.6, -0.9), (-0.8, 0), (10.6, 0), (10.9, -0.8), (14.6, -0.8), (14.9, 0), 20, (30.2, 0), (30.5, -0.7), (32.7, -0.7), (33.0, 0), (35.6, -0.2)], 13, crease=36, ends=(True, False))
    for v, x in (('-z', 1.9), ('+z', 1.9)):
        for i, (a, b) in enumerate(((0.8, 9.8), (15.8, 29.4))):
            path, nn = on(c, v, [(x, a), (x + 0.2, b)], 5, 0.0)
            k.sweep(f'thighridge{i}', n, 'silver', path, slat(3.0, 0.8), normals=nn, sheet=True, crease=44)
    for i, (y, w) in enumerate(((12.7, 3.0), (31.4, 1.5))):
        hoop(k, f'thighband{i}', n, 'dark', c, y, 14, w=w, h=0.1, section=band)
    for i in range(3):
        rib(k, f'thighslat{i}', n, 'silver', c, '+x', [(-2.6, 18.4 + 2.6 * i), (3.6, 18.4 + 2.6 * i)], 4, w=1.2, h=0.9)
    pipe(k, 'thighline', n, 'dark', c, 'wrap', [(-28, 1.0), (-26, 18.0), (-30, 33.0)], 7, r=0.75, lift=-0.05)
    pipe(k, 'thighlineback', n, 'dark', c, 'wrap', [(34, 1.0), (32, 18.0), (36, 33.0)], 7, r=0.75, lift=-0.05)
    k.block('kneefork', n, 'steel', k.pivot(H.LLOWLEG, n) + (0.6, -1.8, 0.2), (5.4, 4.0, 6.0), 0.7)


def spine_arm(k):
    """The upper arm of three painted blocks with ribs between."""
    u = H.LUPARM
    e = k.pivot(H.LLOWARM, u)
    a, b = np.array((0.0, 0.0, -1.9)), e + (-0.2, -0.6, 0.4)
    d, long = direction(a, b), np.linalg.norm(b - a)
    if k.level:
        k.lathe('upperarm', u, 'steel', a, d, [(-1.0, 2.7), (long, 2.6)], k.pick(0, 5, 4), ends=OPEN, crease=100)
        return
    k.ball('armball', u, 'dark', (0, 0.4, -1.6), 3.2, 10, 5)
    k.lathe('armcore', u, 'dark', a, d, [(1.0, 1.7), (long - 0.6, 1.7)], 10, ends=OPEN)
    for i, (y, h) in enumerate(((2.6, 5.4), (15.2, long - 16.4))):
        k.lathe(f'armblock{i}', u, 'steel', a, d, [(y, 1.7), (y + 0.4, 2.5), (y + h / 2, 2.8), (y + h - 0.4, 2.5), (y + h, 1.7)], 12, ends=OPEN, crease=44)
    for i in range(4):
        k.lathe(f'armrib{i}', u, 'silver', a, d, [(8.6 + 1.6 * i, 1.6), (8.8 + 1.6 * i, 2.35), (9.7 + 1.6 * i, 2.35), (9.9 + 1.6 * i, 1.6)], 10, ends=OPEN)
    k.block('armfork', u, 'steel', b + (0.1, -1.4, 0.1), (3.6, 2.4, 4.2), 0.5, y=d)


def shin_carrier(k):
    """The shin's outline without the blade that stands off its outer side."""
    if 'shin' not in k.carriers:
        t = k.original(H.LLOWLEG)
        t = t[(t[..., 0].max(1) < 8.6) | (t[..., 2].max(1) - t[..., 2].min(1) > 3.0)]
        k.carriers['shin'] = Carrier(t, 'y', 0.6, 29.8, soft=6, along=0.5)
    return k.carriers['shin']


def knee_joint(k):
    n = H.LLOWLEG
    if k.level:
        if k.level == 1:
            k.lathe('knee', n, 'steel', (-3.0, 0.4, -0.2), (1, 0, 0), [(0, 3.4), (8.0, 3.4)], 6, crease=60)
        return
    k.lathe('knee', n, 'dark', (-3.6, 0, 0.2), (1, 0, 0), [(0, 2.8), (0.3, 3.4), (2.0, 3.4), (2.3, 2.9), (6.9, 2.9), (7.2, 3.4), (8.9, 3.4), (9.2, 2.8)], 14, ends=OPEN)
    for x, w in ((-3.6, -1), (5.6, 1)):
        k.lathe('kneepin', n, 'chrome', (x, 0, 0.2), (w, 0, 0), [(-0.2, 2.5), (0.5, 2.5), (1.1, 1.3)], 11, ends=(False, True), crease=60)
    for x in (-1.2, 3.0):
        k.cable(f'kneehose{int(x > 0)}', (H.LUPLEG, (x + 0.6, 30.0, 3.6)), (n, (x, 3.4, 6.4)), 'rubber', 0.6, 8, 6, sag=(0, 0, 2.2), lead=0.15, crease=70)


def gorget(k, material):
    """The broad ringed neck."""
    n, t = H.NECK, H.TORSO
    rows = k.pick([(-2.6, 3.0), (-1.4, 4.4), (0.6, 4.7), (0.9, 4.1), (1.5, 4.1), (1.8, 4.9), (3.8, 5.2), (4.1, 4.5), (4.7, 4.5), (5.0, 5.4), (8.4, 5.7)], [(-2.6, 3.2), (1.0, 5.0), (8.4, 5.9)], [(-2.0, 4.0), (8.4, 6.0)])
    seg = k.pick(16, 7, 5)
    a = np.arange(seg) * 2 * np.pi / seg + 0.3
    rings = np.array([[(np.cos(x) * q, y, np.sin(x) * q * 0.96 - 0.1 * y + 0.5) for x in a] for y, q in rows])
    follow(k, k.rings('gorget', n, material, rings, ends=OPEN, crease=k.pick(40, 100)), t, 3.0, 7.6)
    if k.level == 0:
        k.ball('neckball', n, 'dark', (0, -3.4, 0.4), 3.4, 11, 5)


# ---- the black knight ----

def knight(k, gun=False):
    """Black mirror plate with bright edges over grey tubing; a helmet with a slit of light."""
    pc, close = k.level == 0, k.level <= 1
    t = H.TORSO
    c = k.carrier('torso', t, 'y', -24.8, -1.4, sections=(0,), soft=9, along=0.7, axis_at=[(-25, 0, 6.5), (-19, 0, 4.5), (-13, 0, 3.0), (-6, 0, 5.0), (-1, 0, 7.5)])
    k.hull('body', t, k.pick('dark', 'black'), c, k.pick([-24.4, -21, -17, -12, -8, -5, -1.6], [-24.8, -19.4, -12.6, -5.6, -1.6], [-24.8, -18, -10.5, -1.6]), k.pick(20, 10, 8), out=k.pick(-0.9, 0.3, 0.7), crease=k.pick(34, 100))
    trim = [(0, -12.4), (6.6, -9.0), (12.4, -5.8), (14.8, -5.0)]
    if close:
        for s in BOTH:
            with k.side(s):
                rib(k, 'trim', t, k.pick('chrome', 'steel'), c, '-z', trim, k.pick(9, 4), w=2.6, h=k.pick(1.1, 0.9), section=k.pick(slat, band))
    if pc:
        for s in BOTH:
            with k.side(s):
                k.plate('breast', t, 'black', c, '-z', [(0.3, -23.6), (5.4, -22.8), (14.4, -19.8), (15.7, -13.0), (15.0, -7.4), (12.2, -8.0), (6.4, -11.2), (0.3, -14.4)], 20, high=0.8, bevel=0.4, bulge=1.1, rows=3, soft=0.6, mid=(8.4, -15.6), crease=60, deep=1.2)
                k.plate('shoulderblade', t, 'black', c, '+z', [(0.4, -23.8), (6.0, -23.0), (14.6, -19.8), (15.6, -13.0), (14.8, -9.0), (8.0, -8.4), (0.4, -9.8)], 18, high=0.8, bevel=0.4, bulge=0.8, rows=2, soft=0.6, mid=(8.0, -15.4), crease=60, deep=1.2)
                k.plate('lat', t, 'black', c, '+z', [(5.4, -7.4), (14.4, -7.8), (12.8, -3.6), (9.0, -2.0), (6.0, -2.8)], 12, high=0.6, bevel=0.35, bulge=0.4, rows=2, soft=0.6, crease=50)
                k.plate('flank', t, 'black', c, '+x', [(-2.0, -18.4), (9.6, -19.6), (13.0, -11.0), (10.6, -4.6), (0.0, -4.6), (-5.4, -9.0)], 12, high=0.4, bevel=0.35, bulge=0.3, rows=1, soft=0.8, crease=44)
                rib(k, 'neckedge', t, 'chrome', c, '-z', [(0.0, -21.8), (4.4, -22.2), (9.6, -21.6)], 6, w=0.9, h=1.4)
                rib(k, 'backtrim', t, 'chrome', c, '+z', [(0.0, -8.9), (7.6, -7.9), (14.6, -8.3)], 7, w=0.9, h=1.2)
                for i in range(3):
                    rib(k, f'fauld{i}', t, 'steel', c, '-z', [(0, -9.6 + 2.0 * i), (5.0 + i, -7.0 + 1.7 * i), (9.6 - i, -4.7 + 1.3 * i)], 5, w=1.7, h=0.5, section=slat)
        for i in range(6):
            p, nn = c.view('+z', [(0, -21.6 + 2.5 * i)])
            down = np.cross((1, 0, 0), nn[0])
            k.block('vertebra', t, 'silver', p[0] + nn[0] * 0.7, (2.0, 2.4, 1.8), 0.5, y=down if down[1] > 0 else -down, taper=(0.6, 0.5), edges='long')
        hoop(k, 'collar', t, 'steel', c, -23.6, 16, w=1.3, h=0.6)
    waist(k, 2)

    # ---- the hips: a skirt of plates, bright along its lower edge
    r = H.ROOT
    c = k.carrier('hips', r, 'y', -10.2, 5.6, sections=(0,), soft=8, along=0.4)
    k.hull('hips', r, k.pick('dark', 'black'), c, k.pick([(-8.6, -2.6), (-8.7, -0.8), -8, -4, -0.6, 2.4, 5.4], [-8.9, -0.8, 5.4], [-8.9, -0.8, 5.4]), k.pick(18, 9, 7), out=k.pick(-0.6, 0.2, 0.5), crease=k.pick(34, 100))
    if pc:
        for s in BOTH:
            with k.side(s):
                for name, v in (('tassetfront', '-z'), ('tassetback', '+z')):
                    k.plate(name, r, 'black', c, v, [(0.35, -9.6), (5.0, -9.0), (10.6, -8.2), (11.8, -2.0), (6.6, -0.4), (0.35, -2.2)], 14, high=0.75, bevel=0.35, bulge=0.6, rows=2, soft=0.5, crease=50, mid=(5.4, -5.2), deep=1.0)
                    k.plate(name + 'low', r, 'black', c, v, [(0.4, -0.6), (6.4, 1.2), (5.0, 3.4), (0.4, 5.4)], 8, high=0.6, bevel=0.35, bulge=0.4, rows=1, soft=0.4, crease=50)
                    rib(k, name + 'edge', r, 'chrome', c, v, [(0, -1.5), (6.6, 0.4), (11.6, -1.2)], 6, w=1.1, h=1.0)
                k.plate('tassetside', r, 'black', c, '+x', [(-4.6, -8.4), (6.6, -8.4), (8.4, -3.0), (7.6, 0.6), (-4.8, 0.6), (-5.6, -3.0)], 12, high=0.9, bevel=0.35, bulge=0.3, rows=1, soft=0.8, crease=44)
                k.lathe('hipport', r, 'dark', k.pivot(H.LUPLEG, r) + (0, 0.6, 0), (0.1, 1, 0), [(0, 4.6), (2.0, 4.6), (2.5, 4.1)], 14, ends=OPEN)
        hoop(k, 'belt', r, 'steel', c, -8.6, 18, w=1.4, h=0.6)
    gorget(k, k.pick('chrome', 'steel'))
    knight_head(k)
    for s in BOTH:
        with k.side(s):
            k.tag = '' if s > 0 else 'r'
            n = H.LSHOULDER
            c = k.carrier('shoulder', n, 'x', -5.6, 9.6, soft=11, along=0.7)
            lames = [(-5.4, -0.7), (-5.0, 0)]
            for i in range(3):                                               # three lames, each over the next
                lames += [(-1.4 + 3.6 * i, 0.55), (-1.2 + 3.6 * i, -0.2)]
            k.hull('pauldron', n, 'black', c, k.pick(lames + [(8.4, 0.2), (9.6, -0.8)], [-5.4, 3.0, 9.4], [-5.2, 3.2, 9.4]), k.pick(18, 7, 5), crease=k.pick(40, 100), out=k.pick(0.1, 0.4, 0.9))
            if pc:
                for i in range(3):
                    hoop(k, f'pauldronedge{i}', n, 'chrome', c, -1.5 + 3.6 * i, 16, w=0.55, h=0.85)
                k.lathe('pauldronstud', n, 'chrome', (8.8, 1.8, 0), (1, 0, 0), [(0, 2.8), (0.9, 2.6), (1.5, 1.8), (1.8, 0.8)], 12, ends=(False, True), crease=70)
            spine_arm(k)
            if not (gun and s < 0):
                rod_forearm(k, 'black')
                hand(k, H.LHAND, 'black' if s > 0 else 'chrome')
            k.tag = ''
            pipe_thigh(k)
            knight_shin(k)
            chrome_foot(k)
    if gun:
        gun_arm(k, 'black')


def knight_head(k):
    pc, close = k.level == 0, k.level <= 1
    n = H.HEAD
    c = k.carrier('helmet', n, 'y', -12.7, 8.7, sections=(2, 3), soft=9, along=0.6, axis_at=[(-13, 0, 0.0), (-6, 0, -0.6), (3, 0, -1.0), (9, 0, -4.0)])
    k.hull('helmet', n, 'black', c, k.pick([-12.6, -11.8, -10, -7, -4, -1, 2, 4.4, 6.6, 8.6], [-12.6, -9.6, -5.0, 3.0, 8.6], [-12.6, -9, 1, 8.6]), k.pick(18, 9, 7), out=k.pick(-0.1, 0.2, 0.7), crease=k.pick(44, 90))
    k.plate('light', n, 'visor', c, '-z', [(-5.0, -2.2), (0, -2.3), (5.0, -2.2), (4.6, 0.1), (0, 0.2), (-4.6, 0.1)], k.pick(12, 6), high=k.pick(0.95, 1.0, 1.9), bevel=0.25, bulge=0.1, rows=k.pick(2, 1), crease=85)
    if close:
        k.plate('mask', n, k.pick('chrome', 'steel'), c, '-z', [(-4.6, 0.6), (0, k.pick(0.7, 0.5)), (4.6, 0.6), (5.0, 3.4), (3.4, 8.2), (-3.4, 8.2), (-5.0, 3.4)], k.pick(16, 8), high=k.pick(1.0, 0.9), bevel=0.4, bulge=0.5, rows=k.pick(3, 1), soft=k.pick(0.6, 0), crease=50)
    if not pc:
        if close:                                                            # the edge of the helmet over the face
            k.plate('brow', n, 'steel', c, '-z', [(-3.9, -8.8), (0, -7.2), (3.9, -8.8), (5.4, -3.2), (0, -3.0), (-5.4, -3.2)], 6, high=1.2, bevel=0.3, rows=1)
            for s in BOTH:
                with k.side(s):
                    rib(k, 'visorpeak', n, 'steel', c, '-z', [(0, -7.4), (4.7, -9.9)], 2, w=1.6, h=1.7, section=band)
        return
    k.plate('brow', n, 'chrome', c, '-z', [(-3.8, -8.8), (0, -6.9), (3.8, -8.8), (5.4, -4.2), (5.0, -2.7), (-5.0, -2.7), (-5.4, -4.2)], 12, high=0.4, bevel=0.3, bulge=0.3, rows=2, soft=0.4, crease=50)
    k.plate('lidtop', n, 'dark', c, '-z', [(-5.4, -3.0), (5.4, -3.0), (5.2, -2.2), (-5.2, -2.2)], 6, high=1.4, bevel=0.25, rows=1)
    k.plate('lidlow', n, 'dark', c, '-z', [(-5.0, 0.1), (5.0, 0.1), (4.8, 0.8), (-4.8, 0.8)], 6, high=1.4, bevel=0.25, rows=1)
    path, nn = on(c, '-z', [(0, 1.2), (0, 7.8)], 5, 1.1)
    k.sweep('nose', n, 'chrome', path, ridge(1.6, 1.0), normals=nn, sheet=True, crease=30)
    for s in BOTH:
        with k.side(s):
            for i in range(3):
                rib(k, f'breath{i}', n, 'dark', c, '-z', [(1.5 + 0.9 * i, 2.6 + 0.5 * i), (1.4 + 0.75 * i, 6.6 - 0.4 * i)], 3, w=0.45, h=1.75)
            # the shell: what lies behind the opening, and the jaw guard below it, each with a bright lip
            k.plate('cowl', n, 'black', c, '+x', [(-4.6, -8.4), (-1.0, -9.6), (4.4, -9.0), (6.6, -5.6), (7.2, -0.9), (0.6, -1.0)], 16, high=0.6, bevel=0.35, bulge=0.25, rows=2, soft=0.5, crease=60)
            k.plate('jaw', n, 'black', c, '+x', [(0.4, -0.3), (6.8, -0.2), (4.8, 4.6), (-1.4, 6.0), (-6.8, 7.8), (-7.8, 6.0), (-7.6, 1.6)], 16, high=0.8, bevel=0.35, bulge=0.4, rows=2, soft=0.5, crease=60)
            rib(k, 'cowllip', n, 'steel', c, '+x', [(-5.6, -8.4), (-3.0, -5.2), (0.2, -0.9)], 6, w=0.9, h=0.95, section=band)
            rib(k, 'jawlip', n, 'steel', c, '+x', [(0.2, -0.4), (-4.0, 0.6), (-8.0, 1.4)], 5, w=0.9, h=1.1, section=band)
            rib(k, 'visorpeak', n, 'black', c, '-z', [(0, -7.2), (2.3, -8.3), (4.6, -9.3)], 4, w=1.7, h=0.9, section=slat)
            p, nn = c.view('+x', [(-0.4, -0.6)])
            k.lathe('hinge', n, 'steel', p[0], nn[0], [(0.4, 1.9), (1.5, 1.9), (1.8, 1.6), (1.8, 0.9), (1.5, 0.8)], 12, ends=(False, True))
    for i in range(3):
        rib(k, f'nape{i}', n, 'black', c, 'wrap', [(24, 1.4 + 2.1 * i), (90, 1.0 + 2.1 * i), (156, 1.4 + 2.1 * i)], 9, w=2.0, h=0.7 + 0.2 * i, section=slat)
    a, na = c.view('-z', [(0, -7.4), (0, -8.8), (0, -10.2), (0, -11.6)])
    b, nb = c.view('+z', [(0, y) for y in (-11.4, -9.0, -6.0, -3.0, 0.2)])
    k.sweep('crest', n, 'steel', np.concatenate([a, [[0, -12.75, 0.2]], b]), slat(1.3, 0.55), normals=np.concatenate([na, [[0, -1.0, 0]], nb]), sheet=True, crease=44)


def knight_shin(k):
    pc = k.level == 0
    n = H.LLOWLEG
    c = shin_carrier(k)
    k.hull('shin', n, 'black', c, k.pick([0.8, 3, 6, 9, 13, 18, 24, 29.6], [0.8, 8.6, 18.0, 29.6], [0.8, 8.6, 29.6]), k.pick(18, 8, 6), out=k.pick(0.1, 0.4, 1.1), crease=k.pick(60, 100), ends=(pc, k.level == 2))
    fin = [(-12.0, 0.7, 1.3, -13.2, -12.4), (-8.6, -1.6, 3.6, -12.8, -9.2), (-5.8, -4.0, 6.0, -12.0, -7.0), (-2.0, -4.1, 6.1, -11.0, -2.4), (1.0, -4.2, 6.2, -10.2, 0.4), (4.0, -4.2, 6.2, -8.8, 0.6)]
    calf = [(-6.0, 0.4, 1.6, 4.6, 3.6), (-4.4, -1.4, 3.4, 5.8, 2.2), (0.6, -4.2, 6.2, 8.4, 1.0), (4.0, -4.8, 6.8, 9.6, 1.6)]
    wedge(k, 'fin', n, 'black', k.pick(fin, [fin[0], fin[2], fin[4], fin[5]], [fin[0], fin[4]]), 0.22, ends=(True, False))
    wedge(k, 'calf', n, 'black', k.pick(calf, calf[1:], calf[1:3]), 0.35, ends=(True, False))
    slab(k, 'blade', n, 'black', [(14.0, -6.2), (13.6, 0.0), (10.2, 14.0), (6.2, 27.6), (4.6, 20.0), (4.6, 3.0), (9.6, -2.0)][0:7] if pc else [(14.0, -6.2), (10.6, 12.0), (6.2, 27.6), (4.6, 2.0)], 2.2, 3.9)
    knee_joint(k)
    if not pc:
        return
    edge = np.array([(1.0, -11.8, -13.3), (1.0, -6.0, -12.3), (1.0, 0.0, -10.7), (1.0, 6.0, -8.2)])
    k.sweep('finedge', n, 'chrome', edge, ridge(1.3, 0.55), normals=np.tile((0, -0.1, -1.0), (4, 1)), sheet=True, crease=30)
    path, nn = on(c, '-z', [(1.0, 5.4), (1.0, 28.0)], 6, 0.1)
    k.sweep('shinedge', n, 'chrome', path, ridge(1.3, 0.75), normals=nn, sheet=True, crease=30)
    for v in ('+x', '-x'):
        pipe(k, 'flute0', n, 'black', c, v, [(-5.6, 5.0), (0.6, 26.0)], 6, r=0.8, lift=0.1)
        rib(k, 'shinseam', n, 'dark', c, v, [(-0.6, 2.4), (1.6, 13.0), (3.6, 27.0)], 6, w=1.0, h=0.35, section=band)
        pipe(k, 'flute1', n, 'black', c, v, [(5.6, 6.0), (5.0, 26.0)], 6, r=0.8, lift=0.1)
        rib(k, 'topedge', n, 'chrome', c, v, [(-8.4, 4.4), (-2.6, 4.0), (3.0, 4.4), (8.6, 5.2)], 6, w=0.8, h=0.6)
    for i in range(3):
        rib(k, f'calfrib{i}', n, 'steel', c, 'wrap', [(44, 16.6 + 3.2 * i), (90, 17.0 + 3.2 * i), (136, 16.6 + 3.2 * i)], 7, w=1.6, h=0.55, section=slat)
    hoop(k, 'shincuff', n, 'steel', c, 28.6, 12, w=2.2, h=0.7, section=band)


def knight_gun(k):
    knight(k, True)


# ---- the disc head ----

def disc(k, claws=False):
    """Bone-coloured shells, ribbed like muscle, over grey tubing; a saucer for a head with a red band round its front."""
    pc = k.level == 0
    t = H.TORSO
    c = k.carrier('torso', t, 'y', -24.8, -1.4, sections=(1, 2), soft=9, along=0.7, axis_at=[(-25, 0, 6.5), (-19, 0, 4.5), (-13, 0, 3.0), (-6, 0, 5.0), (-1, 0, 7.5)])
    k.hull('body', t, k.pick('umber', 'ivory'), c, k.pick([-24.4, -21, -17, -12, -8, -5, -1.6], [-24.8, -19.4, -12.6, -5.6, -1.6], [-24.8, -18, -10.5, -1.6]), k.pick(20, 10, 8), out=k.pick(-0.6, 0.4, 1.2), crease=k.pick(34, 70))
    if pc:
        for v, name in (('-z', 'front'), ('+z', 'back')):
            k.plate('collar' + name, t, 'ivory', c, v, [(-3.6, -24.2), (3.6, -24.2), (4.4, -21.6), (0, -20.9), (-4.4, -21.6)], 10, high=0.8, bevel=0.35, bulge=0.4, rows=2, soft=0.6, crease=50)
        k.plate('sternum', t, 'ivory', c, '-z', [(-4.8, -20.2), (4.8, -20.2), (4.6, -16.6), (0, -14.8), (-4.6, -16.6)], 14, high=0.9, bevel=0.4, bulge=0.7, rows=2, soft=0.8, crease=50)
        k.plate('midback', t, 'ivory', c, '+z', [(-4.6, -19.6), (4.6, -19.6), (4.8, -14.8), (0, -13.0), (-4.8, -14.8)], 14, high=0.9, bevel=0.4, bulge=0.6, rows=2, soft=0.8, crease=50)
        k.plate('loin', t, 'ivory', c, '+z', [(-5.0, -9.8), (5.0, -9.8), (4.4, -5.6), (-4.4, -5.6)], 10, high=0.6, bevel=0.35, bulge=0.3, rows=1, soft=0.8, crease=50)
        for i in range(3):
            rib(k, f'chestrib{i}', t, 'umber', c, '-z', [(-5.4 + 0.5 * i, -13.6 + 0.9 * i), (0, -13.0 + 0.9 * i), (5.4 - 0.5 * i, -13.6 + 0.9 * i)], 5, w=0.7, h=0.5)
            rib(k, f'backrib{i}', t, 'steel', c, '+z', [(-7.0, -12.6 + 0.95 * i), (0, -12.2 + 0.95 * i), (7.0, -12.6 + 0.95 * i)], 5, w=0.75, h=0.5)
        for s in BOTH:
            with k.side(s):
                for i in range(4):                                           # the muscles over the shoulder, front to back
                    x = 6.5 + 2.35 * i
                    top = -24.5 + (x - 3.3) * 0.44
                    lo = -12.4 - 0.5 * i
                    a, na = c.view('-z', [(x * 0.94, lo), (x * 0.98, (lo + top) / 2), (x, top + 1.6), (x, top + 0.4)])
                    b, nb = c.view('+z', [(x, top + 0.4), (x, top + 1.6), (x * 0.98, -16.6), (x * 0.95, -13.4)])
                    k.sweep(f'muscle{i}', t, 'ivory', np.concatenate([a, b]), band(2.2, 0.95), normals=np.concatenate([na, nb]), widths=[0.55, 0.95, 1, 1, 1, 1, 0.95, 0.55], sheet=True, crease=60)
                k.plate('chevron', t, 'ivory', c, '-z', [(0.3, -12.2), (4.8, -10.8), (13.8, -6.0), (13.6, -3.8), (5.0, -7.2), (0.3, -8.2)], 14, high=0.9, bevel=0.4, bulge=0.4, rows=2, soft=0.5, deep=1.0, crease=50)
                k.plate('lowback', t, 'ivory', c, '+z', [(10.0, -10.4), (14.2, -9.4), (13.0, -4.4), (9.8, -2.2), (9.6, -6.4)], 10, high=0.7, bevel=0.35, bulge=0.4, rows=1, soft=0.6, crease=50)
                for i in range(3):
                    rib(k, f'side{i}', t, 'ivory' if i != 1 else 'umber', c, '+x', [(-4.6, -8.6 + 2.0 * i), (2.0, -8.8 + 2.0 * i), (9.0, -8.6 + 2.0 * i)], 5, w=1.6, h=0.6, section=slat)
                    rib(k, f'oblique{i}', t, 'steel', c, '-z', [(8.4 + 1.5 * i, -11.4), (10.0 + 1.5 * i, -8.6)], 3, w=0.8, h=0.5)
        for i in range(4):
            p, nn = c.view('+z', [(0, -12.0 + 2.2 * i)])
            down = np.cross((1, 0, 0), nn[0])
            k.block('vertebra', t, 'silver', p[0] + nn[0] * 0.6, (1.8, 1.8, 1.6), 0.45, y=down if down[1] > 0 else -down, taper=(0.7, 0.6), edges='long')
        k.lathe('necksocket', t, 'dark', (-0.1, -23.2, 6.3), (0, -1, 0), [(0, 5.8), (1.5, 5.6), (2.0, 5.0)], 14, ends=OPEN)
    waist(k, 1)

    # ---- the hips
    r = H.ROOT
    c = k.carrier('hips', r, 'y', -10.2, 5.6, sections=(2,), soft=8, along=0.4)
    k.hull('hips', r, k.pick('umber', 'ivory'), c, k.pick([(-8.6, -2.6), (-8.7, -0.8), -8, -4, -0.6, 2.4, 5.4], [-8.9, -0.8, 5.4], [-8.9, -0.8, 5.4]), k.pick(18, 9, 7), out=k.pick(-0.45, 0.2, 0.9), crease=k.pick(34, 70))
    if pc:
        for v, name in (('-z', 'front'), ('+z', 'back')):
            rib(k, 'yoke' + name, r, 'ivory', c, v, [(-4.0, -9.4), (-4.1, -3.4), (-3.0, 1.0), (0, 3.4), (3.0, 1.0), (4.1, -3.4), (4.0, -9.4)], 17, w=2.0, h=1.0, section=slat)
            k.plate('boss' + name, r, 'ivory', c, v, [(-2.0, -0.6), (2.0, -0.6), (1.4, 3.6), (0, 4.8), (-1.4, 3.6)], 10, high=1.2, bevel=0.4, bulge=0.4, rows=2, soft=0.6, crease=50)
            for i in range(3):
                rib(k, f'yokeslat{i}{name}', r, 'steel', c, v, [(-2.8, -7.8 + 2.2 * i), (2.8, -7.8 + 2.2 * i)], 4, w=1.2, h=0.5)
        for s in BOTH:
            with k.side(s):
                rib(k, 'girdle', r, 'ivory', c, 'wrap', [(-64, -7.4), (-30, -7.6), (0, -7.6), (30, -7.6), (64, -7.4)], 9, w=2.4, h=0.8, section=slat)
                for v, name in (('-z', 'front'), ('+z', 'back')):
                    for i in range(3):
                        rib(k, f'strap{i}{name}', r, 'ivory', c, v, [(5.6, -3.0 + 1.9 * i), (8.6, -4.1 + 1.7 * i), (11.0 - 0.5 * i, -5.0 + 1.7 * i)], 4, w=1.1, h=0.6)
                k.plate('hipside', r, 'umber', c, '+x', [(-3.6, -4.8), (6.8, -4.8), (7.8, 0.6), (-4.2, 0.6)], 8, high=0.5, bevel=0.35, rows=1, soft=0.6)
                k.lathe('hipport', r, 'dark', k.pivot(H.LUPLEG, r) + (0, 0.6, 0), (0.1, 1, 0), [(0, 4.6), (2.0, 4.6), (2.5, 4.1)], 14, ends=OPEN)
        k.lathe('waistseat', r, 'dark', (0, -7.8, 1.2), (0, -1, 0), [(0, 7.4), (0.8, 7.2), (1.3, 6.4)], 16, ends=OPEN)
    gorget(k, k.pick('chrome', 'steel'))
    disc_head(k)
    for s in BOTH:
        with k.side(s):
            k.tag = '' if s > 0 else 'r'
            n = H.LSHOULDER
            c = k.carrier('shoulder', n, 'x', -5.6, 9.6, soft=11, along=0.7)
            k.hull('shoulder', n, k.pick('umber', 'ivory'), c, k.pick([(-5.4, -0.6), -4.8, 0, 5, 8.4, (9.4, -1.0)], [-5.4, 3.0, 9.4], [-5.2, 3.2, 9.4]), k.pick(14, 7, 5), crease=k.pick(40, 70), out=k.pick(-0.4, 0.4, 1.2))
            if pc:
                for i, (x, w) in enumerate(((-3.8, 2.3), (-0.8, 2.4), (3.2, 3.6), (7.4, 3.0))):
                    hoop(k, f'deltoid{i}', n, 'ivory', c, x, 16, w=w, h=0.6 + 0.15 * (i == 2), section=band)
                k.lathe('shouldercap', n, 'ivory', (8.0, 1.6, 0), (1, 0, 0), [(0, 4.4), (1.4, 4.2), (2.0, 3.6), (2.0, 2.6), (1.5, 2.4)], 14, ends=OPEN, crease=40)
                k.lathe('shoulderpin', n, 'chrome', (8.8, 1.6, 0), (1, 0, 0), [(0, 2.4), (1.0, 2.2), (1.5, 1.3)], 11, ends=(False, True), crease=60)
            spine_arm(k)
            rod_forearm(k, 'black')
            if claws:
                claw(k)
            else:
                hand(k, H.LHAND, 'black' if s > 0 else 'chrome')
            k.tag = ''
            pipe_thigh(k)
            disc_shin(k)
            chrome_foot(k)


def disc_head(k):
    pc = k.level == 0
    n = H.HEAD
    if 'saucer' not in k.carriers:
        o = k.original(n)
        k.carriers['saucer'] = Carrier(o[o[..., 0].min(1) > -10.4], 'y', -2.9, 7.9, soft=10, along=0.3)
    c = k.carriers['saucer']
    k.hull('saucer', n, k.pick('chrome', 'steel'), c, k.pick([(-2.9, -2.6), (-2.95, -0.3), (-2.6, 0.2), (-1.5, 0.3), (-1.2, -0.3), (1.9, -0.3), (2.2, 0.3), 3.4, 5.2, (7.8, 0)], [-2.9, -0.9, 2.0, 7.8], [-2.9, 0.6, 7.8]), k.pick(20, 10, 6), out=k.pick(0, 0.2, 1.0), crease=k.pick(36, 60))
    rib(k, 'light', n, 'visor', c, 'wrap', [(-170, 0.4), (-130, 0.4), (-90, 0.4), (-50, 0.4), (-10, 0.4)], k.pick(15, 7, 5), w=k.pick(2.9, 2.6), h=k.pick(0.05, 1.35, 3.1), section=band)
    mast = np.array((-12.0, 0.4, -1.0))
    k.lathe('mast', n, k.pick('chrome', 'steel'), mast, (0, -1, 0), k.pick([(0, 0.95), (2.0, 0.85), (2.1, 0.6), (7.0, 0.45), (7.2, 0.3), (13.2, 0.08)], [(0, 1.0), (13.2, 0.1)]), k.pick(8, 3, 3), ends=OPEN, crease=60)
    if k.level < 2:
        k.block('pod', n, k.pick('black', 'steel'), (-10.6, 0.8, -0.8), (5.0, 3.2, 3.6), 0.6, edges=k.pick('all', 'none'))
    if not pc:
        return
    rib(k, 'rearband', n, 'steel', c, 'wrap', [(-4, 0.4), (45, 0.4), (90, 0.4), (135, 0.4), (184, 0.4)], 13, w=2.6, h=0.3, section=slat)
    for i in range(9):                                                       # the bars before the light
        a = -154 + 16 * i
        rib(k, 'mullion', n, 'dark', c, 'wrap', [(a, -1.2), (a, 2.0)], 2, w=0.7, h=0.45)
    top = c.at(np.radians(-90), -2.9)[0], c.at(np.radians(90), -2.9)[0]
    mid = (top[0] + top[1]) / 2
    for i, q in enumerate((0.78, 0.46)):                                     # rings on the lid
        th = np.radians(np.arange(20) * 18)
        p = c.at(th, np.full(20, -2.8))[0]
        p = mid + (p - mid) * q
        k.sweep(f'lidring{i}', n, 'dark' if i else 'steel', p + (0, -0.02, 0), ridge(0.9, 0.35), normals=np.tile((0, -1.0, 0), (20, 1)), closed=True, sheet=True, crease=30)
    k.lathe('lidcap', n, 'chrome', mid, (0, -1, 0), [(-0.2, 2.4), (0.5, 2.2), (0.8, 1.4), (0.9, 0.6)], 12, ends=(False, True), crease=70)
    for i in range(8):
        a = np.radians(45 * i + 22)
        p, q = c.at(a, 3.2), c.at(a, 7.0)
        k.sweep('keel', n, 'steel', np.array([p[0], (p[0] + q[0]) / 2, q[0]]), ridge(0.9, 0.5), normals=np.array([p[1], p[1], q[1]]), sheet=True, crease=30)
    k.lathe('neckmount', n, 'dark', (0, 9.0, 0.4), (0, -1, 0), [(0, 3.0), (0.4, 3.8), (2.2, 4.0)], 14, ends=(True, False))


def disc_shin(k):
    pc = k.level == 0
    n = H.LLOWLEG
    c = shin_carrier(k)
    k.hull('shin', n, k.pick('umber', 'ivory'), c, k.pick([0.8, 3, 6, 9, 13, 18, 24, 29.6], [0.8, 8.6, 18.0, 29.6], [0.8, 8.6, 29.6]), k.pick(18, 8, 6), out=k.pick(-0.4, 0.4, 0.8), crease=k.pick(40, 70), ends=(pc, False))
    fin = [(-12.0, 0.7, 1.3, -13.2, -12.4), (-8.6, -1.6, 3.6, -12.8, -9.2), (-5.8, -4.0, 6.0, -12.0, -7.0), (-2.0, -4.1, 6.1, -11.0, -2.4), (1.0, -4.2, 6.2, -10.2, 0.4), (4.4, -4.2, 6.2, -9.0, -1.0)]
    calf = [(-6.0, 0.4, 1.6, 4.6, 3.6), (-4.4, -1.4, 3.4, 5.8, 2.2), (0.6, -4.2, 6.2, 8.4, 1.0), (4.0, -4.8, 6.8, 9.6, 1.6)]
    wedge(k, 'fin', n, 'ivory', k.pick(fin, [fin[0], fin[2], fin[4], fin[5]], [fin[0], fin[4]]), 0.22, ends=(True, False))
    wedge(k, 'calf', n, k.pick('umber', 'ivory'), k.pick(calf, calf[1:], calf[1:3]), 0.35, ends=(True, False))
    knee_joint(k)
    if not pc:
        return
    k.plate('shinhigh', n, 'ivory', c, '-z', [(-2.6, 5.6), (4.6, 5.6), (5.0, 12.8), (-3.0, 12.8)], 12, high=0.8, bevel=0.4, bulge=0.3, rows=2, soft=0.8, crease=50)
    k.plate('shinlow', n, 'ivory', c, '-z', [(-2.9, 15.0), (4.9, 15.0), (4.4, 21.2), (-2.4, 21.2)], 12, high=0.8, bevel=0.4, bulge=0.3, rows=2, soft=0.8, crease=50)
    rib(k, 'shinbar', n, 'silver', c, '-z', [(-2.8, 23.4), (1.0, 23.6), (4.8, 23.4)], 5, w=1.5, h=0.9, section=slat)
    k.plate('shintoe', n, 'ivory', c, '-z', [(-2.6, 25.4), (4.6, 25.4), (4.4, 29.2), (-2.4, 29.2)], 8, high=0.6, bevel=0.35, rows=1, soft=0.5, crease=50)
    k.plate('calfplate', n, 'ivory', c, '+z', [(-4.6, 1.4), (1.0, 0.8), (6.6, 1.4), (8.4, 5.6), (7.0, 9.2), (-5.0, 9.2), (-6.4, 5.6)], 16, high=0.9, bevel=0.4, bulge=1.0, rows=2, soft=1.0, deep=1.2, crease=50)
    for i, (y, w) in enumerate(((11.6, 2.4), (15.4, 2.8), (19.4, 2.6), (23.2, 2.4))):
        rib(k, f'calfrib{i}', n, 'ivory', c, 'wrap', [(28, y - 0.3), (60, y), (90, y + 0.1), (120, y), (152, y - 0.3)], 9, w=w, h=0.75, section=band)
    for i, y in enumerate((-3.6, -1.4)):
        k.lathe(f'kneerib{i}', n, 'ivory', (1.0, y, 3.6 - 0.3 * i), (0, 1, 0), [(0, 1.8 + 1.4 * i), (0.3, 2.6 + 1.5 * i), (1.0, 2.7 + 1.5 * i), (1.3, 1.9 + 1.4 * i)], 11, ends=OPEN)
    for v in ('+x', '-x'):
        pipe(k, 'sideline', n, 'steel', c, v, [(-3.0, 5.0), (-0.6, 13.0), (2.4, 25.6)], 6, r=0.7, lift=0.2)
        pipe(k, 'sidelow', n, 'steel', c, v, [(1.4, 6.0), (2.6, 14.0), (3.6, 21.0)], 6, r=0.55, lift=0.2)
        k.plate('sideplate', n, 'ivory', c, v, [(-7.4, 6.2), (-4.4, 6.0), (-2.4, 12.6), (-5.0, 13.0)], 4, high=0.5, bevel=0.3, rows=1, crease=50)
    hoop(k, 'shincuff', n, 'steel', c, 28.8, 12, w=1.8, h=0.6, section=band)


def claw(k):
    """Three talons on a round wrist block."""
    n = H.LHAND
    m = k.pick('chrome', 'steel')
    if k.level:
        k.block('clawpalm', n, m, (0.2, 3.0, 0), (4.4, 9.6, 9.4), edges='none', crease=80, rim=False)
    else:
        k.lathe('wrist', n, 'dark', (0.1, -1.8, 0), (0, 1, 0), [(0, 2.2), (0.5, 2.8), (1.6, 2.8), (2.0, 2.3), (2.6, 3.0), (3.6, 3.0)], 11, ends=OPEN)
        k.block('clawpalm', n, 'chrome', (0.2, 3.8, 0), (4.2, 7.0, 9.4), 0.9, crease=50)
        k.lathe('clawdisc', n, 'steel', (-1.8, 3.9, 0), (1, 0, 0), [(-0.7, 2.2), (4.6, 2.2)], 11, crease=40)
    for i, pts in enumerate((((0.2, 6.4, 3.4), (-3.6, 13.4, 4.7), (0.2, 18.2, 4.2)), ((0.6, 6.6, -3.2), (0.0, 12.4, -4.2), (5.4, 13.8, -4.4)), ((0.2, 2.4, 3.6), (2.4, 3.6, 8.2), (6.8, 6.4, 10.4)))):
        p = np.array(pts)
        if k.level == 2:                                                     # a talon in one piece
            p = np.array([p[0], 0.25 * p[1] + 0.75 * p[2]])
        for j, (w, taper) in enumerate(((3.0, 0.86), (2.5, 0.22))[:len(p) - 1] if k.level < 2 else ((3.8, 0.45),)):
            y = direction(p[j], p[j + 1])
            x = np.cross(y, (0, 0, 1) if i < 2 else (0, 1, 0))
            k.block(f'talon{i}{j}', n, m, (p[j] + p[j + 1]) / 2, (w, np.linalg.norm(p[j + 1] - p[j]) + 0.8 * (j == 0), w * 0.8), 0.6, x=x, y=y, taper=(taper, taper), edges=k.pick('long', 'none'), crease=k.pick(50, 80), rim=False)
        if k.level == 0:
            y = np.cross(direction(p[0], p[1]), direction(p[1], p[2]))
            k.lathe(f'knuckle{i}', n, 'dark', p[1] - y / np.linalg.norm(y) * 1.5, y, [(0, 1.0), (0.25, 1.5), (2.75, 1.5), (3.0, 1.0)], 8)


def disc_claws(k):
    disc(k, True)


RECIPES = {'teal': teal, 'teal_gun': teal_gun, 'knight': knight, 'knight_gun': knight_gun, 'disc': disc, 'disc_claws': disc_claws}


def looks(Robot):
    class Shell(Robot):
        """No light that changes, so the head shares the body's picture and the third slot is a second reflection map."""
        painted, groups = ('body',), 3
        lights = None

        def group(self, node):
            return 0

        def representatives(self, slot):
            return range(20)

        def picture(self, skin):
            return 'body0'

    class Teal(Shell):
        mirrors = {'chrome': (1, 735), 'cyan': (2, 987)}
        PALETTE = {'metal': ((988, 989, 990), False), 'cyan': ((987,), None)}

    class Knight(Shell):
        mirrors = {'chrome': (1, 735), 'black': (2, 991)}
        PALETTE = {'metal': ((988, 990, 992), False)}

    class Disc(Knight):
        lamp = (225, 18, 18)
        PALETTE = {'metal': ((988, 990, 992), False), 'bone': ((1008, 1009, 1010, 1011), None)}

    one = dict(frames=1, paints=1, lights=None)
    return {'teal_gun': Teal('teal_gun', 10, **one), 'teal': Teal('teal', 25, **one),
            'knight_gun': Knight('knight_gun', 15, **one), 'knight_mace': Knight('knight', 16, weapon=True, **one), 'knight': Knight('knight', 14, **one),
            'disc_blade': Disc('disc', 21, weapon=True, **one), 'disc_mace': Disc('disc', 22, weapon=True, **one), 'disc_claws': Disc('disc_claws', 23, **one)}
