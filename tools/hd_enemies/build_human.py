"""The human's body as one welded skin. blender.sh build_human.py <out dir> [stage]"""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import bl_actor as B, human as H, rom_actor, weld
from rom_actor import NO_TEXTURE

BODY_SETS = {862, 863, 864, 865, 866, 868, 741}         # skin and clothes; every other set is gear


def axis(ax, deg):
    a = math.radians(deg)
    q = np.zeros(4)
    q['xyz'.index(ax)], q[3] = math.sin(a / 2), math.cos(a / 2)
    return rom_actor.quat_matrix(q)


def bind_pose(actor):
    """The idle stance with the arms lifted off the hips and the knees eased: nothing touches that is not joined."""
    anim = next(a for a in actor.anims if a.type == 0)
    base = actor.pose(anim, 0)
    turn = {H.LUPARM: ('y', -28), H.RUPARM: ('y', 28)}
    out = [None] * len(base)
    for n in actor.order:
        par = actor.parent[n]
        local = base[n] if par < 0 else base[n] @ np.linalg.inv(base[par])
        m = local if par < 0 else local @ out[par]
        if n in turn:                                    # about the joint, in actor space
            r = np.eye(4)
            r[:3, :3] = axis(*turn[n])
            c = m[3, :3].copy()
            m = m.copy()
            m[3, :3] = 0
            m = m @ r
            m[3, :3] = c
        out[n] = m
    return out


def shells(actor, pose, model_of, want, level=4):
    out = []
    for n in range(len(actor.nodes)):
        ps, ns, us, ss, fs = [], [], [], [], []
        for i, s in enumerate(actor.part(n, model_of(n))):
            if not len(s.tris) or not want(n, s):
                continue
            p, nn, uv = weld.pn_tessellate(s.pos[s.tris].astype(float), s.normal[s.tris].astype(float), B.section_uv(s)[s.tris], level)
            fs.append(s.pos[s.tris] @ pose[n][:3, :3] + pose[n][3, :3])
            ps.append(p @ pose[n][:3, :3] + pose[n][3, :3])
            ns.append(nn @ pose[n][:3, :3])
            us.append(uv)
            ss.append(np.full(len(p), i))
        if ps:
            out.append(weld.Shell(n, np.concatenate(ps), np.concatenate(us), np.concatenate(ns), np.concatenate(ss), np.concatenate(fs)))
    return out


def mesh_object(name, v, f, smooth=True):
    import bpy
    me = bpy.data.meshes.new(name)
    me.from_pydata(v.tolist(), [], f.tolist())
    me.polygons.foreach_set('use_smooth', [smooth] * len(f))
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


if __name__ == '__main__':
    out = B.args()[0]
    os.makedirs(out, exist_ok=True)
    actor = rom_actor.Actor(f'{B.DATA}/rom/obj_0476.bin')
    model = H.model(5, 5, 5, 0)
    pose = bind_pose(actor)
    t = time.time()
    parts = shells(actor, pose, model, lambda n, s: s.texset in BODY_SETS)
    allp = np.concatenate([s.tri.reshape(-1, 3) for s in parts])
    grid = weld.Grid(allp.min(0) - 6, allp.max(0) + 6, 0.6)
    fields = [weld.shell_distance(grid, s.tri, s.flat, 5.0, 0.5) for s in parts]
    print('grid', grid.shape, 'shells', [s.node for s in parts], 'height', np.ptp(allp, 0).round(1), f'{time.time() - t:.1f}s', flush=True)
    field = weld.weld(grid, fields, 2.5, 0.8)
    v, f = weld.extract(grid, field)
    v, f, pieces = weld.largest_piece(v, f)
    print('welded', len(v), 'vertices', len(f), 'triangles', pieces, 'pieces', f'{time.time() - t:.1f}s', flush=True)
    np.savez(f'{out}/body_high.npz', v=v, f=f, pose=np.array(pose))
    B.clear()
    lo, hi = allp.min(0), allp.max(0)
    size = float(hi[2] - lo[2])
    for i, turn in enumerate((0.0, 0.9, math.pi, 2.4)):
        at = B.cell((i * 0.75, 0, 0), (lo + hi) / 2, 0.92 / size, turn)
        B.place(B.original(actor, model, H.texture(5, 3), f'o{i}'), pose, at)
        ob = mesh_object(f'n{i}', v, f)
        ob.matrix_world = B.cell((i * 0.75 + 3.0, 0, 0), (lo + hi) / 2, 0.92 / size, turn)
    B.sheet_scene(2000, 420, (0.75 * 3.5, 0, 0), 6.0)
    B.render(f'{out}/weld.png')
