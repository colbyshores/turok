"""One of Turok's hands on a weapon, as the player sees it. blender.sh build_hand.py <look>

A hand is one open shell of 24 to 80 triangles, drawn without its far side and fixed to one node of the weapon. So there is
nothing to weld and nothing to skin: the shell is rounded along its own normals, the fingers, sinews and folds its picture paints
are raised from the surface, and its open edges stay exactly where they were, so it still meets the weapon and the edge of the
screen. The weapon itself is not touched. Writes the same files as build_actor.py, and sheets/<look>/turn.png with check.json."""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, numpy as np
from mathutils import Matrix
from PIL import Image
from scipy.spatial import cKDTree
import bl_actor as B, looks, rom_actor, weld
from build_actor import mesh_normals, paint_relief, sample_texture


def joined(tri, extra):
    """Corners at one place become one vertex: (places, triangles, extra averaged over the corners)."""
    _, first, i = np.unique(np.round(tri.reshape(-1, 3), 2), axis=0, return_index=True, return_inverse=True)
    i = i.reshape(-1)
    out = np.zeros((len(first), extra.shape[-1]))
    np.add.at(out, i, extra.reshape(-1, extra.shape[-1]))
    return tri.reshape(-1, 3)[first], i.reshape(-1, 3), out / np.bincount(i)[:, None]


def rim(f):
    """The vertices on the open edges."""
    e, n = np.unique(np.sort(np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1), axis=0, return_counts=True)
    return np.unique(e[n == 1])


def sleeve(v, f, n, uv, corners, longer=0.15):
    """The forearm goes on past the end of the original's, which a swing brings into view: its open end, drawn out straight.
    corners: the original's vertices, which crowd at the fingers."""
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    at = np.concatenate([uv[:, [0, 1]], uv[:, [1, 2]], uv[:, [2, 0]]])
    _, i, c = np.unique(np.sort(e, 1), axis=0, return_inverse=True, return_counts=True)
    e, at = e[c[i.ravel()] == 1], at[c[i.ravel()] == 1]
    way = np.linalg.svd(v - v.mean(0), full_matrices=False)[2][0]
    t = v @ way
    end = max((t.min(), t.max()), key=lambda x: abs(x - (corners @ way).mean()))
    arm = v[np.abs(t - end) < 0.45 * np.ptp(t)]
    way = np.linalg.svd(arm - arm.mean(0), full_matrices=False)[2][0]                               # the forearm's own line
    way = way if way @ (arm.mean(0) - v.mean(0)) > 0 else -way
    t = v @ way
    near = t[e].min(1) > t.max() - 0.15 * np.ptp(t)
    across = np.abs(t[e[:, 0]] - t[e[:, 1]]) < 0.7 * np.linalg.norm(v[e[:, 0]] - v[e[:, 1]], axis=1)     # not the slit along the arm
    e, at = e[near & across], at[near & across]
    old = np.unique(e)
    new = np.zeros(len(v), int)
    new[old] = len(v) + np.arange(len(old))
    a, b = e.T
    v = np.concatenate([v, v[old] + way * longer * np.ptp(t)])
    f = np.concatenate([f, np.c_[b, a, new[a]], np.c_[b, new[a], new[b]]])
    p, q = at[:, 0], at[:, 1]
    return v, f, np.concatenate([n, n[old]]), np.concatenate([uv, np.stack([q, p, p], 1), np.stack([q, p, q], 1)])


def main():
    name = B.args()[0]
    look = looks.LOOKS[name]
    out, sheets = f'{B.DATA}/build/{name}', f'{B.DATA}/sheets/{name}'
    os.makedirs(out, exist_ok=True)
    os.makedirs(sheets, exist_ok=True)
    B.clear()
    actor = rom_actor.Actor(f'{B.DATA}/rom/obj_{look.object:04d}.bin')
    pose = look.bind(actor)
    node, s = next((n, s) for n in range(len(actor.nodes)) for s in look.part(actor, n) if look.is_body(n, s))
    m = pose[node]
    tri = (s.pos[s.tris] @ m[:3, :3] + m[3, :3]).astype(float)
    nrm = weld.unit(s.normal[s.tris].astype(float)) @ m[:3, :3]
    at, f0, mean = joined(tri, nrm)                        # one normal a place, or the rounded faces would part there
    uv0 = B.section_uv(s)[s.tris]
    # each level cuts every triangle into cuts x cuts; the fine one is a multiple of the coarse one, so that its vertices, with
    # their relief, normals and texture coordinates, are the coarse one's too
    coarse = max(1, round(np.sqrt(look.levels['close'][0] / len(tri))))
    fine = coarse * round(np.sqrt(look.levels['pc'][0] / len(tri)) / coarse)

    def cut(level):
        p, _, uv = weld.pn_tessellate(tri, weld.unit(mean)[f0], uv0, level)
        v, f, uv_at = joined(p, uv)
        good = np.linalg.norm(np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]]), axis=1) > 1e-6
        return v, f[good], uv[good], uv_at

    v, f, uv, uv_at = cut(fine)
    smooth = v.copy()
    edge = cKDTree(v[rim(f)]).query(v)[0]
    lum = sample_texture(s.texset, 0, bool(s.flags & rom_actor.MIRROR), uv_at)[:, :3] @ [0.3, 0.59, 0.11]
    v = paint_relief(v, f, lum, look.relief * np.clip(edge / (3 * look.relief), 0, 1), *look.relief_steps)
    n = mesh_normals(v, f)

    lo, hi = uv.reshape(-1, 2).min(0), uv.reshape(-1, 2).max(0)       # the part of the image the hand uses fills the texture
    report = {}
    for lod, level in (('pc', fine), ('close', coarse)):
        vv, ff, uu, _ = cut(level)
        near = cKDTree(smooth).query(vv)[1]
        vv, uu = v[near], (uu - lo) / (hi - lo)
        nn = n[near]
        if look.sleeve:
            vv, ff, nn, uu = sleeve(vv, ff, nn, uu, at)
        size = look.texture_size[lod][0]
        r, c = np.divmod(np.arange(size * size), size)
        px = sample_texture(s.texset, 0, bool(s.flags & rom_actor.MIRROR), lo + (np.c_[c, r] + 0.5) / size * (hi - lo))[:, :3]
        q = np.c_[c, r, np.zeros(size * size)] / size * 60
        px *= (1 + 0.03 * looks.noise3(q, 1.1) + 0.02 * looks.noise3(q, 0.45, 1))[:, None]
        Image.fromarray(np.clip(px, 0, 255).astype(np.uint8).reshape(size, size, 3)).save(f'{out}/{lod}_body0.png')
        bone = np.full(len(vv), node)
        np.savez(f'{out}/{lod}.npz', texture=lod, v=vv, f=ff, n=nn, a=bone, b=bone, w=np.zeros(len(vv)), group=np.zeros(len(ff), int), uv=uu)
        fn = np.cross(vv[ff[:, 1]] - vv[ff[:, 0]], vv[ff[:, 2]] - vv[ff[:, 0]])
        area = np.linalg.norm(fn, axis=1)
        report[lod] = dict(triangles=len(ff), original=len(tri), open_edge=len(rim(ff)), flipped=round(float(area[(fn * nn[ff].sum(1)).sum(1) < 0].sum() / area.sum()), 4),
                           farthest_from_original=round(float(cKDTree(weld.surface_samples(tri, 0.5)[0]).query(vv)[0].max()), 2),
                           size=round(float(np.linalg.norm(np.ptp(vv, 0))), 1))
        print(name, lod, report[lod], flush=True)
    np.savez(f'{out}/bind.npz', pose=np.array(pose))
    json.dump(dict(look=name, object=look.object, levels=report, pieces=1, dropped=0), open(f'{out}/report.json', 'w'), indent=1)
    json.dump(report, open(f'{sheets}/check.json', 'w'), indent=1)

    B.clear()                                              # original, PC, 3DS: from six sides
    mid, scale = (tri.reshape(-1, 3).min(0) + tri.reshape(-1, 3).max(0)) / 2, 0.92 / report['pc']['size']
    for c in range(6):
        for row in range(3):
            where = B.cell((c, 0, -row), mid, scale, (0.4, 1.6, 2.7, 3.7, 4.7, 5.7)[c])
            if row == 0:
                me = B.part_mesh('h', [s], 0)
                where = where @ Matrix(m.T.tolist())
            else:
                z = np.load(f'{out}/{("pc", "close")[row - 1]}.npz')
                me = bpy.data.meshes.new('h')
                me.from_pydata(z['v'].tolist(), [], z['f'].tolist())
                mat = bpy.data.materials.new('h')
                mat.use_nodes, mat.use_backface_culling = True, True
                t = mat.node_tree.nodes.new('ShaderNodeTexImage')
                t.image = bpy.data.images.load(f'{out}/{z["texture"]}_body0.png')
                b = mat.node_tree.nodes['Principled BSDF']
                b.inputs['Roughness'].default_value, b.inputs['Specular IOR Level'].default_value = 1, 0
                mat.node_tree.links.new(t.outputs['Color'], b.inputs['Base Color'])
                me.materials.append(mat)
                me.polygons.foreach_set('use_smooth', [True] * len(z['f']))
                q = z['uv'].copy()
                q[..., 1] = 1 - q[..., 1]
                me.uv_layers.new(name='uv').data.foreach_set('uv', q.ravel())
                me.use_auto_smooth = True
                me.normals_split_custom_set_from_vertices(z['n'].tolist())
            ob = bpy.data.objects.new('h', me)
            bpy.context.scene.collection.objects.link(ob)
            ob.matrix_world = where
    B.sheet_scene(420 * 6, 420 * 3, (2.5, 0, -1), 6)
    B.render(f'{sheets}/turn.png')


main()
