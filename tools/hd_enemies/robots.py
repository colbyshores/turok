"""The robots of the German version as recipes: which parts, where, of what. robot_mesh.py makes the parts, build_robot.py the look.

Numbers are in the coordinates of the original's nodes, read off its parts (build_robot.py measure <node> prints them): limbs run
along +y to the next joint; up is -y and the front -z in body, head and shins; a foot stands on -z and points to -y."""
import numpy as np
import human as H
import looks
from rom_actor import REFLECT

RIGHT = {H.LUPLEG: H.RUPLEG, H.LLOWLEG: H.RLOWLEG, H.LFOOT: H.RFOOT, H.LSHOULDER: H.RSHOULDER, H.LUPARM: H.RUPARM,
         H.LLOWARM: H.RLOWARM, H.LHAND: H.RHAND}
BOTH = (1, -1)
OPEN = (False, False)                           # a rod whose ends are inside something


def slat(w, h):
    """The section of a flat strip w wide and h high with a broad bevel; its feet are sunk in."""
    b = min(0.3 * w, 0.45)
    return [(-w / 2, -0.5), (-w / 2 + 0.12, h - 0.8 * b), (-w / 2 + b, h), (w / 2 - b, h), (w / 2 - 0.12, h - 0.8 * b), (w / 2, -0.5)]


def ridge(w, h):
    """A narrow rib: sides and a top."""
    return [(-w / 2, -0.4), (-w / 4, h), (w / 4, h), (w / 2, -0.4)]


def band(w, h):
    """A broad strap: sides that lean in, and a top."""
    return [(-w / 2, -0.4), (-w / 2 + 0.35, h), (w / 2 - 0.35, h), (w / 2, -0.4)]


def tube(r):
    """What shows of a round pipe that lies in the surface."""
    a = np.radians([200, 135, 90, 45, -20])
    return np.stack([np.cos(a), np.sin(a)], 1)[::-1] * r


def on(carrier, view, points, n, lift=0.0):
    """n points along a drawn line, on the carrier: (path, normals)"""
    q = np.asarray(points, float)
    d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))]
    t = np.linspace(0, d[-1], n)
    p, nn = carrier.view(view, np.stack([np.interp(t, d, q[:, k]) for k in (0, 1)], 1))
    return p + nn * lift, nn


def pipe(k, name, node, material, carrier, view, points, n, r=0.55, lift=0.25, closed=False):
    path, nn = on(carrier, view, points, n, lift)
    if closed:
        path, nn = path[:-1], nn[:-1]
    return k.sweep(name, node, material, path, tube(r), normals=nn, sheet=True, closed=closed, crease=75)


def rib(k, name, node, material, carrier, view, points, n, w=1.0, h=0.5, section=ridge, **kw):
    path, nn = on(carrier, view, points, n)
    return k.sweep(name, node, material, path, section(w, h), normals=nn, sheet=True, crease=44, **kw)


def hoop(k, name, node, material, carrier, y, n, w=1.0, h=0.4, section=ridge):
    """A rib all the way round."""
    p, nn = carrier.view('wrap', np.stack([-90 + np.arange(n) * 360.0 / n, np.full(n, y)], 1))
    return k.sweep(name, node, material, p, section(w, h), normals=nn, sheet=True, closed=True, crease=44)


def direction(p, q):
    d = np.asarray(q, float) - p
    return d / np.linalg.norm(d)


def hand(k, n, chrome='chrome'):
    """A closed machine hand: wrist, palm, four fingers of three links round the original's grip (an axis along z at x 4, y 7.5)
    and a thumb over them. The same on both sides, so every weapon part finds its grip."""
    if k.level:                                                             # the outline of the fist in two blocks
        k.block('palm', n, chrome, (2.3, 5.2, 0), (6.8, 10.4, 8.8), edges='none', taper=(1.0, 1.08), crease=100)
        k.lathe('fingers', n, chrome, (5.4, 7.4, -4.8), (0, 0, 1), [(0.0, 3.6), (9.2, 3.6)], k.pick(0, 6, 4), turn=20, crease=100)
        return
    k.lathe('wrist', n, 'dark', (0.1, -1.6, 0), (0.03, 1, 0), [(0, 2.2), (0.5, 2.7), (1.6, 2.7), (2.0, 2.2), (2.4, 2.8), (4.0, 2.8)], 9, ends=OPEN)
    k.block('palm', n, chrome, (0.5, 5.2, 0), (3.0, 6.4, 8.0), 0.7, taper=(0.95, 1.16), crease=50)
    for i, z in enumerate((3.75, 1.25, -1.25, -3.75)):
        l = (0.96, 1.04, 1.0, 0.88)[i]
        p = np.array([(0.7, 8.5, z), (3.9 * l + 0.5, 11.3, z), (7.6 * l + 0.3, 9.2, z), (6.6 * l + 0.2, 5.2, z)])
        for j, (w, t) in enumerate(((2.3, 2.4), (2.2, 2.1), (2.05, 1.85))):
            y = direction(p[j], p[j + 1])
            k.block(f'finger{j}', n, chrome, (p[j] + p[j + 1]) / 2, (t, np.linalg.norm(p[j + 1] - p[j]) + 0.7, w), 0.5, x=np.cross(y, (0, 0, 1)), y=y, taper=(0.88, 0.92), edges='long', crease=50)
    p = np.array([(0.9, 3.6, 3.9), (4.4, 4.0, 5.6), (7.9, 6.6, 4.7)])
    for j, w in enumerate((2.5, 2.1)):
        y = direction(p[j], p[j + 1])
        k.block(f'thumb{j}', n, chrome, (p[j] + p[j + 1]) / 2, (w, np.linalg.norm(p[j + 1] - p[j]) + 0.8, w), 0.5, x=np.cross(y, (0, 1, 0)), y=y, taper=(0.85, 0.85), edges='long', crease=50)


def grunt(k):
    """The foot soldier's robot: copper shells on a gunmetal body, chrome limbs, a ribbed helmet with a lit slot."""
    pc, close = k.level == 0, k.level <= 1

    # ---- the chest: front -z, up -y
    t = H.TORSO
    c = k.carrier('torso', t, 'y', -25.4, 1.3, soft=11, along=0.7, axis_at=[(-25, 0, 6.3), (-19, 0, 6.6), (-10, 0, 5.0), (-4, 0, 3.0), (1.3, 0, 4.0)])
    k.hull('chest', t, 'dark', c, k.pick([-25.0, -22.5, -18.5, -13, -8, -4, -0.6, 1.0], [-25, -19.5, -12.5, -5.5, 1.0], [-25, -18.5, -11, 0.9]),
           k.pick(20, 10, 8), out=k.pick(-0.4, 0.2, 0.8), scale=k.pick(0.6, 1))
    for s in BOTH:
        with k.side(s):
            if close:
                k.plate('pec', t, 'copper', c, '-z', [(3.3, -12.4), (5.6, -15.0), (10.2, -16.4), (13.9, -15.2), (15.0, -11.6), (13.4, -7.6), (10.2, -4.9), (6.4, -5.3), (3.3, -7.2)],
                        k.pick(18, 7), high=0.75, bevel=k.pick(0.4, 0.8), bulge=k.pick(1.0, 0.8), rows=k.pick(3, 1), soft=k.pick(1.6, 0), mid=(8.8, -10.2))
                k.plate('blade', t, 'copper', c, '+z', [(4.3, -14.6), (8.2, -16.6), (12.6, -16.2), (14.3, -11.4), (12.2, -6.4), (9.0, -3.4), (6.6, -4.2), (4.9, -8.4)], k.pick(16, 6),
                        high=0.7, bevel=k.pick(0.4, 0.8), bulge=k.pick(1.1, 0.8), rows=k.pick(3, 1), soft=k.pick(1.5, 0), mid=(9.0, -10.4))
            if pc:
                k.plate('collarplate', t, 'copper', c, '-z', [(4.9, -16.4), (11.9, -20.4), (14.4, -18.8), (14.6, -16.6), (10.4, -17.9)], 9, high=0.5, bevel=0.3, bulge=0.2, soft=0.6, rows=1)
                pipe(k, 'collarpipe', t, 'teal', c, '-z', [(0.0, -13.2), (1.6, -14.1), (6.2, -17.0), (12.9, -21.0)], 8, r=0.65, lift=0.35)
                pipe(k, 'lowpipe', t, 'teal', c, '-z', [(0.0, -5.4), (3.4, -4.8), (7.2, -3.6), (10.4, -2.7)], 6, r=0.55)
                for i, (x, y) in enumerate(((1.4, -3.4), (3.6, -2.8), (5.6, -2.0))):
                    rib(k, f'abrib{i}', t, 'teal', c, '-z', [(x, y), (x * 0.86, y + 1.8), (x * 0.66, 0.6)], 3, w=1.0, h=0.4)
                for i in range(5):                                           # under the arm: slats in a frame, and a panel below
                    y = -16.3 + 2.15 * i
                    rib(k, f'slat{i}', t, 'copper', c, '+x', [(1.0, y), (5.0, y + 0.1), (8.9, y)], 3, w=1.7, h=0.55)
                pipe(k, 'sideframe', t, 'teal', c, '+x', [(9.6, -18.0), (9.8, -12), (9.6, -6.6), (6.0, -5.9), (1.8, -5.7), (0.6, -7.2), (0.3, -12.5)], 11, r=0.55)
                k.plate('flank', t, 'copper', c, '+x', [(2.6, -4.6), (8.2, -5.2), (7.9, -2.4), (6.6, -0.6), (3.6, -0.4)], 8, high=0.35, bevel=0.25, soft=0.6, rows=1)
                # the back: two shells either side of a spine
                pipe(k, 'backpipe', t, 'teal', c, '+z', [(0.0, -19.7), (5.0, -19.2), (9.6, -18.4), (13.0, -17.6)], 6, r=0.65, lift=0.35)
                pipe(k, 'lowback', t, 'teal', c, '+z', [(1.6, -2.4), (4.4, -4.0), (7.6, -2.2)], 5, r=0.45)
                for i in range(5):
                    y = -16.4 + 2.35 * i
                    rib(k, f'backrib{i}', t, 'teal', c, '+z', [(1.0, y), (2.6, y + 0.5), (3.9 + 0.1 * i, y + 1.5)], 3, w=1.1, h=0.45)
    if pc:
        for i, y in enumerate((-24.0, -22.6, -21.2)):
            hoop(k, f'collar{i}', t, 'steel', c, y, 18, w=1.2, h=0.4)
        for i, (y, w) in enumerate(((-19.7, 9.2), (-18.3, 6.9), (-16.9, 4.6), (-15.5, 2.3))):
            rib(k, f'louvre{i}', t, 'steel', c, '-z', [(-w, y - 0.7), (-w * 0.5, y - 0.1), (0, y + 0.15), (w * 0.5, y - 0.1), (w, y - 0.7)], 7 if i < 2 else 5, w=1.25, h=0.55)
        for i in range(8):                                                   # the vertebrae, each over the next
            y = -18.0 + 2.3 * i
            p, nn = c.view('+z', [(0, y)])
            down = np.cross((1, 0, 0), nn[0])
            k.block('vertebra', t, 'teal', p[0] + nn[0] * 0.25, (2.9 - 0.12 * i, 2.5, 1.5), 0.6, y=down if down[1] > 0 else -down, taper=(0.72, 0.62))
        k.lathe('necksocket', t, 'dark', (-0.1, -24.4, 6.4), (0, -1, 0), [(0, 3.9), (0.9, 3.9), (1.25, 3.5), (1.25, 2.9), (0.4, 2.6)], 14, ends=OPEN)
    k.mark('bolt', t, c, '-z', [(x * s, y) for s in BOTH for x, y in ((13.2, -17.9), (6.6, -17.2), (12.9, -13.6), (6.0, -6.3))], 0.32, lift=0.9)
    k.mark('bolt', t, c, '+z', [(x * s, y) for s in BOTH for x, y in ((12.6, -14.6), (6.0, -14.4), (8.0, -5.0))], 0.32, lift=0.9)
    gem = [(-2.35, -11.6), (2.35, -11.6), (2.35, -7.2), (-2.35, -7.2)]
    if pc:
        k.plate('gemframe', t, 'teal', c, '-z', gem, 12, high=1.5, bevel=0.3, soft=0.7, rows=1, dish=0.7)
        k.plate('gem', t, 'gem', c, '-z', [(-1.55, -10.8), (1.55, -10.8), (1.55, -8.0), (-1.55, -8.0)], 8, high=1.15, bevel=0.35, bulge=0.25, soft=0.5, rows=1)
    elif close:
        k.plate('gemframe', t, 'teal', c, '-z', gem, 4, high=1.1, bevel=0.5, rows=1)

    # ---- the waist: a sprung column between two rams
    k.cable('waist', (H.ROOT, (0, -4.2, 4.7)), (t, (0, 1.6, 4.4)), 'chrome', k.pick(1.75, 2.0, 2.1), k.pick(17, 3, 2), k.pick(12, 5, 4), rings=k.pick(0.42, 0, 0), lead=k.pick(0.12, 0.05), crease=k.pick(42, 100))
    if pc:
        for s in BOTH:
            with k.side(s):
                a, b = (4.9, -5.4, 2.2), (4.3, 0.2, 3.4)
                k.cable('ramrod', (H.ROOT, a), (t, b), 'chrome', 0.62, 3, 7, lead=0.02, crease=60)
                k.lathe('ramfoot', H.ROOT, 'dark', a, (-0.05, -1, 0.1), [(-1.2, 1.25), (3.4, 1.25), (3.7, 1.0), (3.7, 0.6)], 8, ends=OPEN)

    # ---- the hips
    r = H.ROOT
    c = k.carrier('hips', r, 'y', -7.8, 4.9, sections=(0,), soft=5, along=0.2, grow=1.03)
    k.hull('hips', r, 'dark', c, k.pick([(-6.5, -4.0), (-6.6, -1.7), (-7.6, -1.2), (-7.7, -0.5), (-7.0, 0.1), -4, -1, 1.6, 4.2, 4.8], [-7.7, -3.0, 1.4, 4.8], [-7.7, -1.0, 4.8]), k.pick(18, 8, 7), out=k.pick(-0.3, 0.4, 0.5), scale=k.pick(0.6, 1))
    if close:
        for side, v in (('front', '-z'), ('back', '+z')):
            k.plate('cod' + side, r, 'copper', c, v, [(-3.6, -5.9), (0, -5.2), (3.6, -5.9), (4.2, -1.6), (3.0, 1.2), (0, 2.0), (-3.0, 1.2), (-4.2, -1.6)], k.pick(16, 5), high=0.7,
                    bevel=k.pick(0.35, 0.7), bulge=k.pick(0.8, 0.5), rows=k.pick(2, 1), soft=k.pick(1.0, 0), mid=(0, -2))
    if pc:
        for s in BOTH:
            with k.side(s):
                for i, (y, a) in enumerate(((-6.7, 60), (-5.0, 57), (-3.3, 54))):
                    rib(k, f'hiprib{i}', r, 'steel', c, 'wrap', [(-a, y + 0.9), (-a * 0.6, y + 0.2), (0, y), (a * 0.6, y + 0.2), (a, y + 0.9)], 8, w=1.35, h=0.6)
                k.plate('hipplate', r, 'copper', c, 'wrap', [(-36, -1.7), (38, -1.7), (46, 0.2), (30, 1.9), (-30, 1.9), (-42, 0.2)], 12, high=0.55, bevel=0.3, bulge=0.25, soft=0.5, rows=1)
                k.lathe('hipsocket', r, 'dark', k.pivot(H.LUPLEG, r) + [0, -0.6, 0], (0.1, 1, 0), [(0, 4.5), (2.2, 4.5), (2.7, 4.1), (2.7, 3.3), (1.8, 3.0)], 14, ends=OPEN)
        k.hull('lid', r, 'chrome', c, [(-7.35, -6.0), (-7.25, -4.2), (-6.95, -2.8), (-6.5, -1.9)], 18, ends=(True, False), crease=100)
        hoop(k, 'hiprim', r, 'steel', c, -7.1, 18, w=1.2, h=0.4)
        hoop(k, 'hiptrim', r, 'teal', c, 3.1, 18, w=1.4, h=0.45)
        k.lathe('waistseat', r, 'steel', (0, -3.4, 4.6), (0, -1, 0), [(2.0, 4.6), (3.9, 3.6), (4.4, 3.1), (4.4, 1.6)], 14, ends=OPEN)

    # ---- the neck: a ringed column that bends with the chest below and the head above
    n = H.NECK
    for name, other, y0, y1, r0, r1, turnover in (('necklow', t, 0.0, 8.4, 2.3, 2.75, (0.5, 6.0)), ('neckhigh', H.HEAD, 0.0, -7.6, 2.3, 2.0, (-3.0, -6.6))):
        rows, seg = k.pick(9, 2, 2), k.pick(12, 6, 4)
        y = np.linspace(y0, y1, rows)
        rad = np.linspace(r0, r1, rows) + (0.62 * (np.arange(rows) % 2) if pc else 0.2)
        w = np.clip((y - turnover[0]) / (turnover[1] - turnover[0]), 0, 1)
        th = np.arange(seg) * 2 * np.pi / seg
        rings = np.stack([np.stack([np.cos(th) * q, np.full(seg, h), np.sin(th) * q + 1.0], 1) for q, h in zip(rad, y)])
        k.rings(name, n, 'chrome', rings, ends=OPEN, flex=(other, np.repeat(w, seg)), crease=k.pick(42, 100))
    if pc:
        for s in BOTH:
            with k.side(s):
                k.cable('neckline', (t, (3.6, -24.2, 4.6)), (H.HEAD, (3.1, 4.6, -1.0)), 'rubber', 0.5, 7, 6, sag=(1.0, 0, -0.4), lead=0.05, crease=70)

    # ---- the helmet
    n = H.HEAD
    c = k.carrier('helmet', n, 'y', -11.7, 8.7, soft=11, along=0.6, axis_at=[(-12, 0, -0.4), (-8, 0, -0.4), (4, 0, -1.2), (6, 0, -4.4), (9, 0, -6.6)])
    k.hull('helmet', n, 'steel', c, k.pick([-11.6, -11.0, -9.6, -7, -4, -1, 2, 4.2, 6.2, 8.2, 8.6], [-11.6, -10.2, -6.5, -1, 3.4, 8.6], [-11.6, -9, -1, 4, 8.5]),
           k.pick(20, 9, 7), out=k.pick(-0.1, 0.35, 0.45))
    for s in BOTH:                                                           # plate joints of the helmet
        with k.side(s):
            k.mark('seam', n, c, '+x', [(1.8, -0.2), (6.4, -0.6)], 0.10, lift=0.1)
            k.mark('seam', n, c, '+x', [(-5.7, 1.0), (-4.6, 1.4), (-4.4, 4.9)], 0.10)
            k.mark('bolt', n, c, '+x', [(-1.2, -4.9), (-4.4, -3.6), (-1.2, 3.6)], 0.24)
    k.mark('seam', n, c, '-z', [(-2.2, 5.4), (0, 5.7), (2.2, 5.4)], 0.10, lift=0.8)
    k.mark('seam', n, c, '-z', [(-2.0, 6.9), (0, 7.2), (2.0, 6.9)], 0.10, lift=0.8)
    slot = [(-5.1, -0.9), (0, -0.4), (5.1, -0.9), (5.3, 2.4), (4.6, 3.1), (0, 3.6), (-4.6, 3.1), (-5.3, 2.4)]
    glow = [(-4.2, 0.0), (0, 0.45), (4.2, 0.0), (4.3, 1.9), (0, 2.45), (-4.3, 1.9)]
    if pc:
        path, nn = on(c, '-z', slot + slot[:1], 21, 0.1)
        k.sweep('slotframe', n, 'steel', path[:-1], [(0.55, -0.6), (0.5, 1.0), (0.2, 1.25), (-0.3, 1.25), (-0.6, 0.7), (-0.55, -0.4)], normals=nn[:-1], closed=True, sheet=True, crease=30)
        k.plate('slotfloor', n, 'dark', c, '-z', [(x * 0.97, y) for x, y in slot], 12, high=0.12, bevel=0.05, rows=1)
        k.plate('visor', n, 'visor', c, '-z', glow, 14, high=0.8, bevel=0.2, crease=85, bulge=0.1, soft=0.5, rows=2)
        for i in range(4):                                                   # the ribs of the brow, bent up to the crest
            y, w = -2.5 - 2.1 * i, 4.5 - 0.4 * i
            rib(k, f'browrib{i}', n, 'steel', c, '-z', [(-w, y + 1.0), (-w * 0.55, y + 0.15), (0, y - 0.85), (w * 0.55, y + 0.15), (w, y + 1.0)], 9, w=1.4, h=0.62, section=slat, taper=1.2)
        k.plate('noseguard', n, 'steel', c, '-z', [(-1.9, 4.0), (0, 4.3), (1.9, 4.0), (2.5, 5.9), (1.8, 7.8), (-1.8, 7.8), (-2.5, 5.9)], 12, high=0.6, bevel=0.35, bulge=0.3, soft=0.5, rows=2)
        half = [(0.8, y) for y in (4.7, 2.4, 0, -2.4, -4.8, -7, -8.8, -10.2)]
        a, na = c.view('+x', half)
        m = np.array([-1.0, 1, 1])
        k.sweep('crown', n, 'dark', np.concatenate([a, [[0, -12.0, 0.8]], a[::-1] * m]), ridge(1.3, 0.45), normals=np.concatenate([na, [[0, -1.0, 0]], na[::-1] * m]), sheet=True, crease=30)
        for s in BOTH:
            with k.side(s):
                k.plate('cheek', n, 'steel', c, '+x', [(-5.3, -4.6), (-0.3, -6.2), (-0.3, 4.6), (-3.4, 6.4), (-5.6, 4.6), (-6.2, 0.6)], 12, high=0.42, bevel=0.28, bulge=0.15, soft=0.7, rows=1)
                for i in range(3):
                    rib(k, f'gill{i}', n, 'dark', c, '+x', [(-3.8, 0.0 + 1.9 * i), (-0.9, -0.2 + 1.9 * i)], 2, w=0.9, h=0.62)
                k.plate('temple', n, 'steel', c, '+x', [(-3.9, -7.3), (-0.3, -8.4), (-0.3, -7.0), (-4.6, -5.4)], 6, high=0.4, bevel=0.2, rows=1)
        for i in range(4):
            y = -8.3 + 2.3 * i
            rib(k, f'backring{i}', n, 'steel', c, 'wrap', [(18, y), (50, y - 0.1), (90, y - 0.3), (130, y - 0.1), (162, y)], 9, w=1.6, h=0.45, taper=2.2)
        k.plate('nape', n, 'steel', c, '+z', [(-4.6, 0.6), (4.6, 0.6), (3.6, 3.9), (0, 4.6), (-3.6, 3.9)], 10, high=0.4, bevel=0.25, soft=0.6, rows=1, bulge=0.2)
    else:
        k.plate('visor', n, 'visor', c, '-z', [(-5.2, -0.6), (0, -0.2), (5.2, -0.6), (4.8, 2.9), (0, 3.4), (-4.8, 2.9)], 6, high=0.5, bevel=0.4, rows=1)

    for s in BOTH:
        with k.side(s):
            arm(k)
            leg(k)


def arm(k):
    pc, close = k.level == 0, k.level <= 1
    # the shoulder: a chrome shell in three layers over a ball
    n = H.LSHOULDER
    c = k.carrier('shoulder', n, 'x', -5.6, 9.8, soft=14, along=0.8)
    k.hull('shoulder', n, 'chrome', c, k.pick([(-5.4, -0.6), (-4.9, 0), (-1.0, 0.15), (-0.6, -0.5), (-0.1, 0.15), (3.8, 0.2), (4.2, -0.45), (4.7, 0.15), (8.8, 0), (9.7, -0.7)],
                                              [-5.4, 3.0, 9.4], [-5.2, 3.2, 9.4]), k.pick(14, 7, 5), crease=k.pick(40, 100), out=k.pick(0, 0.4, 0.9))
    u = H.LUPARM
    if pc:
        k.lathe('shouldercap', n, 'dark', (6.0, 2.2, 0), (1, 0, 0), [(0, 3.3), (3.6, 3.3), (4.1, 2.9), (4.1, 2.0), (3.6, 1.8)], 14, ends=OPEN)
        k.lathe('stud', n, 'chrome', (9.0, 2.2, 0), (1, 0, 0), [(0, 1.9), (0.7, 1.9), (1.3, 1.2)], 10, ends=(False, True), crease=50)
        k.ball('armball', u, 'dark', (-1.4, 0.2, -0.2), 3.0, 9, 5)
    # the upper arm: a ram, its thin twin, and a hose
    e = k.pivot(H.LLOWARM, u)
    a, b = np.array((-1.7, 0.0, -0.1)), e + (-0.6, -0.4, 0.9)
    d = b - a
    long = np.linalg.norm(d)
    if pc:
        k.lathe('ram', u, 'chrome', a, d, [(1.8, 2.0), (9.6, 2.0), (10.0, 1.2)], 12, ends=OPEN)
        for i, (x, w) in enumerate(((2.6, 1.0), (9.0, 1.4))):
            k.lathe(f'ramring{i}', u, 'dark', a + d / long * x, d, [(0, 1.9), (0.1, 2.4), (w - 0.1, 2.4), (w, 1.9)], 12, ends=OPEN, crease=40)
        k.lathe('ramshaft', u, 'chrome', a, d, [(9.5, 1.35), (long - 1.0, 1.35)], 10, ends=OPEN)
        o = np.array((1.1, 0, 2.0))
        k.lathe('twin', u, 'dark', a + o, d, [(2.6, 0.95), (11.0, 0.95), (11.2, 0.4)], 7, ends=(True, False))
        k.lathe('twinshaft', u, 'chrome', a + o, d, [(11, 0.5), (long - 1.4, 0.5)], 6, ends=OPEN)
        k.block('armclamp', u, 'steel', a + d / long * 6 + o * 0.5, (2.0, 1.4, 4.4), 0.4, x=np.cross(d, o), y=d, edges='long')
        k.block('fork', u, 'steel', b + (0.0, -1.7, -0.3), (5.2, 2.6, 3.4), 0.4, y=d)
    else:
        k.lathe('ram', u, 'steel', a, d, [(-1.0, 2.3), (long, 2.0)], k.pick(0, 6, 4), ends=OPEN, crease=100)
    # the forearm: a copper gauntlet with its piping, hinged at the elbow
    n = H.LLOWARM
    c = k.carrier('gauntlet', n, 'y', -1.6, 20.9, soft=13, along=0.8)
    k.hull('gauntlet', n, 'dark', c, k.pick([(-1.5, -0.8), (-0.6, 0), 4, 8.5, 13, (20.2, 0), (20.8, -0.5)], [-1.5, 3.5, 9.3, 20.8], [-1.5, 8.5, 20.8]), k.pick(14, 7, 5), out=k.pick(-0.4, 0.45, 0.8), scale=k.pick(0.6, 1))
    if pc:
        k.lathe('elbow', n, 'dark', (-3.3, 0, 0), (1, 0, 0), [(0, 2.0), (0.2, 2.7), (1.2, 2.7), (1.4, 2.3), (5.2, 2.3), (5.4, 2.7), (6.4, 2.7), (6.6, 2.0)], 10, ends=OPEN)
        for x, w in ((-3.3, -1), (3.3, 1)):
            k.lathe('elbowpin', n, 'chrome', (x, 0, 0), (w, 0, 0), [(-0.1, 2.05), (0.2, 2.05), (0.6, 1.5)], 10, ends=(False, True))
        k.cable('armhose', (u, (-3.0, 12.0, 1.4)), (n, (-1.4, 6.0, 4.6)), 'rubber', 0.6, 9, 6, sag=(-0.6, 0, 2.2), lead=0.15, crease=70)
        k.plate('bracer', n, 'copper', c, '-z', [(0.6, 4.4), (4.2, 6.4), (5.7, 9.6), (4.9, 14.4), (4.1, 18.9), (1.9, 19.8), (-0.3, 18.8), (-2.2, 14.2), (-4.1, 9.6), (-3.2, 6.4)], 18,
                high=0.6, bevel=0.35, bulge=0.7, soft=1.0, rows=3, mid=(1.2, 12.0))
        pipe(k, 'bracerpipe', n, 'teal', c, '-z', [(-5.0, 8.2), (-3.2, 4.4), (0.4, 1.3), (4.2, 4.4), (6.4, 8.4)], 9, r=0.6, lift=0.3)
        loop = [(0.4, 0.7), (3.6, 2.4), (5.2, 7.6), (3.4, 13.0), (1.5, 16.6), (-0.9, 13.0), (-3.4, 7.6), (-2.4, 2.4)]
        pipe(k, 'armloop', n, 'teal', c, '+z', loop + loop[:1], 19, r=0.62, lift=0.0, closed=True)
        k.plate('elbowplate', n, 'copper', c, '+z', [(0.4, 1.0), (3.6, 3.2), (4.5, 7.2), (2.6, 9.6), (0.9, 10.8), (-0.8, 9.6), (-2.6, 7.2), (-2.0, 3.2)], 12, high=0.5, bevel=0.3, bulge=0.5, soft=0.8, rows=2)
        k.lathe('cuff', n, 'steel', k.pivot(H.LHAND, n) + [0, -2.6, 0], (0, 1, 0), [(0, 2.6), (0.3, 3.3), (1.5, 3.3), (1.8, 2.9), (1.8, 2.0)], 12, ends=OPEN)
    k.mark('seam', n, c, '-z', [(-3.6, 9.4), (1.0, 8.2), (5.4, 9.4)], 0.11, lift=1.0)
    k.mark('bolt', n, c, '-z', [(-0.9, 16.6), (3.6, 17.2), (-2.6, 8.2), (4.3, 8.0)], 0.28, lift=0.8)
    hand(k, H.LHAND)


def leg(k):
    pc, close = k.level == 0, k.level <= 1
    # the thigh: four chrome tubes in clamps round a dark core, from the hip ball to the knee's fork
    n = H.LUPLEG
    knee = k.pivot(H.LLOWLEG, n)
    if pc:
        k.ball('hipball', n, 'chrome', (0, 0.2, 0), 3.7, 10, 5)
        for name, x0, z0, x1, z1, r0, r1 in (('front', 0.5, -1.9, 0.5, -1.3, 1.75, 1.55), ('back', 0.4, 2.1, 0.5, 2.6, 1.55, 1.4), ('out', 2.1, 0.2, 2.2, 0.7, 1.0, 0.9), ('in', -1.2, 0.2, -1.2, 0.7, 1.0, 0.9)):
            a, b = np.array((x0, 1.5, z0)), np.array((x1, 33.4, z1))
            d = b - a
            k.lathe('tube' + name, n, 'chrome', a, d, [(0, r0 * 0.8), (2, r0), (17, r0 * 1.12), (np.linalg.norm(d), r1)], 10 if r0 > 1.2 else 6, crease=70, ends=OPEN)
        for i, (y, x, z, h) in enumerate(((5.4, 5.9, 8.0, 2.2), (18.6, 6.2, 8.6, 3.0), (29.8, 5.7, 7.9, 2.2))):
            k.block('clamp', n, 'dark', (0.5, y, 0.25 + 0.01 * y), (x, h, z), 0.7)
        k.block('kneefork', n, 'steel', knee + (0.4, -1.9, 0.2), (5.4, 4.2, 6.6), 0.7)
    else:
        k.lathe('thigh', n, 'steel', (0.5, -2.5, 0.2), (0, 1, 0), [(0, k.pick(0, 2.6, 3.2)), (13, k.pick(0, 4.0, 4.8)), (38.5, k.pick(0, 3.3, 4.2))], k.pick(0, 6, 4), squash=(0.72, 1.08), turn=k.pick(0, 0, 45), ends=OPEN, crease=100)
    # the shin: kneecaps, then a boot leg of bands with a panel down the front
    n = H.LLOWLEG
    c = k.carrier('shin', n, 'y', -5.6, 29.6, soft=12, along=0.7)
    k.hull('shin', n, 'dark', c, k.pick([(-3.6, -0.6), (-2.8, 0), 2, 7.5, 16, (29.0, 0), (29.5, -0.7)], [-4.4, 1.5, 6.5, 12, 29.5], [-4.2, 3.5, 11, 29.5]), k.pick(16, 8, 6), out=k.pick(-0.4, 0.5, 0.9), scale=k.pick(0.5, 1))
    if pc:
        k.lathe('knee', n, 'dark', (-4.0, 0, 0.6), (1, 0, 0), [(0, 2.3), (0.25, 3.2), (1.6, 3.2), (1.9, 2.8), (7.1, 2.8), (7.4, 3.2), (8.75, 3.2), (9.0, 2.3)], 12, ends=OPEN)
        for x, w in ((-4.0, -1), (5.0, 1)):
            k.lathe('kneepin', n, 'chrome', (x, 0, 0.6), (w, 0, 0), [(-0.1, 2.4), (0.3, 2.4), (0.8, 1.7)], 12, ends=(False, True))
        for x in (-1.6, 2.6):
            k.cable(f'kneehose{int(x > 0)}', (H.LUPLEG, (0.4 + 0.5 * np.sign(x), 29.0, 3.4)), (n, (x, 7.5, 7.0)), 'rubber', 0.62, 9, 6, sag=(0, 0, 2.4), lead=0.15, crease=70)
    if close:
        for name, pts, mid in (('capout', [(1.2, -0.6), (4.4, -1.2), (6.9, 1.4), (7.0, 5.0), (4.6, 7.8), (1.9, 6.9), (0.9, 3.2)], (4.1, 3.0)),
                               ('capin', [(-0.2, -0.6), (-3.3, -1.2), (-5.8, 1.4), (-5.9, 5.0), (-3.6, 7.8), (-0.9, 6.9), (0.0, 3.2)], (-3.0, 3.0))):
            k.plate(name, n, 'copper', c, '-z', pts, k.pick(14, 5), high=0.7, bevel=k.pick(0.4, 0.8), bulge=k.pick(1.5, 1.1), rows=k.pick(3, 1), soft=k.pick(1.2, 0), mid=mid, deep=k.pick(1.8, 1.4))
    if pc:
        k.block('patella', n, 'steel', (0.5, -2.2, -0.9), (4.6, 3.4, 5.0), 1.0)
        rib(k, 'kneering', n, 'copper', c, 'wrap', [(-8, 1.6), (30, 1.2), (90, 0.6), (150, 1.2), (188, 1.6)], 9, w=3.4, h=0.5, section=band)
        rib(k, 'calftop', n, 'copper', c, 'wrap', [(-22, 6.0), (30, 5.6), (90, 5.2), (150, 5.6), (202, 6.0)], 10, w=3.6, h=0.5, section=band)
        for i, (y, w, m, h) in enumerate(((9.8, 2.2, 'slate', 0.55), (13.0, 2.2, 'copper', 0.4), (17.7, 4.2, 'slate', 0.6), (23.6, 5.2, 'copper', 0.45), (28.2, 1.7, 'slate', 0.75))):
            rib(k, f'band{i}', n, m, c, 'wrap', [(-47, y), (30, y), (90, y), (150, y), (227, y)], 11, w=w, h=h, section=band)
        k.plate('shinpanel', n, 'slate', c, '-z', [(-2.6, 10.2), (3.5, 10.2), (4.0, 27.9), (-3.0, 27.9)], 8, high=0.75, bevel=0.35, soft=0.6, rows=1)
        k.plate('window', n, 'steel', c, '-z', [(-1.6, 16.4), (2.5, 16.4), (2.6, 22.6), (-1.7, 22.6)], 8, high=1.15, bevel=0.3, soft=0.5, rows=1, dish=0.35)
        for s in BOTH:
            pipe(k, f'shinpipe{s}', n, 'teal', c, '-z', [(0.45 + s * 3.7, 9.2), (0.45 + s * 4.0, 18), (0.5 + s * 4.3, 28.6)], 5, r=0.55)
        for i, y in enumerate((12.4, 25.4)):
            k.plate('shinbar', n, 'dark', c, '-z', [(-1.7, y - 0.6), (2.6, y - 0.6), (2.6, y + 0.6), (-1.7, y + 0.6)], 4, high=1.05, bevel=0.25, rows=1)
    k.mark('bolt', n, c, 'wrap', [(a, y) for a in (-40, 20, 90, 160, 220) for y in (17.7, 23.6)], 0.34)
    k.mark('seam', n, c, 'wrap', [(90, 15.8), (90, 26.0)], 0.12)
    k.mark('bolt', n, c, '-z', [(-2.1, 11.1), (3.0, 11.1), (-2.4, 27.0), (3.4, 27.0)], 0.28, lift=0.75)
    # the ankle and the boot
    f = H.LFOOT
    c = k.carrier('boot', f, 'z', -12.9, 5.6, soft=11, along=0.45)
    if pc:
        k.cable('ankle', (n, (0.4, 26.0, 6.4)), (f, (0.7, -0.6, -1.6)), 'rubber', 3.9, 9, 10, rings=0.1, lead=0.2, crease=60, scale=0.5)
        lames = []
        for z in (1.6, -1.4, -4.4, -7.4):                                    # overlapping lames, cut out of one skin
            lames += [(z, -0.5), (z - 0.35, 0.05), (z - 2.7, 0.45)]
        k.hull('boot', f, 'slate', c, lames + [(-10.4, -0.5)], 22, crease=30, ends=(True, False))
        k.hull('sole', f, 'rubber', c, [(-10.3, 0.0), (-10.7, 0.5), (-12.5, 0.5), (-12.9, 0.1)], 22, crease=30, ends=(False, True), scale=0.6)
        for s in BOTH:
            p, nn = c.view(('-x', '', '+x')[s + 1], [(0.6, -5.6)])
            k.lathe(f'anklebolt{s}', f, 'chrome', p[0] - nn[0] * 0.3, nn[0], [(0, 1.7), (1.0, 1.7), (1.4, 1.3)], 10, ends=(False, True))
    else:
        k.hull('boot', f, 'slate', c, k.pick([], [4.0, -2.5, -8.6, -12.8], [4.0, -8.2, -12.8]), k.pick(0, 8, 6), out=k.pick(0, 0.35, 0.8))


class Robot(looks.Look):
    """One robot in one choice of the human's parts. Its object number is the human's + 0x4000 (turok_german.h
    TUROK_GERMAN_LOOK); the whole robot is drawn with one texture frame, which picks the paint and the light in the slot."""
    object = 476 + 0x4000
    groups, metal = 3, 2
    CHROME = 735
    levels = {'pc': (17000, None), 'close': (1200, None), 'mid': (600, 'close')}
    texture_size = {'pc': (1024, 512), 'close': (256, 128)}
    # what each material's colours are taken from: texture sets, and whether the texels that differ between the two paints or the rest
    PALETTE = {'copper': ((734, 736, 737, 738, 739, 740), True), 'metal': ((734, 736, 737, 738, 739, 740), False), 'head': ((741, 742), False)}

    def __init__(self, recipe, model, frames, weapon=False, paints=2, lights=(742, 9)):
        """model: the human's model number this body is; frames: how many texture frames the game picks from;
        weapon: the part of `model` has its weapon in the hand's section, so the
        weapon's triangles are the look's too."""
        self.recipe, self.model, self.weapon, self.paints, self.lights = recipe, model, weapon, paints, lights
        self.model_of = lambda n: model
        self.skins = {f'{g}{f}': (lambda n, f=f: f) for g in ('body', 'head') for f in range(frames)}

    def picture(self, skin):
        """The file a skin is in: frames that look the same share it."""
        f = int(skin[4:])
        return f'body{f % self.paints}' if skin.startswith('body') else f'head{f % self.lights[1]}'

    def frames(self, texset):
        """How many frames change what this texture set looks like (1: the pack need not ask for one)."""
        return range(self.paints if texset in self.PALETTE['copper'][0] else self.lights[1] if texset == self.lights[0] else 1)

    def bind(self, actor):
        return looks.Human.bind(self, actor)

    def part(self, actor, node):
        return actor.part(node, self.model)

    def is_body(self, node, s):
        return node != H.RHAND or s.texset == self.CHROME and bool(s.flags & REFLECT)

    def any_part(self, part):
        part = list(part)
        if not self.weapon:
            part[H.RHAND] = 0xFF
        return part

    def group(self, node):
        return int(node == H.HEAD)

    def representatives(self, group):
        return (H.TORSO, H.ROOT) if group == 0 else (H.HEAD,) if group == 1 else (H.LUPLEG, H.ROOT, H.TORSO)


RECIPES = {'grunt': grunt}
# The pack finds the first look that fits: the two weapons that share the hand's section come before the look of all the others.
LOOKS = {'robot_blade': Robot('grunt', 1, 12, weapon=True), 'robot_mace': Robot('grunt', 3, 12, weapon=True), 'robot': Robot('grunt', 0, 12)}
