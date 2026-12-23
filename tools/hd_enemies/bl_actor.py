"""Blender helpers of the enemy pipeline: textures, original actors as posed meshes, a sheet camera.

Runs inside Blender (tools/hd_enemies/blender.sh). Actor models are z up, as Blender is; the engine stands them up."""
import csv, math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, numpy as np
import rom_actor
from rom_actor import NO_TEXTURE

DATA = os.environ.get('HD_ENEMIES_DATA', '/mnt/nas/Development/turok/run-data/hd-enemies')
_sets, _mats = {}, {}


def texture_sets():
    if not _sets:
        for r in csv.DictReader(open(f'{DATA}/tex/index.tsv'), delimiter='\t'):
            if r['nbmp']:
                _sets[int(r['set'])] = {k: int(r[k]) for k in ('fmt', 'w', 'h', 'nbmp', 'npal')}
    return _sets


def texture_pixels(texset, frame):
    """The N64 image the engine draws for this frame, h x w x 4 uint8, top row first."""
    t = texture_sets()[texset]
    b, p = frame % t['nbmp'], frame % t['npal'] if t['npal'] else 0
    a = np.fromfile(f'{DATA}/tex/{texset:04d}_{b:02d}_{p:02d}.rgba', np.uint8)
    return a.reshape(t['h'], t['w'], 4)


def image(name, px):
    im = bpy.data.images.new(name, px.shape[1], px.shape[0], alpha=True)
    im.pixels.foreach_set((px[::-1].astype(np.float32) / 255).ravel())
    im.pack()
    return im


def section_material(s, frame):
    key = (s.texset, frame if s.texset != NO_TEXTURE else 0, s.flags, tuple(s.color), tuple(s.black))
    if key in _mats:
        return _mats[key]
    m = bpy.data.materials.new(str(key))
    m.use_nodes = True
    m.use_backface_culling = not s.flags & rom_actor.TWO_SIDED
    nt = m.node_tree
    bsdf = nt.nodes['Principled BSDF']
    bsdf.inputs['Roughness'].default_value = 1
    bsdf.inputs['Specular IOR Level'].default_value = 0
    if s.texset != NO_TEXTURE:
        tx = nt.nodes.new('ShaderNodeTexImage')
        px = texture_pixels(s.texset, frame)
        if s.flags & rom_actor.PSEUDO:          # black colour .. colour, by the texel
            t = px[..., :3] / 255.0
            px = px.copy()
            px[..., :3] = (np.array(s.black[:3]) * (1 - t) + np.array(s.color[:3]) * t).astype(np.uint8)
        tx.image = image(f'{s.texset}_{frame}', px)
        tx.extension = 'MIRROR' if s.flags & rom_actor.MIRROR else 'REPEAT'
        nt.links.new(tx.outputs['Color'], bsdf.inputs['Base Color'])
        if s.flags & (rom_actor.MASK | rom_actor.TRANSPARENT):
            nt.links.new(tx.outputs['Alpha'], bsdf.inputs['Alpha'])
            m.blend_method = 'CLIP'
    else:
        bsdf.inputs['Base Color'].default_value = [(c / 255) ** 2.2 for c in s.color[:3]] + [1]
    if s.flags & rom_actor.SELF_ILLUM:
        for l in list(nt.links):
            if l.to_socket == bsdf.inputs['Base Color']:
                nt.links.new(l.from_socket, bsdf.inputs['Emission Color'])
        bsdf.inputs['Emission Strength'].default_value = 1
    _mats[key] = m
    return m


def section_uv(s):
    """Texture-space uv (0..1 per tile), as turokMaterialFromSection scales the stored s10.5 coordinates."""
    t = texture_sets().get(s.texset)
    if not t:
        return np.zeros((len(s.uv), 2))
    uv = s.uv.astype(float) * np.array(s.mult) / 65536.0 / 32.0
    return uv / np.array([t['w'], t['h']])


def part_mesh(name, sections, frame):
    me = bpy.data.meshes.new(name)
    pos = np.concatenate([s.pos for s in sections]).astype(float)
    base, tris, uvs, mats, nrm = 0, [], [], [], []
    for i, s in enumerate(sections):
        tris.append(s.tris.astype(int) + base)
        base += len(s.pos)
        uv = section_uv(s)
        uv[:, 1] = 1 - uv[:, 1]
        uvs.append(uv[s.tris].reshape(-1, 2))
        nrm.append(s.normal[s.tris].reshape(-1, 3) / 127.0)
        mats += [i] * len(s.tris)
        me.materials.append(section_material(s, frame))
    me.from_pydata(pos.tolist(), [], np.concatenate(tris).tolist())
    me.polygons.foreach_set('material_index', mats)
    me.uv_layers.new(name='uv').data.foreach_set('uv', np.concatenate(uvs).ravel())
    me.polygons.foreach_set('use_smooth', [True] * len(mats))
    n = np.concatenate(nrm)
    if len(me.loops) == len(n):
        me.use_auto_smooth = True
        me.normals_split_custom_set(n.tolist())
    return me


def original(actor, model_of, frame_of, name='orig'):
    """One object per node. model_of(node) and frame_of(node) are the engine's model and texture indices."""
    out = []
    for n in range(len(actor.nodes)):
        ss = [s for s in actor.part(n, model_of(n)) if len(s.tris)]
        ob = bpy.data.objects.new(f'{name}_{n}', part_mesh(f'{name}_{n}', ss, frame_of(n)) if ss else None)
        bpy.context.scene.collection.objects.link(ob)
        out.append(ob)
    return out


def body_extent(actor, pose, model_of):
    """Corners of the posed actor without its see-through parts (laser beams, muzzle flashes)."""
    skip = rom_actor.TRANSPARENT | rom_actor.SHADE_ALPHA
    p = np.concatenate([np.c_[s.pos, np.ones(len(s.pos))] @ pose[n] for n in range(len(actor.nodes))
                        for s in actor.part(n, model_of(n)) if not s.flags & skip and len(s.pos)])[:, :3]
    return p.min(0), p.max(0)


def cell(centre, middle, scale, turn):
    """Column-vector matrix that puts model point `middle` at `centre`, scaled and turned about the vertical axis."""
    from mathutils import Matrix
    return (Matrix.Translation(centre) @ Matrix.Rotation(turn, 4, 'Z') @ Matrix.Scale(scale, 4)
            @ Matrix.Translation([-float(v) for v in middle]))


def place(objects, pose, to_world):
    """Row-vector node matrices onto the objects."""
    from mathutils import Matrix
    for ob, m in zip(objects, pose):
        ob.matrix_world = to_world @ Matrix(np.asarray(m).T.tolist())


def sheet_scene(width, height, centre, span_x, engine='BLENDER_EEVEE'):
    """An orthographic front view (looking along +y) that covers span_x units around centre."""
    s = bpy.context.scene
    s.render.engine = engine
    s.render.resolution_x, s.render.resolution_y = width, height
    s.view_settings.view_transform = 'Standard'
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = max(span_x, span_x * height / width)
    cam.data.clip_end = 1e6
    cam.location = (centre[0], centre[1] - 1e4, centre[2])
    cam.rotation_euler = (math.pi / 2, 0, 0)
    s.collection.objects.link(cam)
    s.camera = cam
    for rot, e in (((0.9, 0.2, 0.5), 3.0), ((1.2, 0, -1.0), 1.2)):
        l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
        l.data.energy = e
        l.rotation_euler = rot
        s.collection.objects.link(l)
    s.world = bpy.data.worlds.new('w')
    s.world.use_nodes = True
    s.world.node_tree.nodes['Background'].inputs[0].default_value = (0.35, 0.37, 0.4, 1)
    s.world.node_tree.nodes['Background'].inputs[1].default_value = 0.8


def clear():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    _mats.clear()


def render(path):
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def args():
    return sys.argv[sys.argv.index('--') + 1:]
