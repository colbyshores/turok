#!/usr/bin/env python3
"""New models of the German version's robots: hard-surface parts from a recipe (robots.py), painted and packed as looks.

usage: build_robot.py cart <robotsde.kpf>          the robots' own parts on the US cart's skeleton -> rom/obj_16860.bin
       build_robot.py build <look> [look ...]      meshes, textures -> build/<look>/ (looks of one recipe are built once)
       build_robot.py measure <node> <axis> <height> [height ...]      the original's outline there, for writing a recipe
Data directory: $HD_ENEMIES_DATA, as for the other models; enlarged originals, if there are any: $ROBOT_ENLARGED (4x, same names).
Everything runs on the CPU with the system's Python; there is no Blender in it. The output is mod and ROM data: never committed."""
import os, shutil, struct, sys, time
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'german')]
import human as H, rom_actor, robot_mesh as M, robot_paint, robots
import robots_b                                                              # noqa: F401 (adds its looks)
from rom_actor import NO_TEXTURE

DATA = os.environ.get('HD_ENEMIES_DATA', os.path.expanduser('~/.cache/turok_models'))
LEVELS = ('pc', 'close', 'mid')
T0 = time.time()


def say(*a):
    print(f'[{time.time() - T0:6.1f}s]', *a, flush=True)


# ---- the cart's side ----

def write_actor(path, nodes, us):
    """An actor_dump file (rom_actor.py reads it): these parts, the US object's tree and animations."""
    b = bytearray(struct.pack('<II', 0x31524341, len(nodes)))
    for n, (index, parts) in zip(us.nodes, nodes):
        b += struct.pack(f'<I{len(n.children)}I', len(n.children), *n.children) + struct.pack(f'<I{len(index)}I', len(index), *index)
        b += struct.pack('<I', len(parts))
        for part in parts:
            b += struct.pack('<I', len(part)) + b''.join(part)
    b += struct.pack('<I', len(us.anims))
    for a in us.anims:
        b += struct.pack('<II', a.type, a.frames)
        for k in range(len(us.nodes)):
            b += struct.pack('<I', a.moves[k]) + np.asarray(a.pos[k], '<f4').tobytes() + np.round(a.rot[k] * 32767).astype('<i2').tobytes()
    with open(path, 'wb') as f:
        f.write(b)


def section(archive, s):
    m = archive.materials.get(s.material)
    texset, flags, colour = NO_TEXTURE, 0, (0, 0, 0)
    if m and 'texff' in m.image:
        colour = tuple(int(x) for x in archive.image(m.image)[0, 0, :3])
    elif m:
        texset = int(m.image.split('_')[-2])
        flags = rom_actor.REFLECT if m.reflect else rom_actor.SELF_ILLUM | rom_actor.TWO_SIDED | rom_actor.TEXTURE_MAP | rom_actor.TRANSPARENT if m.glow else rom_actor.TEXTURE_MAP
    v = np.zeros(len(s.pos), np.dtype([('p', '<i2', 3), ('t', '<i2', 2), ('n', 'i1', 3), ('a', 'u1')]))
    v['p'], v['t'], v['n'], v['a'] = s.pos, s.uv, s.normal, 255
    return struct.pack('<II4B4B2II', texset, flags, *colour, 255, 255, 255, 255, 255, 128, 128, len(v)) + v.tobytes() \
        + struct.pack('<I', s.tris.size) + s.tris.astype('<u2').tobytes()


def cart(path):
    import kpf
    archive = kpf.Kpf(path)
    for number, name in ((476, 'dyn_human_grunt01'), (479, 'dyn_human_longhunter')):
        us = rom_actor.Actor(f'{DATA}/rom/obj_{number:04d}.bin')
        nodes = []
        for (kids, index, parts), n in zip(archive.model(name), us.nodes):
            if kids != n.children:
                raise SystemExit(f'{name}: another skeleton than the US cart\'s')
            rows = [tuple(section(archive, s) for s in p) for p in parts]
            once = list(dict.fromkeys(rows))                                 # numbered as make_german_pack.py numbers them
            nodes.append(([once.index(rows[i]) for i in index], once))
        write_actor(f'{DATA}/rom/obj_{number + 0x4000:04d}.bin', nodes, us)
        say(name, len(nodes), 'nodes,', [len(p) for _, p in nodes], 'parts each')
    os.makedirs(f'{DATA}/robots', exist_ok=True)
    for name in archive.names('textures/tex_n64_'):
        Image.fromarray(archive.image(name)).save(f'{DATA}/robots/{os.path.basename(name)}')


# ---- the model ----

def original(actor, model=0):
    def tris(node, sections=None):
        ss = [s for i, s in enumerate(actor.part(node, model)) if sections is None or i in sections]
        return np.concatenate([s.pos[s.tris].astype(float) for s in ss])
    return tris


def layout(parts, size, pad):
    """Rectangles in a square texture, one per part name (left and right limb share theirs): name -> (x, y, scale, turned), in texels."""
    want = {}
    for p in parts:
        w, h = p.size
        want.setdefault(p.name, (max(w, 0.2) * p.scale, max(h, 0.2) * p.scale, p.scale))
    order = sorted(want, key=lambda n: (-max(want[n][:2]), -min(want[n][:2])))

    def fit(scale):
        """Each rectangle where its top comes to lie lowest on what is already there (a skyline), either way round."""
        out, line = {}, [(0, 0, size)]                                       # (x, height, width) from left to right
        for n in order:
            best = None
            for turned in (False, True):
                w, h, s = want[n]
                w, h = ((h, w) if turned else (w, h))
                w, h = w * scale + 2 * pad, h * scale + 2 * pad
                for i, (x, _, _) in enumerate(line):
                    if x + w > size:
                        break
                    y = max(b for a, b, c in line[i:] if a < x + w)
                    if y + h <= size and (best is None or (y + h, x) < best[:2]):
                        best = (y + h, x, y, w, s, turned)
            if best is None:
                return None
            top, x, y, w, s, turned = best
            out[n] = (x + pad, y + pad, scale * s, turned)
            new = []
            for a, b, c in line:                                             # the skyline with this one on it
                if a < x:
                    new.append((a, b, min(c, x - a)))
                if a + c > x + w:
                    new.append((max(a, x + w), b, a + c - max(a, x + w)))
            new.append((x, top, w))
            line = []
            for a, b, c in sorted(new):
                if line and line[-1][1] == b:
                    line[-1] = (line[-1][0], b, line[-1][2] + c)
                else:
                    line.append((a, b, c))
        return out
    lo, hi = 0.01, 200.0
    for _ in range(40):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if fit(mid) else (lo, mid)
    return fit(lo), lo


def finish(kit, places, sizes):
    """The level as pack_models.py takes it: vertices split where the shading breaks, texture coordinates in 0..1."""
    v, f, uv, part, a, b, w = kit.mesh()
    n = M.corner_normals(v, f, np.array([p.crease for p in kit.parts])[part])
    group = np.array([p.group for p in kit.parts])[part]
    at = np.zeros((len(f), 3, 2))
    for i, p in enumerate(kit.parts):
        if p.name in places[p.group]:
            m = part == i
            x, y, s, turned = places[p.group][p.name]
            q = uv[m] / np.maximum(p.size, 1e-6) * kit.shared_size[p.name]
            at[m] = ((q[..., ::-1] if turned else q) * s + [x, y]) / sizes[p.group]
    rows = np.c_[f.reshape(-1, 1), np.round(n.reshape(-1, 3) * 512).astype(int)]
    uniq, first, inv = np.unique(rows, axis=0, return_index=True, return_inverse=True)
    i = uniq[:, 0]
    return dict(v=v[i], f=inv.reshape(-1, 3), n=n.reshape(-1, 3)[first], a=a[i], b=b[i], w=w[i], group=group, uv=at, part=part)


def weapon(look, actor, bind):
    """What the right hand's sections hold besides the hand: [(triangles in bind space with their normals, slot)]."""
    slots = {t: g for g, t in look.mirrors.values()}
    out = []
    for s in look.part(actor, H.RHAND):
        if not look.is_body(H.RHAND, s):
            continue
        parent = list(range(len(s.pos)))

        def root(i):
            while parent[i] != i:
                i = parent[i]
            return i
        seen = {}
        for i, p in enumerate(map(tuple, s.pos.tolist())):
            parent[root(i)] = root(seen.setdefault(p, i))
        for t in s.tris.tolist():
            parent[root(t[1])] = parent[root(t[2])] = root(t[0])
        own = np.array([root(t[0]) for t in s.tris.tolist()])
        far = {k: np.abs(s.pos[s.tris[own == k]]).max() for k in set(own.tolist())}
        keep = s.tris[np.array([far[k] > 14 for k in own])]                  # the hand ends 12 units from the wrist
        m = bind[H.RHAND]
        i, inv = np.unique(keep, return_inverse=True)
        out.append((dict(v=s.pos[i] @ m[:3, :3] + m[3, :3], f=inv.reshape(-1, 3), n=M.unit(s.normal[i] @ m[:3, :3])), slots[s.texset]))
    return out


def with_weapon(z, w, group):
    k, n = len(z['v']), len(w['v'])
    hand = np.full(n, H.RHAND)
    return dict(z, v=np.concatenate([z['v'], w['v']]), f=np.concatenate([z['f'], w['f'] + k]), n=np.concatenate([z['n'], w['n']]),
                a=np.r_[z['a'], hand], b=np.r_[z['b'], hand], w=np.r_[z['w'], np.zeros(n)], group=np.r_[z['group'], np.full(len(w['f']), group)],
                uv=np.concatenate([z['uv'], np.zeros((len(w['f']), 3, 2))]))


def build(names):
    done = {}
    for name in names:
        look = robots.LOOKS[name]
        out = f'{DATA}/build/{name}'
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        actor = rom_actor.Actor(f'{DATA}/rom/obj_{look.object:04d}.bin')
        bind = look.bind(actor)
        if look.recipe not in done:
            done[look.recipe] = levels(look, actor, bind, out)
            pictures = out
        z = done[look.recipe]
        if out != pictures:
            for f in os.listdir(pictures):
                if f.endswith('.png'):
                    shutil.copy(f'{pictures}/{f}', out)
        for level, mesh in z.items():
            if look.weapon:
                for w, slot in weapon(look, actor, bind):
                    mesh = with_weapon(mesh, w, slot)
            np.savez(f'{out}/{level}.npz', texture='close' if level == 'mid' else level, **mesh)
            say(name, level, len(mesh['f']), 'triangles,', len(mesh['v']), 'vertices')
        np.savez(f'{out}/bind.npz', pose=np.array(bind))


def levels(look, actor, bind, out):
    painted = range(len(look.painted))
    kits = [M.Kit(l, bind, original(actor, look.model), look.slot, look.right, look.flip) for l in range(3)]
    for k in kits:
        k.seam = look.seam
        robots.RECIPES[look.recipe](k)
        k.shared_size = {}
        for p in k.parts:
            k.shared_size.setdefault(p.name, p.size)
    kits[2].shared_size = kits[1].shared_size                                 # mid is drawn with close's picture
    missing = {p.name for p in kits[2].parts if p.group in painted} - {p.name for p in kits[1].parts}
    if missing:
        raise SystemExit(f'mid has painted parts close does not have: {missing}')
    places, meshes = {}, {}
    for l, level in enumerate(LEVELS[:2]):
        sizes = look.texture_size[level]
        places[level] = []
        for g in painted:
            p, scale = layout([p for p in kits[l].parts if p.group == g], sizes[g], 3 if l == 0 else 1.5)
            places[level].append(p)
            say(level, look.painted[g], len(p), 'rectangles,', f'{scale:.2f} texels a unit')
        places[level] += [{}] * (look.groups - len(painted))
    for l, level in enumerate(LEVELS):
        t = 'close' if level == 'mid' else level
        meshes[level] = finish(kits[l], places[t], (*look.texture_size[t], 1, 1))
    robot_paint.paint(look, actor, bind, kits, meshes, out, DATA, say)
    return meshes


def measure(node, axis, heights):
    actor = rom_actor.Actor(f'{DATA}/rom/obj_{robots.Robot.object:04d}.bin')
    t, ax = original(actor)(getattr(H, node)), 'xyz'.index(axis)
    o = [k for k in range(3) if k != ax]
    print(f'{node}: ' + ', '.join(f'{c} {t[..., k].min():.0f}..{t[..., k].max():.0f}' for k, c in enumerate('xyz')))
    for y in heights:
        p = [q[a] + (q[b] - q[a]) * (y - q[a][ax]) / (q[b][ax] - q[a][ax]) for q in t for a, b in ((0, 1), (1, 2), (2, 0)) if (q[a][ax] - y) * (q[b][ax] - y) < 0]
        if p:
            p = np.unique(np.round(np.array(p)[:, o], 1), axis=0)
            p = p[np.argsort(np.arctan2(*(p - p.mean(0)).T[::-1]))]
            print(f'{axis} {y:6.1f}  ' + ' '.join(f'({a:g},{b:g})' for a, b in p))


def main():
    what, rest = (sys.argv + ['', ''])[1], sys.argv[2:]
    if what == 'cart' and len(rest) == 1:
        cart(rest[0])
    elif what == 'build' and rest:
        build(rest)
    elif what == 'measure' and len(rest) > 2:
        measure(rest[0], rest[1], [float(x) for x in rest[2:]])
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
