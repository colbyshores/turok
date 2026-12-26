"""The teal robot of the German version (models 9-13 and 25); see robots.py for how a recipe reads."""
import numpy as np
import human as H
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


RECIPES = {'teal': teal, 'teal_gun': teal_gun}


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

    one = dict(frames=1, paints=1, lights=None)
    return {'teal_gun': Teal('teal_gun', 10, **one), 'teal': Teal('teal', 25, **one)}
