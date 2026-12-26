#!/usr/bin/env python3
"""Sheets and checks of a built robot against the original, on the CPU. check_robot.py <look> [out dir] [checks|sheets]
Rows: the original, then the levels. turn.png all round, poses.png through the animations, closeup.png head, chest, back, bent knee
and elbow, poses_<level>.png every animation. The checks run over every animation and land in check.json."""
import json, os, sys
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rom_actor, robots, soft_raster
import robots_b                                                              # noqa: F401 (adds its looks)
from rom_actor import NO_TEXTURE, REFLECT, TRANSPARENT
from robot_mesh import unit

DATA = os.environ.get('HD_ENEMIES_DATA', os.path.expanduser('~/.cache/turok_models'))
SUN, FILL = unit(np.array([-0.35, -0.75, 0.65])), unit(np.array([0.8, 0.3, 0.2]))
_pictures = {}


def picture(path):
    if path not in _pictures:
        _pictures[path] = np.asarray(Image.open(path).convert('RGB'), float)
    return _pictures[path]


class Soup:
    """Triangles to draw: positions, normals and texture coordinates per corner, and one picture (or colour) for each lot."""

    def __init__(self):
        self.lots = []

    def add(self, p, n, uv, what, mirror=False):
        self.lots.append((p, n, uv, what, mirror))


def original(actor, look, pose, frame, gear_only=False):
    s = Soup()
    for n in range(len(actor.nodes)):
        r, t = pose[n][:3, :3], pose[n][3, :3]
        for x in look.part(actor, n):
            if not len(x.tris) or x.flags & TRANSPARENT or gear_only and look.is_body(n, x):
                continue
            if x.texset == NO_TEXTURE:
                what = x.color[:3].astype(float)
            else:
                count = len(look.frames(x.texset))
                what = picture(f'{DATA}/robots/tex_n64_{x.texset:04d}_{frame % count:02d}.png')
            s.add(x.pos[x.tris] @ r + t, x.normal[x.tris] / 127.0 @ r, x.uv[x.tris] / 16384.0, what, bool(x.flags & REFLECT))
    return s


class Built:
    def __init__(self, name, level):
        self.dir, self.level, self.look = f'{DATA}/build/{name}', level, robots.LOOKS[name]
        z = np.load(f'{self.dir}/{level}.npz')
        self.v, self.f, self.n, self.a, self.b, self.w, self.group, self.uv = (z[k] for k in ('v', 'f', 'n', 'a', 'b', 'w', 'group', 'uv'))
        self.texture, self.own = str(z['texture']), len(z['part'])             # the triangles after these are the original's weapon
        self.bind = np.linalg.inv(np.load(f'{self.dir}/bind.npz')['pose'])

    def posed(self, pose):
        m = np.array([self.bind[n] @ pose[n] for n in range(len(pose))])
        w = self.w[:, None, None]
        k = m[self.a] * (1 - w) + m[self.b] * w
        return np.einsum('vi,vij->vj', np.c_[self.v, np.ones(len(self.v))], k)[:, :3], unit(np.einsum('vi,vij->vj', self.n, k[:, :3, :3]))

    def soup(self, pose, frame):
        p, n = self.posed(pose)
        s = Soup()
        for g, kind in enumerate(self.look.painted):
            m = self.group == g
            s.add(p[self.f[m]], n[self.f[m]], self.uv[m], picture(f'{self.dir}/{self.texture}_{self.look.picture(f"{kind}{frame}")}.png'))
        for slot, texset in self.look.mirrors.values():
            m = self.group == slot
            s.add(p[self.f[m]], n[self.f[m]], np.zeros((int(m.sum()), 3, 2)), picture(f'{DATA}/robots/tex_n64_{texset:04d}_{frame % len(self.look.frames(texset)):02d}.png'), True)
        return s


def sample(px, uv):
    """Bilinear, wrapped."""
    h, w = px.shape[:2]
    x, y = uv[:, 0] * w - 0.5, uv[:, 1] * h - 0.5
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    a, b = (x - i)[:, None], (y - j)[:, None]
    g = lambda dj, di: px[(j + dj) % h, (i + di) % w]
    return (g(0, 0) * (1 - a) + g(0, 1) * a) * (1 - b) + (g(1, 0) * (1 - a) + g(1, 1) * a) * b


def view(turn, tilt=0.0):
    """Rows right, down, into the picture, for a figure whose up is +z and whose front is -y."""
    c, s, ct, st = np.cos(turn), np.sin(turn), np.cos(tilt), np.sin(tilt)
    return np.array([[1, 0, 0], [0, ct, -st], [0, st, ct]]) @ np.array([[c, s, 0], [0, 0, -1], [-s, c, 0]])


def draw(soups, r, px, middle, span, over=3, back=(62, 64, 68)):
    """The picture, px a side, span units across; faces turned away are not drawn, as in the game."""
    s = px * over
    lots = [l for soup in soups for l in soup.lots if len(l[0])]
    p = np.concatenate([l[0] for l in lots])
    n = np.concatenate([l[1] for l in lots])
    uv = np.concatenate([l[2] for l in lots])
    lot = np.repeat(np.arange(len(lots)), [len(l[0]) for l in lots])
    q = ((p - middle) @ r.T) * (s / span)
    q[..., :2] += s / 2
    e = q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]
    k = e[0][:, 0] * e[1][:, 1] - e[0][:, 1] * e[1][:, 0] < 0
    q, n, uv, lot = q[k], n[k], uv[k], lot[k]
    i, b, _ = soft_raster.raster(q, s, s)
    m = i >= 0
    t, w = i[m], b[m]
    nn = unit(np.einsum('pk,pkc->pc', w, n[t]))
    at = np.einsum('pk,pkc->pc', w, uv[t])
    eye = nn @ r.T
    c = np.zeros((len(t), 3))
    for j, (_, _, _, what, mirror) in enumerate(lots):
        h = lot[t] == j
        if h.any():
            c[h] = what if what.ndim == 1 else sample(what, eye[h, :2] * 0.49 + 0.5 if mirror else at[h])
    to = lambda d: np.array([d[0], -d[2], d[1]])                              # the lamps stand with the camera
    shade = 0.58 + 0.62 * np.clip(eye @ to(SUN), 0, 1) + 0.18 * np.clip(eye @ to(FILL), 0, 1)
    img = np.empty((s, s, 3))
    img[:] = back
    img[m] = np.clip(c * shade[:, None], 0, 255)
    return Image.fromarray(img.astype(np.uint8)).resize((px, px), Image.BOX)


def sheet(path, rows, columns, px, title=20):
    """rows: [(label, [picture maker per column])]"""
    im = Image.new('RGB', (px * len(columns), (px + title) * len(rows)), (24, 24, 26))
    d = ImageDraw.Draw(im)
    for y, (label, cells) in enumerate(rows):
        for x, make in enumerate(cells):
            im.paste(make(), (x * px, y * (px + title) + title))
            d.text((x * px + 6, y * (px + title) + 4), f'{label}   {columns[x]}', fill=(235, 220, 120))
    im.save(path)
    print(path, flush=True)


def ends(soup):
    p = np.concatenate([l[0] for l in soup.lots]).reshape(-1, 3)
    return p.min(0), p.max(0)


def deepest(actor, bind, node):
    """(animation, frame) in which a joint is bent farthest from the bind pose, left or right."""
    rest = (bind[node] @ np.linalg.inv(bind[actor.parent[node]]))[:3, :3]
    best = (0, 0, 0)
    for i, a in enumerate(actor.anims):
        if a.type < 30:
            for k in range(a.frames):
                c = (np.trace(rom_actor.quat_matrix(a.rot[node][k]) @ rest.T) - 1) / 2
                best = max(best, (float(np.degrees(np.arccos(np.clip(c, -1, 1)))), i, k))
    return best


def sheets(name, out):
    look = robots.LOOKS[name]
    actor = rom_actor.Actor(f'{DATA}/rom/obj_{look.object:04d}.bin')
    models = [Built(name, l) for l in look.levels]
    bind = look.bind(actor)
    labels = ['original'] + [{'pc': 'new, PC', 'close': 'new, 3DS close', 'mid': 'new, 3DS mid'}[m.level] for m in models]

    def rows(cells, px, pick=None):
        """cells: (label, pose, frame, turn, tilt, node or None, offset, span)"""
        out_ = []
        for l, m in zip(labels, [None] + models):
            if pick and l not in pick:
                continue
            make = []
            for _, pose, frame, turn, tilt, node, offset, span in cells:
                def one(m=m, pose=pose, frame=frame, turn=turn, tilt=tilt, node=node, offset=offset, span=span):
                    old = original(actor, look, pose, frame)
                    soup = [old] if m is None else [m.soup(pose, frame), original(actor, look, pose, frame, True)]
                    if node is None:
                        lo, hi = ends(old)
                        middle, wide = (lo + hi) / 2, span or 1.08 * max((hi - lo)[2], np.linalg.norm((hi - lo)[:2]) * 0.8)
                    else:
                        middle, wide = pose[node][3, :3] + offset, span
                    return draw(soup, view(turn, tilt), px, middle, wide)
                make.append(one)
            out_.append((l, make))
        return out_, [c[0] for c in cells]

    idle = next(a for a in actor.anims if a.type == 0)
    stand = actor.pose(idle, 0)
    turn = [(t, bind, f, a, 0.0, None, 0, 0) for t, f, a in (('front', 0, 0.2), ('side', 0, 1.75), ('back', 0, 3.4), ('front, second paint' if look.paints > 1 else 'quarter', 5 % look.pictured, 0.75))]
    sheet(f'{out}/turn.png', *rows(turn, 620), 620)
    cells = []
    for t, kind, share in (('walk', 1, 0.2), ('run', 2, 0.5), ('shoot', 8, 0.4), ('swing', 11, 0.45), ('hit', 32, 0.4), ('death', 34, 0.45), ('violent death', 35, 0.5), ('jump', 12, 0.4), ('roll', 15, 0.4)):
        a = next((a for a in actor.anims if a.type == kind), None)
        if a:
            cells.append((t, actor.pose(a, int(a.frames * share)), 0, 0.7, 0.1, None, 0, 0))
    sheet(f'{out}/poses.png', *rows(cells[:7], 460), 460)
    at = look.spots                                                          # the nodes of the pictures
    knee, elbow = deepest(actor, bind, at['shin']), deepest(actor, bind, at['forearm'])
    kp, ep = actor.pose(actor.anims[knee[1]], knee[2]), actor.pose(actor.anims[elbow[1]], elbow[2])
    near = [('head', bind, 0, 0.55, 0.05, at['head'], (0, 0, 0.5), look.near), ('head, side', bind, 3 % look.pictured, 1.8, 0.05, at['head'], (0, 0, 0), look.near),
            ('chest', stand, 0, 0.35, 0.05, at['torso'], (0, 0, 10), look.near * 1.56), ('back', bind, 0, 3.6, 0.1, at['torso'], (0, 0, 10), look.near * 1.56),
            (f'knee, {knee[0]:.0f} degrees', kp, 0, 1.6, 0.1, at['shin'], (0, 0, -3), 48), (f'elbow, {elbow[0]:.0f} degrees', ep, 0, 0.9, 0.1, at['forearm'], (0, 0, 0), 44),
            ('hand', stand, 0, 0.9, 0.0, at['hand'], (0, 0, -2), 26), ('hips', stand, 0, 0.4, 0.1, at['hips'], (0, 0, 0), 36), ('boot', stand, 0, 0.7, 0.2, at['boot'], (0, 0, 2), 44)]
    sheet(f'{out}/closeup.png', *rows(near[:4], 700, labels[:3]), 700)
    sheet(f'{out}/closeup_joints.png', *rows(near[4:], 600, labels[:3]), 600)
    for l in ('pc', 'close'):
        i = list(look.levels).index(l) + 1
        every = [a for a in actor.anims if a.frames > 4]
        for part in range(2):
            some = every[part::2][:27]
            c = [(f'animation {a.type}', actor.pose(a, a.frames // 2), k % look.pictured, 0.6, 0.0, None, 0, 0) for k, a in enumerate(some)]
            strip = []
            for s in range(0, len(c), 9):
                r, cols = rows(c[s:s + 9], 240, ('original', labels[i]))
                strip += [(f'{lab}', cell) for lab, cell in r]
            sheet(f'{out}/animations_{l}_{part + 1}.png', strip, [''] * 9, 240)


def checks(name):
    """Over all animations: nothing opens, nothing turns inside out, the outline stays the original's, the budgets hold."""
    look = robots.LOOKS[name]
    actor = rom_actor.Actor(f'{DATA}/rom/obj_{look.object:04d}.bin')
    report = {}
    poses = [actor.pose(a, k) for a in actor.anims for k in range(0, a.frames, 6)]
    for level in look.levels:
        m = Built(name, level)
        r = report[level] = dict(triangles=len(m.f), draws=len(np.unique(m.group)), bones=len(set(m.a.tolist()) | set(m.b[m.w > 0].tolist())),
                                 two_bones=round(float((m.w > 0.02).mean()), 3))
        _, at = np.unique(np.round(m.v * 500).astype(np.int64), axis=0, return_inverse=True)
        f = at.reshape(-1)[m.f]
        n = np.cross(m.v[m.f[:, 1]] - m.v[m.f[:, 0]], m.v[m.f[:, 2]] - m.v[m.f[:, 0]])
        area = np.linalg.norm(n, axis=1)
        r['flat_triangles'] = int((area < 1e-7).sum())
        r['flipped'] = round(float(area[np.einsum('ij,ij->i', n, m.n[m.f].sum(1)) * (np.arange(len(m.f)) < m.own) < 0].sum() / area.sum()), 4)
        e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
        key, count = np.unique(np.sort(e, 1), axis=0, return_counts=True)
        r['open_edges'] = int((count == 1).sum())
        # an open rim must not be seen: from many sides, over the animations, no pixel shows the inner side of a face
        # (or the outer side of nothing: the original's silhouette is covered)
        inside = seen = 0
        cover, extra = [], []
        for i, pose in enumerate(poses[::3]):
            p, _ = m.posed(pose)
            old = np.concatenate([l[0] for l in original(actor, look, pose, 0).lots])
            for turn in (0.4 + i % 4 * 1.57, 2.0 + i % 4 * 1.57):
                rot = view(turn, 0.25 * (i % 3 - 1))
                gear = [l[0] for l in original(actor, look, pose, 0, True).lots]
                tri = np.concatenate([p[m.f], *gear])
                s = 360
                mid = (old.reshape(-1, 3).min(0) + old.reshape(-1, 3).max(0)) / 2
                k = s * 0.8 / np.ptp(old.reshape(-1, 3), 0).max()
                q, o = ((x - mid) @ rot.T * k + [s / 2, s / 2, 0] for x in (tri, old))
                a, _, near = soft_raster.raster(q, s, s)
                front = soft_raster.raster(q, s, s, cull=True)[2]
                b, _, _ = soft_raster.raster(o, s, s)
                mine = (a >= 0) & (a < len(m.f))
                inside += int((mine & (front > near + 0.3 * k)).sum())        # (a blade's two sides lie closer than that)
                seen += int(mine.sum())
                x, y = a >= 0, b >= 0
                cover.append((x & y).sum() / y.sum())
                extra.append((x & ~y).sum() / y.sum())
        r['inside_seen'] = round(inside / seen, 5)
        r['silhouette_kept'], r['silhouette_added'] = (round(float(np.mean(x)), 3) for x in (cover, extra))
        r['silhouette_worst'] = round(float(np.min(cover)), 3)
        flex = m.w > 0.02
        rest = np.linalg.norm(m.v[e_ := m.f[flex[m.f].any(1)]] - m.v[np.roll(e_, 1, 1)], axis=2) if flex.any() else np.zeros((1, 3))
        grown = [np.linalg.norm(p[e_] - p[np.roll(e_, 1, 1)], axis=2).max() for p, _ in (m.posed(q) for q in poses[::2])] if flex.any() else [0]
        r['longest_flexible_edge'] = [round(float(rest.max()), 1), round(float(max(grown)), 1)]
        lo, hi = look.limits[level]
        r['fail'] = [k for k, bad in dict(triangles=not lo <= len(m.f) <= hi, draws=r['draws'] > 4, flipped=r['flipped'] > 0.005, flat=r['flat_triangles'] > 0,
                                          inside_seen=r['inside_seen'] > 0.004, silhouette=r['silhouette_kept'] < 0.93, bones=r['bones'] > 20).items() if bad]
        print(name, level, json.dumps(r), flush=True)
    return report


def main():
    name, out = sys.argv[1], (sys.argv + [f'{DATA}/sheets/{sys.argv[1]}'])[2]
    what = (sys.argv + ['', ''])[3]
    os.makedirs(out, exist_ok=True)
    if what != 'checks':
        sheets(name, out)
    if what != 'sheets':
        json.dump(checks(name), open(f'{out}/check.json', 'w'), indent=1)


if __name__ == '__main__':
    main()
