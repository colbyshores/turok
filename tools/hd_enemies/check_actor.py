"""Sheets and checks of a built model against the original. blender.sh check_actor.py <look> [levels, default all it has]
Writes sheets/<look>/: turn.png (four sides, bind pose), poses_<level>.png (through the animations), extreme_<level>.png (the
deepest bends found over every frame), closeup.png; and prints and saves the checks (check.json)."""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, numpy as np
from mathutils import Matrix
from scipy.spatial import cKDTree
import bl_actor as B, looks, rom_actor

LIMITS = {'pc': (10000, 20000), 'close': (0, 1310), 'mid': (0, 700)}


def chrome(colour):
    m = bpy.data.materials.get('chrome') or bpy.data.materials.new('chrome')
    m.use_nodes = True
    s = m.node_tree.nodes['Principled BSDF']
    s.inputs['Metallic'].default_value, s.inputs['Roughness'].default_value = 0.9, 0.25
    s.inputs['Base Color'].default_value = colour
    return m


class Built:
    metal, metal_colour = None, None

    def __init__(self, name, level):
        d = f'{B.DATA}/build/{name}'
        z = np.load(f'{d}/{level}.npz')
        self.v, self.f, self.n, self.a, self.b, self.w, self.group, self.uv = (z[k] for k in ('v', 'f', 'n', 'a', 'b', 'w', 'group', 'uv'))
        self.bind = np.linalg.inv(np.load(f'{d}/bind.npz')['pose'])
        self.dir, self.level, self.texture = d, level, str(z['texture'])

    def posed(self, pose):
        m = np.array([self.bind[n] @ pose[n] for n in range(len(pose))])
        w = self.w[:, None, None]
        k = m[self.a] * (1 - w) + m[self.b] * w
        p = np.einsum('vi,vij->vj', np.c_[self.v, np.ones(len(self.v))], k)[:, :3]
        n = np.einsum('vi,vij->vj', self.n, k[:, :3, :3])
        return p, n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)

    def material(self, skin):
        key = f'{self.dir}/{self.texture}_{skin}.png'
        if key in bpy.data.materials:
            return bpy.data.materials[key]
        m = bpy.data.materials.new(key)
        m.use_nodes = True
        t = m.node_tree.nodes.new('ShaderNodeTexImage')
        t.image = bpy.data.images.load(key)
        s = m.node_tree.nodes['Principled BSDF']
        s.inputs['Roughness'].default_value, s.inputs['Specular IOR Level'].default_value = 1, 0
        m.node_tree.links.new(t.outputs['Color'], s.inputs['Base Color'])
        return m

    def object(self, name, pose, skins, centre=None, radius=0):
        """The posed model; with a centre, only its triangles within the radius (a close-up)."""
        p, n = self.posed(pose)
        k = np.ones(len(self.f), bool) if centre is None else np.linalg.norm(p[self.f].mean(1) - centre, axis=1) < radius
        me = bpy.data.meshes.new(name)
        me.from_pydata(p.tolist(), [], self.f[k].tolist())
        for s in skins:
            me.materials.append(self.material(s))
        if self.metal is not None:
            while len(me.materials) <= self.metal:
                me.materials.append(chrome(self.metal_colour))
        me.polygons.foreach_set('material_index', np.minimum(self.group[k], len(me.materials) - 1))
        me.polygons.foreach_set('use_smooth', [True] * int(k.sum()))
        uv = self.uv[k].copy()
        uv[..., 1] = 1 - uv[..., 1]
        me.uv_layers.new(name='uv').data.foreach_set('uv', uv.ravel())
        me.use_auto_smooth = True
        me.normals_split_custom_set_from_vertices(n.tolist())
        ob = bpy.data.objects.new(name, me)
        bpy.context.scene.collection.objects.link(ob)
        return ob


def rows(name, cells, model, look, actor, px=300, columns=8):
    """cells: (pose, skins, frame_of, turn[, node, radius]). The original above, the new one below, with the original's gear on
    both. A cell with a node is a close-up of that radius around it."""
    B.clear()
    bands = int(np.ceil(len(cells) / columns))
    for i, (pose, skins, frame_of, turn, *focus) in enumerate(cells):
        x, z = i % columns, -2 * (i // columns)
        if focus:
            mid, scale = pose[focus[0]][3, :3] + focus[2] if len(focus) > 2 else pose[focus[0]][3, :3], 0.5 / focus[1]
        else:
            p = model.posed(pose)[0]
            a, b = p.min(0), p.max(0)
            mid, scale = (a + b) / 2, 0.94 / max(float(b[2] - a[2]), float(np.linalg.norm((b - a)[:2])))
        at = B.cell((x, 0, z), mid, scale, turn)
        old = B.original(actor, look.model_of, frame_of, f'o{i}')
        B.place(old, pose, at)
        at = B.cell((x, 0, z - 1), mid, scale, turn)
        model.object(f'n{i}', pose, skins, *((mid, focus[1] * 0.98) if focus else ())).matrix_world = at
        for n in range(len(actor.nodes)):
            if focus and n not in focus[3]:                       # a close-up shows its own neighbourhood only
                if old[n].data:
                    bpy.data.objects.remove(old[n])
                continue
            gear = [s for s in look.part(actor, n) if len(s.tris) and not look.is_body(n, s)]
            if gear:
                ob = bpy.data.objects.new(f'g{i}_{n}', B.part_mesh(f'g{i}_{n}', gear, frame_of(n)))
                bpy.context.scene.collection.objects.link(ob)
                ob.matrix_world = at @ Matrix(np.asarray(pose[n]).T.tolist())
    n = min(columns, len(cells))
    B.sheet_scene(px * n, px * 2 * bands, ((n - 1) / 2, 0, -(2 * bands - 1) / 2), n)
    B.render(name)


def bends(actor, look, model):
    """The frame of the deepest bend of each joint, over all animations: node -> (degrees from bind, anim, frame)."""
    bind = look.bind(actor)
    rest = {n: bind[n] @ np.linalg.inv(bind[actor.parent[n]]) for n in actor.order if actor.parent[n] >= 0}
    best = {n: (0, 0, 0) for n in rest}
    for i, a in enumerate(actor.anims):
        for n in rest:
            q = a.rot[n] / np.maximum(np.linalg.norm(a.rot[n], axis=1, keepdims=True), 1e-9)
            m = np.array([rom_actor.quat_matrix(x) for x in q])
            t = np.einsum('fij,ij->f', m, rest[n][:3, :3])
            deg = np.degrees(np.arccos(np.clip((t - 1) / 2, -1, 1)))
            k = int(deg.argmax())
            if deg[k] > best[n][0]:
                best[n] = (float(deg[k]), i, k)
    return best


def checks(model, actor, look):
    v, f = model.v, model.f
    r = dict(triangles=len(f), two_weights=round(float((model.w > 0.02).mean()), 3))
    e = np.sort(np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1)
    _, c = np.unique(e, axis=0, return_counts=True)
    r['open_edges'], r['shared_by_more'] = int((c == 1).sum()), int((c > 2).sum())
    fn = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    area = np.linalg.norm(fn, axis=1)
    r['flipped'] = round(float(area[np.einsum('tk,tk->t', fn, model.n[f].sum(1)) < 0].sum() / area.sum()), 4)      # of the area
    r['unweighted'] = int((~np.isfinite(model.w)).sum())
    worst, grown = 1.0, 0.0
    e = np.unique(e, axis=0)
    rest = np.linalg.norm(v[e[:, 0]] - v[e[:, 1]], axis=1)
    for i, a in enumerate(actor.anims):
        for k in range(0, a.frames, 4):
            p, _ = model.posed(actor.pose(a, k))
            now = np.linalg.norm(np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]), axis=1)
            worst = min(worst, float(now.sum() / area.sum()))
            grown = max(grown, float((np.linalg.norm(p[e[:, 0]] - p[e[:, 1]], axis=1) - rest).max()))
    r['least_area_kept'] = round(worst, 3)
    # parts that touched in the bind pose have grown together, and a web between them stretches when they part
    # (a broad shoulder reaches 0.16 of the body; webs that were seen, 0.22 to 0.43)
    r['longest_stretch'] = round(grown / float(np.linalg.norm(np.ptp(v, 0))), 3)
    built = json.load(open(f'{model.dir}/report.json'))
    r['pieces'], r['dropped'] = built['pieces'], built.get('dropped', 0)
    # nothing of the original may be missing: every node's own surface has new surface near it, in the bind pose
    pose, far = look.bind(actor), 0.0
    p = model.posed(pose)[0]
    p = np.concatenate([p, p[f].mean(1)])
    size = float(np.linalg.norm(np.ptp(p, 0)))
    for n in range(len(actor.nodes)):
        q = [s.pos[s.tris].mean(1) for s in look.part(actor, n) if look.is_body(n, s)]
        if q:
            q = np.concatenate(q) @ pose[n][:3, :3] + pose[n][3, :3]
            d = np.sqrt(((q[:, None] - p[None]) ** 2).sum(2).min(1)) if len(p) < 4000 else cKDTree(p).query(q)[0]
            far = max(far, float(np.median(d)) / size)
    r['farthest_part'] = round(far, 3)
    lo, hi = LIMITS[model.level]
    if look.levels['close'][0] > 1300:                           # a boss's budget
        hi = 2 * hi if model.level != 'pc' else hi
    hi = max(hi, look.levels[model.level][0] * 1.03)             # an insect's legs need more at mid
    lo = min(lo, look.levels[model.level][0] * 0.9)              # a small animal needs fewer
    fail = [k for k, bad in dict(triangles=not lo <= r['triangles'] <= hi, two_weights=r['two_weights'] < look.least_blend, open_edges=r['open_edges'] > 0,
                                 flipped=r['flipped'] > 0.015, dropped=r['dropped'] > 0.015,       # bubbles inside the weld are a hundredth
                                 missing_part=far > look.deepest, unweighted=r['unweighted'] > 0, least_area_kept=worst < 0.8,
                                 web=r['longest_stretch'] > 0.2).items() if bad]
    r['fail'] = fail
    return r


def main():
    name = B.args()[0]
    look = looks.LOOKS[name]
    levels = (B.args() + [','.join(look.levels)])[1].split(',')
    actor = rom_actor.Actor(f'{B.DATA}/rom/obj_{look.object:04d}.bin')
    out = f'{B.DATA}/sheets/{name}'
    os.makedirs(out, exist_ok=True)
    skins = list(look.skins)
    bodies, heads = [s for s in skins if s.startswith('body')], [s for s in skins if s.startswith('head')] or [None]
    pick = lambda i: ([bodies[i % len(bodies)]] + ([heads[i % len(heads)]] if heads[0] else []),
                      lambda n, i=i: look.skins[heads[i % len(heads)] if heads[0] and look.group(n) else bodies[i % len(bodies)]](n))
    bind = look.bind(actor)
    report = {}
    for level in levels:
        model = Built(name, level)
        model.metal, model.metal_colour = look.metal, look.metal_colour
        report[level] = checks(model, actor, look)
        print(name, level, report[level], flush=True)
        rows(f'{out}/turn_{level}.png', [(bind, *pick(i), t) for i, t in enumerate((0, 0.8, 1.6, 3.14, 3.9, 5.5))], model, look, actor, px=420)
        chosen = [a for a in actor.anims if a.frames > 4]
        if look.closeups and level != 'mid':
            rows(f'{out}/closeup_{level}.png', [(bind, *pick(3 * i), t, n, r, np.array(o), near) for i, (n, r, o, t, near) in enumerate(look.closeups)],
                 model, look, actor, px=440, columns=6)
        cells = [(actor.pose(a, a.frames // 2), *pick(i), 0.6) for i, a in enumerate(chosen[::max(1, len(chosen) // 24)][:24])]
        rows(f'{out}/poses_{level}.png', cells, model, look, actor, px=240)
        deep = sorted(((d, n, i, k) for n, (d, i, k) in bends(actor, look, model).items() if d > 20), reverse=True)[:16]
        rows(f'{out}/extreme_{level}.png', [(actor.pose(actor.anims[i], k), *pick(j), 0.6) for j, (d, n, i, k) in enumerate(deep)], model, look, actor, px=300)
        report[level]['deepest_bends'] = [f'node {n}: {d:.0f} degrees' for d, n, i, k in deep]
    json.dump(report, open(f'{out}/check.json', 'w'), indent=1)


main()
