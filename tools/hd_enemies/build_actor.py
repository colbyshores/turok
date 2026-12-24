"""One new model: weld, sculpt, weigh, reduce, unwrap, bake. blender.sh build_actor.py <look> [quality]
The looks are in looks.py. Writes $HD_ENEMIES_DATA/build/<look>/: lods.npz and the textures. quality: draft | final"""
import json, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, numpy as np
from scipy.ndimage import map_coordinates
from scipy.spatial import cKDTree
import bl_actor as B, looks, rom_actor, weld
from rom_actor import NO_TEXTURE

T0 = time.time()


def say(*a):
    print(f'[{time.time() - T0:6.1f}s]', *a, flush=True)


def shells(actor, pose, part_of, want, bulge, layer=0, level=4):
    out = []
    for n in range(len(actor.nodes)):
        acc = [[] for _ in range(5)]
        for i, s in enumerate(part_of(n)):
            if not len(s.tris) or not want(n, s):
                continue
            r, t = pose[n][:3, :3], pose[n][3, :3]
            q, vn = s.pos[s.tris].astype(float), s.normal[s.tris].astype(float)
            if bulge < 1:
                face = weld.unit(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]))
                face *= np.where(np.einsum('tk,tk->t', face, vn.sum(1)) < 0, -1, 1)[:, None]        # a mirrored part
                vn = weld.unit(bulge * weld.unit(vn) + (1 - bulge) * face[:, None])
            p, nn, uv = weld.pn_tessellate(q, vn, B.section_uv(s)[s.tris], level)
            for a, x in zip(acc, (p @ r + t, uv, nn @ r, np.full(len(p), i), s.pos[s.tris] @ r + t)):
                a.append(x)
        if acc[0]:
            out.append(weld.Shell(n, *(np.concatenate(a) for a in acc), layer))
    return out


def gradient_normals(grid, field, v):
    q = ((v - grid.lo) / grid.step).T
    g = np.stack([map_coordinates(field, q + 0.7 * np.eye(3)[k][:, None], order=1, mode='nearest')
                  - map_coordinates(field, q - 0.7 * np.eye(3)[k][:, None], order=1, mode='nearest') for k in range(3)], 1)
    return weld.unit(g)


def reduce_mesh(v, f, target, density, uv=None, group=None):
    """Quadric decimation in Blender; density (per vertex, 0..1) asks for more triangles where it is high. With uv and group
    (per triangle), the result keeps them: a level that shares the finer one's texture. Returns (v, f, uv, group)."""
    me = bpy.data.meshes.new('r')
    me.from_pydata(v.tolist(), [], f.tolist())
    if uv is not None:
        me.uv_layers.new(name='uv').data.foreach_set('uv', uv.astype(np.float32).ravel())
        me.materials.append(bpy.data.materials.new('0'))
        me.materials.append(bpy.data.materials.new('1'))
        me.polygons.foreach_set('material_index', group)
    ob = bpy.data.objects.new('r', me)
    bpy.context.scene.collection.objects.link(ob)
    g = ob.vertex_groups.new(name='d')
    for q in range(1, 11):
        i = np.nonzero(np.ceil(density * 10).astype(int) == q)[0]
        if len(i):
            g.add(i.tolist(), q / 10, 'REPLACE')
    m = ob.modifiers.new('d', 'DECIMATE')
    m.ratio = target / len(f)
    m.vertex_group, m.invert_vertex_group, m.vertex_group_factor = 'd', True, 0.4      # stronger, and it folds the rest to save the joints
    m.use_collapse_triangulate = True
    for _ in range(6):                               # the weighted decimator misses its ratio: ask again
        dep = bpy.context.evaluated_depsgraph_get()
        e = ob.evaluated_get(dep).to_mesh()
        n = len(e.polygons)
        if abs(n - target) < 0.03 * target:
            break
        m.ratio *= target / n
        ob.evaluated_get(dep).to_mesh_clear()
    e = bpy.data.meshes.new_from_object(ob.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    e.calc_loop_triangles()
    vv = np.empty(3 * len(e.vertices), np.float32)
    e.vertices.foreach_get('co', vv)
    ff = np.empty(3 * len(e.loop_triangles), np.int32)
    e.loop_triangles.foreach_get('vertices', ff)
    if uv is not None:
        n = len(e.loop_triangles)
        li, mi, uu = np.empty(3 * n, np.int32), np.empty(n, np.int32), np.empty(2 * len(e.loops), np.float32)
        e.loop_triangles.foreach_get('loops', li)
        e.loop_triangles.foreach_get('material_index', mi)
        e.uv_layers.active.data.foreach_get('uv', uu)
        uv, group = uu.reshape(-1, 2)[li].reshape(-1, 3, 2), mi
    bpy.data.objects.remove(ob)
    return vv.reshape(-1, 3).astype(float), ff.reshape(-1, 3), uv, group


def unwrap(v, f, angle, margin):
    me = bpy.data.meshes.new('u')
    me.from_pydata(v.tolist(), [], f.tolist())
    ob = bpy.data.objects.new('u', me)
    bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=np.radians(angle), island_margin=margin, area_weight=0.3)
    bpy.ops.uv.pack_islands(rotate=True, margin=margin)
    bpy.ops.object.mode_set(mode='OBJECT')
    uv = np.empty(2 * len(me.loops), np.float32)
    me.uv_layers.active.data.foreach_get('uv', uv)
    li = np.empty(len(me.loops), np.int32)
    me.loops.foreach_get('vertex_index', li)
    assert (li.reshape(-1, 3) == f).all()
    bpy.data.objects.remove(ob)
    uv = uv.reshape(-1, 3, 2)
    uv[..., 1] = 1 - uv[..., 1]                       # image rows go down
    return uv


_big = {}


def without_black(px):
    """The image with the black that reaches in from its border replaced by the nearest paint."""
    from scipy.ndimage import distance_transform_edt, label
    lab, _ = label(px[..., :3].max(2) <= 12)
    edge = set(np.r_[lab[0], lab[-1], lab[:, 0], lab[:, -1]].tolist()) - {0}
    m = np.isin(lab, list(edge))
    if not m.any() or m.all():
        return px
    m = distance_transform_edt(~m) < 1.5                  # and the half-dark texels beside it
    return px[tuple(distance_transform_edt(m, return_distances=False, return_indices=True))]


def sample_texture(texset, frame, mirror, uv, fill_black=False):
    """The N64 image enlarged 8 times with a cubic filter, wrapped as the game wraps it, read at uv."""
    k = (texset, frame, mirror)
    if k not in _big:
        px = B.texture_pixels(texset, frame).astype(float)
        if fill_black:
            px = without_black(px)
        if mirror:
            px = np.concatenate([px, px[::-1]], 0)
            px = np.concatenate([px, px[:, ::-1]], 1)
        _big[k] = px
    px = _big[k]
    h, w = px.shape[:2]
    s = 2 if mirror else 1
    at = np.stack([uv[:, 1] / s * h - 0.5, uv[:, 0] / s * w - 0.5])
    return np.clip(np.stack([map_coordinates(px[..., c], at, order=3, mode='grid-wrap') for c in range(4)], 1), 0, 255)


def original_paint(src, frame_of, sections, tri, suv, w, fill_black=False):
    """The original's colours where weld.Source.project landed: (points, 3) in 0..255."""
    keys = src.key[tri]
    col = np.zeros((len(tri), 3))
    for k in np.unique(keys):
        node, sect = divmod(int(k), 1000)
        s = sections[node][sect]
        m = keys == k
        if s.texset == NO_TEXTURE:
            rgb = np.tile(s.color[:3].astype(float), (int(m.sum()), 1))
        else:
            rgb = sample_texture(s.texset, frame_of(node), bool(s.flags & rom_actor.MIRROR), suv[m], fill_black)[:, :3]
        np.add.at(col, np.nonzero(m)[0], rgb * w[m][:, None])
    return col


def smooth_over(f, n, x, steps):
    """x (per vertex) averaged with its neighbours on the mesh, steps times."""
    from scipy.sparse import coo_matrix, diags
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    e = np.concatenate([e, e[:, ::-1]])
    a = coo_matrix((np.ones(len(e)), e.T), (n, n)).tocsr()
    a = diags(1 / np.maximum(np.asarray(a.sum(1)).ravel(), 1)) @ a
    for _ in range(steps):
        x = 0.5 * x + 0.5 * (a @ x)
    return x


def mesh_normals(v, f):
    fn = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    n = np.zeros_like(v)
    for c in range(3):
        np.add.at(n, f[:, c], fn)
    return weld.unit(n)


def paint_relief(v, f, lum, amount, fine, broad):
    """The painter drew light on the high places and shadow in the creases: raise the one and sink the other, up to about
    `amount`. fine, broad: smoothing steps that keep the pixels out, and the general light and dark of a limb."""
    x = smooth_over(f, len(v), lum / 255, fine)
    x = x - smooth_over(f, len(v), x, broad)
    x = np.clip(x / (2.5 * x.std() + 1e-6), -1, 1)
    return v + mesh_normals(v, f) * (amount * x)[:, None]


class Canvas:
    """One texture of one level: where each texel lies and what original paint reaches it. Projected once, painted per skin."""

    def __init__(self, look, src, faces, uv, size, v, vn, layer, grid, field):
        self.size, self.look, self.src = size, look, src
        self.r, self.c, t, b = weld.raster_uv(uv, size)
        self.p = np.einsum('pk,pkc->pc', b, v[faces][t])
        self.n = weld.unit(np.einsum('pk,pkc->pc', b, vn[faces][t]))
        self.tri, self.suv, self.w = src.project(self.p, self.n, layer[faces[:, 0]][t])
        shade = 0.62 + 0.38 * weld.cavity(grid, field, self.p, self.n) ** 0.8
        self.shade = shade / shade.mean()               # it moves light about; the model stays as bright as the original
        self.mask = np.zeros((size, size), bool)
        self.mask[self.r, self.c] = True

    def paint(self, frame_of, sections):
        col = original_paint(self.src, frame_of, sections, self.tri, self.suv, self.w, self.look.fill_black)
        col *= (self.shade * (1 + self.look.grain(self.p, self.n, col)))[:, None]
        img = np.zeros((self.size, self.size, 3))
        img[self.r, self.c] = np.clip(col, 0, 255)
        return weld.fill_gutters(img, self.mask).astype(np.uint8)

    def regions(self, of_node):
        """The damage region each texel's paint mostly comes from."""
        img = np.zeros((self.size, self.size, 1))
        img[self.r, self.c, 0] = [of_node.get(int(k) // 1000, 0) for k in self.src.key[self.tri[np.arange(len(self.tri)), self.w.argmax(1)]]]
        return weld.fill_gutters(img, self.mask)[..., 0].astype(np.uint8)


def main():
    name = B.args()[0]
    final = (B.args() + ['draft'])[1] == 'final'
    look = looks.LOOKS[name]
    out = f'{B.DATA}/build/{name}'
    os.makedirs(out, exist_ok=True)
    B.clear()
    actor = rom_actor.Actor(f'{B.DATA}/rom/obj_{look.object:04d}.bin')
    pose = look.bind(actor)
    sections = [look.part(actor, n) for n in range(len(actor.nodes))]
    layers = sorted({look.layer(n, s) for n in range(len(actor.nodes)) for s in sections[n] if len(s.tris) and look.is_body(n, s)})
    body = [s for l in layers for s in shells(actor, pose, lambda n: sections[n], lambda n, s: look.is_body(n, s) and look.layer(n, s) == l, look.bulge, l)]
    keys = [[s.node * 1000 + i for i in range(len(sections[s.node]))] for s in body]
    # every actor is worked on at a human's size, so one set of radii serves a beetle and a T-Rex; undone when it is saved
    size = look.work_scale(np.concatenate([s.tri.reshape(-1, 3) for s in body]))
    for s in body:
        s.tri, s.flat = s.tri * size, s.flat * size
    true_pose, pose = pose, [np.block([[m[:3, :3], m[:3, 3:]], [m[3:, :3] * size, m[3:, 3:]]]) for m in pose]
    allp = np.concatenate([s.tri.reshape(-1, 3) for s in body])
    step = look.step * (1 if final else 1.8)
    grid = weld.Grid(allp.min(0) - 5, allp.max(0) + 5, step)
    say(name, 'grid', grid.shape, len(body), 'shells')

    def welded(shells_, extra):
        """Every shell's distance field joined into one, and the fields themselves: (field, [(node, slices, values)])."""
        fields = []
        for s in shells_:
            if s.node in look.replaced:
                continue
            at, d = weld.shell_distance(grid, s.tri, s.flat, 3.0, 0.4)
            for i in look.sheets(actor, s.node, sections[s.node]):      # open sheets and spikes get a thickness
                k = s.sect == i
                if k.any():
                    q = grid.points(*[np.array([getattr(x, e) for x in at]) for e in ('start', 'stop')])
                    u = cKDTree(weld.surface_samples(s.tri[k], 0.25)[0]).query(q, workers=6)[0].reshape(d.shape)
                    d = np.minimum(d, u - look.sheet_thickness)
            fields.append((s.node, at, d))
        fields += extra
        field = weld.weld(grid, [(a, d) for _, a, d in fields], look.fillet, look.blur, look.keep_points)
        apart = lambda a, b: 99 if (a in look.rider) != (b in look.rider) else actor.joints_between(a, b)
        return weld.part_strangers(look.sculpt(grid, field, pose), fields, apart, 8 * step), fields

    meshes, dists, near_field, whole, pieces, left = [], [], None, 0, 0, 0
    for l in layers:
        mine = [s for s in body if s.layer == l]
        field, fields = look.modelled(actor, grid, pose, mine) or welded(mine, look.extra_fields(grid, pose) if l == 0 else [])
        v, f = weld.extract(grid, field - look.swell.get(l, 0))
        whole += len(f)
        v, f, k, n = weld.solid_pieces(v, f)
        pieces, left = pieces + k, left + n
        # which part a point belongs to: the nearest shell (or modelled piece)
        dist = np.full((len(v), len(actor.nodes)), 1e9)
        for node, at, d in fields:
            full = np.full(grid.shape, 50.0, np.float32)
            full[at] = d
            dist[:, node] = np.minimum(dist[:, node], map_coordinates(full, ((v - grid.lo) / step).T, order=1, mode='nearest'))
        meshes.append((v, f, gradient_normals(grid, field, v)))
        dists.append(dist)
        near_field = field if near_field is None else np.minimum(near_field, field)
    field = near_field                                      # for the contact shading: all the layers
    first = np.cumsum([0] + [len(m[0]) for m in meshes])
    hv, hn = np.concatenate([m[0] for m in meshes]), np.concatenate([m[2] for m in meshes])
    hf = np.concatenate([m[1] + a for m, a in zip(meshes, first)])
    hl = np.repeat(layers, np.diff(first))
    dist = np.concatenate(dists)
    say('surface', len(hf), 'triangles,', pieces, 'pieces,', left, 'kept,', f'{1 - len(hf) / whole:.1%} of the surface dropped')
    src = weld.Source(body, keys, 0.3, [look.paintable(s) for s in body])
    if look.relief:
        lum = original_paint(src, next(iter(look.skins.values())), sections, *src.project(hv, hn, hl), look.fill_black) @ [0.3, 0.59, 0.11]
        k = look.relief_mask(hv, dist.argmin(1), pose)
        hv = paint_relief(hv, hf, lum, look.relief * k, *look.relief_steps)
        hn = weld.unit(smooth_over(hf, len(hv), mesh_normals(hv, hf), 2))

    label = look.relabel(dist.argmin(1))
    ba, bb, share = weld.diffuse_weights(hv, hf, label, len(actor.nodes), look.blend)
    density = look.density(hv, share, label, pose)
    hi_tree, flat_tree = cKDTree(weld.layered(hv, hl)), cKDTree(hv)

    lods, report = {}, {}

    def save(lod, texture):
        np.savez(f'{out}/{lod}.npz', texture=texture, **dict(lods[lod], v=lods[lod]['v'] / size))

    levels = look.levels
    for lod, (target, parent) in levels.items():
        if parent is None:
            v, f, _, _ = reduce_mesh(hv, hf, target, density)
        else:
            q = lods[parent]
            v, f, uv, group = reduce_mesh(q['v'], q['f'], target, np.clip(density[flat_tree.query(q['v'])[1]] * 0.5, 0, 1), q['uv'], q['group'])
        if len(f) > 1.05 * target:
            raise SystemExit(f'{name} {lod}: {len(f)} triangles, asked for {target}: the surface has holes the reducer cannot close')
        # each vertex takes the normal and weights of the full surface: of the points near it, one that faces its own way (a claw
        # or a sole is thinner than the triangles that are left of it, and the nearest point may lie on its other side)
        fn = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
        count, piece = weld.pieces(f, len(v))
        votes = np.zeros((count, max(layers) + 1))
        np.add.at(votes, (piece, hl[flat_tree.query(v)[1]]), 1)
        vl = votes.argmax(1)[piece]                         # the layer of each vertex: that of its piece
        gap, cand = hi_tree.query(weld.layered(v, vl), k=24, workers=6)
        fit = np.einsum('vkc,vc->vk', hn[cand], mesh_normals(v, f)) - gap / (4 * np.maximum(gap[:, -1:], 1e-6))
        near = cand[np.arange(len(v)), fit.argmax(1)]
        if parent is not None:
            lods[lod] = dict(v=v, f=f, n=hn[near], a=ba[near], b=bb[near], w=share[near], group=group, uv=uv)
            report[lod] = dict(triangles=len(f), vertices=len(v), two_weights=round(float((share[near] > 0.02).mean()), 3), texture=parent)
            say(lod, report[lod])
            save(lod, parent)
            continue
        group = np.array([look.group(l) for l in range(len(actor.nodes))])[label[near][f]]
        group = (group.sum(1) >= 2).astype(int) if look.groups > 1 else np.zeros(len(f), int)
        if look.metal is not None:                    # reflective where the original paint nearest to the triangle is
            t = src.project(v[f].mean(1), weld.unit(fn), vl[f[:, 0]], k=2)[0][:, 0]
            flags = {key: sections[key // 1000][key % 1000].flags for key in set(src.key.tolist())}
            group[np.array([bool(flags[key] & rom_actor.REFLECT) for key in src.key[t].tolist()])] = look.metal
        uv = np.zeros((len(f), 3, 2))
        for g in range(look.groups):
            m = group == g
            fg = f[m]
            if g == look.metal or not len(fg):
                continue
            idx, inv = np.unique(fg, return_inverse=True)
            uv[m] = unwrap(v[idx], inv.reshape(-1, 3), 62 if target > 3000 else 75, 0.004 if target > 3000 else 0.012)
        lods[lod] = dict(v=v, f=f, n=hn[near], a=ba[near], b=bb[near], w=share[near], group=group, uv=uv)
        two = float((share[near] > 0.02).mean())
        report[lod] = dict(triangles=len(f), vertices=len(v), two_weights=round(two, 3))
        say(lod, report[lod])
        from PIL import Image
        canvas = {g: Canvas(look, src, f[group == g], uv[group == g], look.texture_size[lod][g], v, hn[near], vl, grid, field)
                  for g in range(look.groups) if g != look.metal}
        if look.regions:
            Image.fromarray(canvas[0].regions(look.regions)).save(f'{out}/{lod}_regions.png')
        for skin, frame_of in look.skins.items():
            Image.fromarray(canvas[int(skin.startswith('head'))].paint(frame_of, sections)).save(f'{out}/{lod}_{skin}.png')
        say(lod, len(look.skins), 'textures,', ', '.join(f'{c.mask.mean():.0%}' for c in canvas.values()), 'used')
        save(lod, lod)
    np.savez(f'{out}/bind.npz', pose=np.array(true_pose))
    json.dump(dict(look=name, object=look.object, levels=report, pieces=left, dropped=round(1 - len(hf) / whole, 4)), open(f'{out}/report.json', 'w'), indent=1)
    say('done')


if __name__ == '__main__':
    main()
