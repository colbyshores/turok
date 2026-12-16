#!/usr/bin/env python3
"""Build the animated 3DS HOME Menu banner: the Turok intro's zoom to the logo (0:35-0:38).

    banner/setup_tools.sh                                   # once: pycgfx @ 6c2e0cd + venv
    banner/tools/dump_scene.sh /tmp/turok_bnr/dump3         # (TUROK_WIN_W=1200 TUROK_WIN_H=480) engine scene
    python3 banner/tools/bake_scene.py <dump> banner/build/scene    # stage 1: scene (cached)
    python3 banner/tools/build_atlas.py banner/build/scene          #          atlas (cached)
    banner/.tools/venv/bin/python banner/build_banner.py --rig A [--pitch off] [--out DIR]   # stage 2

Stage 2 only places the cached scene and writes the motion, so a rig or a pitch fallback is a
stage-2 flag and never a scene rebuild:
  --rig A   Z-dolly: the scene bone translates along Z (and Y) exactly as the game camera moves, at
            depth scale K, so HOME's near/far (26.5/1000) are the game's 27/1024. Exact parallax;
            the bone is off the turn axis during the push (returns to the origin for the hold).
  --rig B   origin-pinned: the bone only scales, pitches and moves along Y (bones stay at the
            origin). Exact for what the final camera sees; the objects the camera flies past are
            baked pushed back and enlarged per object so they are not lost behind HOME's near
            plane (approximate fly-by).
  --pitch off   no X rotation keys (the handoff's fallback if billboard-5 pitch is ignored).
The burst sound and roar are mixed by tools/make_audio.py into the CWAV.
"""
import argparse, json, math, os, pickle, shutil, subprocess, sys
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(HERE, 'tools'))
sys.path.insert(0, os.path.join(HERE, '.tools', 'pycgfx'))

import banner_map as bm, gamecam as gc   # noqa: E402

# ─── timeline (seconds) ────────────────────────────────────────────────────
T_START = 0.352          # game zoom stage time at the approved first frame f_0045 (timing_fit.py)
T_PUSH = 1.0 - T_START   # banner time at which the push ends (stage 1.0: shake, burst, sound)
FPS = 60                 # pycgfx's frame rate convention
HOLD_FRAMES = 36057      # play once, hold ~10 min (Forsaken / MDK v3, approved on hardware)
NOVCOL = os.environ.get('NOVCOL') == '1'   # hardware bisect: no vertex-colour stream, texture-only TEV
COLFLOAT = os.environ.get('COLFLOAT') == '1'   # hardware bisect: float32 colour stream instead of u8
STEP_EPS = 1.0 / 4096    # a held value changes in 1/4096 frame (MDK v3: no gap whatever the interpolation)

# ─── placement ────────────────────────────────────────────────────────────
K = 1000.0 / 1024.0      # banner units per game unit at the final pose (HOME far 1000 = game far 1024)
PASSBY_Z = 28.0          # rig B: objects entirely nearer than this to the final eye are fly-bys
SKY_DEPTH = 995.0        # sky backdrop, just inside HOME's far plane
SKY_TEX = (128, 64)

CGFX_LIMIT = 0x80000
ON_AXIS_BONES = {'logo'}   # rig S: the logo scales in about a point ON the turn axis (Forsaken's title bone)
LIMITS = dict(meshes=8, bones=8, members=4, tex=458752)
OUT_DEFAULT = os.path.join(HERE, 'build')


def ease_none(x):
    return x


# ─── motion ───────────────────────────────────────────────────────────────
# The camera shake after the impact (CCamera__SetShakeY(20) at stage 1.0). The engine's CShake__Update
# advances by frame_increment, so the displayed sequence depends on the N64's frame timing, which is
# irregular here. The trigger time is the engine's (stage 1.0 = banner T_PUSH); the per-frame offsets are
# the ones the reference shows: eye-Y translation (world units, no re-aim) fitted per unique reference
# frame by tools/timing_fit-style NCC against the engine scene (confidence >= 0.5; the burst hides the
# frame after 0.94 s, so the shake is let settle to 0). (banner time s, eye dy)
SHAKE_REF = [(0.667, 40.0), (0.700, -30.0), (0.734, 0.0), (0.767, 25.0), (0.801, -30.0), (0.834, 0.0),
             (0.867, 0.0), (0.901, 25.0), (0.934, -10.0), (0.967, -10.0), (1.001, 0.0)]
FRAME_REF = 1001.0 / 30000.0   # the reference shows each N64 frame for one 29.97 Hz video frame here


def motion_keys(rig, pitch, mp):
    """(t_seconds, scale, rot_x, ty, tz) keys for the scene bone: 60 Hz during the push, then the shake
    as held values (each starts half a reference frame before its timestamp, changes in 1/4096 frame)."""
    keys = []
    n = int(round(T_PUSH * FPS))
    for i in range(n + 1):
        t = i / FPS if i < n else T_PUSH
        keys.append((t,) + pose(rig, pitch, mp, T_START + t))
    base = pose(rig, pitch, mp, 1.0)
    prev = keys[-1]
    for ts, dy in SHAKE_REF:
        t0 = ts - FRAME_REF / 2
        p = (base[0], base[1], base[2] - mp.k * bm.A * dy, base[3])
        keys.append((t0 - STEP_EPS / FPS,) + prev[1:])
        keys.append((t0,) + p)
        prev = (t0,) + p
    return keys


def pose(rig, pitch, mp, tau):
    shake_y = 0.0
    if rig == 'B':
        s, rx, ty = mp.motion(tau, shake_y, pitch)
        return (s, rx, ty, 0.0)
    # rig A: the exact transform with no scale: R about the HOME eye after the translation delta
    b = min(max(tau, 0.0), 1.0)
    eye = gc.eye_at(b, shake_y)
    D = eye - bm.EYE_F
    f = gc.FOCUS - eye
    theta = math.atan2(-f[1], f[2])
    phi = math.atan(bm.A * math.tan(theta)) if pitch else 0.0
    delta = np.array([0.0, -mp.k * bm.A * D[1], mp.k * D[2]])
    R = bm.rot_x(phi)
    T = bm.C + R @ (delta - bm.C)
    return (1.0, phi, float(T[1]), float(T[2]))


# ─── rig S (owner's alternative, 2026-12-15): the final pose held still, the logo enters ─────────────
# The jungle is the final camera pose, never animated (all real 3-D geometry, so it keeps its stereo
# depth). The logo is its own billboard bone ON THE TURN AXIS, at the point where the HOME camera's ray
# through the logo's centre crosses z = 0, so a scale about the bone grows the logo out of its own centre
# and nothing ever leaves the axis. A fade is not possible (the HOME Menu ignores material/alpha
# animation, Forsaken tests 3-6), so the logo SCALES in, the way Forsaken's title enters on hardware. Its
# rest pose is full size: if the HOME Menu ignored the animation the logo would simply be there.
LOGO_OBJS = set(range(43, 64))   # bake_scene draw ids of the logo (final-eye depth 165-183, y 45-120)
T_LOGO, T_LOGO_IN = 0.40, 0.50   # enters with the roar (+0.40 s), ease-out over 0.5 s
SCALE_START = 0.001


LOGO_OVAL = 0.82   # every logo vertex must lie inside this fraction of the HOME oval (owner: TUROK must fit)


def logo_shift(pts, dy, d0):
    """Move a flat, layered logo down by the SAME screen amount at every depth (a world shift of dy at the
    centre depth d0, scaled by each point's depth), so layers keep their relative alignment."""
    out = pts.copy()
    out[:, 1] += dy * (bm.C[2] - pts[:, 2]) / d0
    return out


def logo_fit(rel, pivot):
    """Largest scale <= 1 about the pivot, with the least downward screen shift, that keeps the whole logo
    inside the HOME oval. Returns (scale, dy); dy is the world shift at the logo's centre depth."""
    t15 = math.tan(math.radians(15.0))
    d0 = bm.C[2] - (rel.reshape(-1, 3) + pivot)[:, 2].mean()
    for s in np.arange(1.0, 0.3, -0.01):
        for dy in np.arange(0.0, -60.0, -0.5):
            p = logo_shift(rel.reshape(-1, 3) * s + pivot, dy, d0)
            d = bm.C[2] - p[:, 2]
            sx = p[:, 0] / (d * t15 * 5.0 / 3.0)
            sy = (p[:, 1] - 1.0) / (d * t15)
            if np.sqrt(sx ** 2 + sy ** 2).max() <= LOGO_OVAL:
                print('rig S: logo fit scale %.2f, screen shift = %.1f world at centre depth' % (s, dy))
                return float(s), float(dy), float(d0)
    raise SystemExit('logo cannot fit the oval')


LOGO_RANK = {o: o - 43 for o in LOGO_OBJS}
LOGO_RANK.update({43: 10})   # the subtitle plate paints over the TUROK shadow in the game; lettering over the plate
LOGO_RANK.update({o: o - 43 + 10 for o in range(53, 64)})
LOGO_DEPTH_STEP = 0.004   # per draw id, along the camera ray: the engine paints the logo in draw order


def rig_s(A, q, classes):
    # The logo's draws are flat layers the engine paints back to front by draw id, with no z-buffer. Here depth
    # decides, so push each later draw a hair toward the HOME camera along its own ray (screen position unchanged).
    q = dict(q)
    for c, _ in classes:
        sel = np.isin(A[c]['obj'], list(LOGO_OBJS))
        if sel.any():
            rank = np.array([LOGO_RANK[int(o)] for o in A[c]['obj'][sel]], float)
            lam = (1.0 - LOGO_DEPTH_STEP * rank)[:, None, None]
            qc = q[c].copy()
            qc[sel] = bm.C + (qc[sel] - bm.C) * lam
            q[c] = qc
    pts = np.concatenate([q[c][np.isin(A[c]['obj'], list(LOGO_OBJS))].reshape(-1, 3) for c, _ in classes])
    cen = (pts.min(0) + pts.max(0)) / 2
    t = bm.C[2] / (bm.C[2] - cen[2])
    pivot = np.array([0.0, 1 + (cen[1] - 1) * t, 0.0])
    fit, dy, d0 = logo_fit(pts - pivot, pivot)
    scene, logo = [], []
    for c, mn in classes:
        sel = np.isin(A[c]['obj'], list(LOGO_OBJS))
        if (~sel).any():
            scene.append((mn, indexed(q[c][~sel], A[c]['uv'][~sel], A[c]['col'][~sel])))
        if sel.any():
            logo.append((mn, indexed(logo_shift((q[c][sel].reshape(-1, 3) - pivot) * fit + pivot, dy, d0).reshape(-1, 3, 3) - pivot, A[c]['uv'][sel], A[c]['col'][sel])))
    nodes_spec = [('sky', [('sky_mat', sky_quad())], (0, 0, 0)), ('scene', scene, (0, 0, 0)),
                  ('logo', logo, tuple(pivot))]
    keys = [(0.0, SCALE_START, 0.0, 0.0, 0.0), (T_LOGO, SCALE_START, 0.0, 0.0, 0.0)]
    n = int(round(T_LOGO_IN * 30))
    for i in range(1, n + 1):
        x = i / n
        keys.append((T_LOGO + T_LOGO_IN * x, SCALE_START + (1 - SCALE_START) * (1 - (1 - x) ** 3), 0.0, 0.0, 0.0))
    print('rig S: logo pivot on the turn axis at y = %.3f (logo centre %s)' % (pivot[1], np.round(cen, 2)))
    return nodes_spec, {'logo': keys}, keys


# ─── geometry ─────────────────────────────────────────────────────────────
def place(rig, A, mp):
    """Banner rest positions for every class; rig B pushes the fly-by objects back."""
    out = {}
    for c in ('ground', 'A', 'B'):
        pos = A[c]['pos'].reshape(-1, 3)
        q = mp.rest(pos).reshape(-1, 3, 3)
        if rig == 'B' and os.environ.get('RIGB_WARP') == '1':
            q = passby_warp(A[c], q, mp)
        out[c] = q
    return out


def passby_warp(cls, q, mp):
    """Rig B: an object the camera flies past (entirely nearer than PASSBY_Z to the final eye) is moved
    back along the view axis by c and enlarged laterally by m about the axis, so the origin-pinned rig
    (depths x s) keeps it in front of HOME's near plane and matches its true size at the moment it is
    largest while still in front of that plane."""
    q = q.copy()
    zf = cls['pos'][..., 2] - bm.EYE_F[2]
    for o in np.unique(cls['obj']):
        sel = cls['obj'] == o
        z = zf[sel]
        if z.max() >= PASSBY_Z:
            continue
        zmin, zmax = z.min(), z.max()
        # visible until it passes the game's near plane: D_end = 16 - zmax; the exact rig puts HOME's
        # near plane at 26.5/K + 0.5917 D game units, so push back by c to stay in front until then
        d_end = max(16.0 - zmax, 0.0)
        c = 26.5 / mp.k - zmin - (1 - 26.5 / bm.C[2]) * d_end + 4.0
        c = max(c, 0.0)
        dref = (zmin + zmax) / 2 + d_end + 40.0       # true depth at the reference moment
        m = (dref + c) / dref
        pts = q[sel].reshape(-1, 3)
        pts[:, 2] -= mp.k * c
        pts[:, 0] *= m
        pts[:, 1] = 1 + (pts[:, 1] - 1) * m
        q[sel] = pts.reshape(-1, 3, 3)
    return q


def indexed(pos, uv, col):
    """Triangle soup -> unique vertices + indices."""
    rows = np.concatenate([pos.reshape(-1, 3), uv.reshape(-1, 2), np.round(col.reshape(-1, 4) * 255)], 1)
    rows = np.round(rows, 5)
    u, inv = np.unique(rows, axis=0, return_inverse=True)
    return (u[:, :3].astype(np.float32), u[:, 3:5].astype(np.float32),
            np.clip(u[:, 5:9], 0, 255).astype(np.uint8), inv.reshape(-1).astype(np.uint16))


# ─── sky ──────────────────────────────────────────────────────────────────
def sky_quad():
    hh = SKY_DEPTH * math.tan(bm.VFOV / 2) * 1.03
    hw = hh * bm.ASPECT
    z = bm.C[2] - SKY_DEPTH
    pos = np.array([[-hw, 1 - hh, z], [hw, 1 - hh, z], [hw, 1 + hh, z], [-hw, 1 + hh, z]], np.float32)
    uv = np.array([[0, 1], [1, 1], [1, 0], [0, 0]], np.float32)
    col = np.full((4, 4), 255, np.uint8)
    idx = np.array([0, 1, 2, 0, 2, 3], np.uint16)
    return pos, uv, col, idx


# ─── glTF ─────────────────────────────────────────────────────────────────
class Bin:
    def __init__(self):
        self.data = bytearray(); self.views = []; self.accessors = []

    def add(self, arr, comp, typ, target=None, minmax=False, normalized=False):
        while len(self.data) % 4:
            self.data.append(0)
        raw = np.ascontiguousarray(arr).tobytes()
        self.views.append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(raw), **({"target": target} if target else {})})
        self.data += raw
        acc = {"bufferView": len(self.views) - 1, "componentType": comp, "count": int(arr.shape[0]), "type": typ}
        if normalized:
            acc["normalized"] = True
        if minmax:
            acc["min"] = [float(x) for x in np.atleast_2d(arr).min(0)]
            acc["max"] = [float(x) for x in np.atleast_2d(arr).max(0)]
        self.accessors.append(acc)
        return len(self.accessors) - 1


def quat_x(a):
    return [math.sin(a / 2), 0.0, 0.0, math.cos(a / 2)]


def write_gltf(out, nodes_spec, anims):
    """nodes_spec: [(name, [(material, (pos, uv, col, idx))], translation)]; anims: {name: keys} with keys
    (t, scale, rot_x, ty, tz) applied as scale / rotation / translation (translation = rest + (0, ty, tz))."""
    b = Bin()
    images, textures, materials = [], [], []
    for name, (img, fmt) in TEXTURES.items():
        images.append({"name": name + ('_rgb565' if fmt == 'RGB565' else ''), "uri": name + '.png'})
        textures.append({"source": len(images) - 1, "sampler": 1 if name == 'ground' else 0})
    for mname, (tex, mode, layer) in MATERIALS.items():
        m = {"name": mname, "pbrMetallicRoughness": {"baseColorTexture": {"index": list(TEXTURES).index(tex)},
                                                     "metallicFactor": 0.0, "roughnessFactor": 1.0},
             "extras": {"layer": layer, "mode": mode}}
        if mode == 'blend':
            m["alphaMode"] = "BLEND"
        materials.append(m)
    meshes, nodes = [], []
    for node, plist, trans in nodes_spec:
        P = []
        for mname, (pos, uv, col, idx) in plist:
            attrs = {"POSITION": b.add(pos, 5126, "VEC3", 34962, True),
                     "TEXCOORD_0": b.add(uv, 5126, "VEC2", 34962)}
            if not NOVCOL:
                if COLFLOAT:
                    attrs["COLOR_0"] = b.add((col / 255.0).astype(np.float32), 5126, "VEC4", 34962)
                else:
                    attrs["COLOR_0"] = b.add(col, 5121, "VEC4", 34962, normalized=True)
            P.append({"attributes": attrs,
                      "indices": b.add(idx, 5123, "SCALAR", 34963), "material": list(MATERIALS).index(mname)})
        meshes.append({"name": node, "primitives": P})
        n = {"name": node, "mesh": len(meshes) - 1, "extras": {"billboardMode": 5}}
        if any(trans):
            n["translation"] = [float(x) for x in trans]
        nodes.append(n)
    channels, samplers = [], []
    for node, keys in anims.items():
        si = [n[0] for n in nodes_spec].index(node)
        rest = nodes_spec[si][2]
        ts = np.array([k[0] for k in keys], np.float32).reshape(-1, 1)
        for path, vals, typ in (("scale", [[k[1]] * 3 for k in keys], "VEC3"),
                                ("rotation", [quat_x(k[2]) for k in keys], "VEC4"),
                                ("translation", [[rest[0], rest[1] + k[3], rest[2] + k[4]] for k in keys], "VEC3")):
            samplers.append({"input": b.add(ts, 5126, "SCALAR", minmax=True),
                             "output": b.add(np.array(vals, np.float32), 5126, typ), "interpolation": "LINEAR"})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": si, "path": path}})
    open(os.path.join(out, 'scene.bin'), 'wb').write(b.data)
    doc = {"asset": {"version": "2.0", "generator": "turok banner/build_banner.py"},
           "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes, "meshes": meshes,
           "materials": materials, "textures": textures, "images": images,
           "samplers": [{"magFilter": 9729, "minFilter": 9729, "wrapS": 33071, "wrapT": 33071},
                        {"magFilter": 9729, "minFilter": 9729, "wrapS": 10497, "wrapT": 10497}],
           "buffers": [{"uri": "scene.bin", "byteLength": len(b.data)}],
           "bufferViews": b.views, "accessors": b.accessors,
           "animations": [{"name": "banner", "channels": channels, "samplers": samplers}]}
    path = os.path.join(out, 'scene.gltf')
    json.dump(doc, open(path, 'w'), indent=1)
    return path


TEXTURES = {}    # name -> (float image, 'RGB565'|'RGBA4')
MATERIALS = {}   # name -> (texture name, mode, render layer)


def dither(a, bits):
    """Floyd-Steinberg to the stored bit depths (Forsaken / MDK). a: (h,w,4) 0..255 float."""
    a = a.astype(np.float64).copy()
    h, w, _ = a.shape
    lv = np.array([(1 << x) - 1 for x in bits], float)
    for y in range(h):
        for x in range(w):
            old = a[y, x].copy()
            new = np.round(np.clip(old, 0, 255) / 255 * lv) / lv * 255
            a[y, x] = new
            e = old - new
            if x + 1 < w: a[y, x + 1] += e * 7 / 16
            if y + 1 < h:
                if x > 0: a[y + 1, x - 1] += e * 3 / 16
                a[y + 1, x] += e * 5 / 16
                if x + 1 < w: a[y + 1, x + 1] += e / 16
    return np.clip(np.round(a), 0, 255).astype(np.uint8)


def save_textures(out):
    for name, (img, fmt) in TEXTURES.items():
        a = np.clip(img * 255, 0, 255)
        if fmt == 'RGB565':
            a[..., 3] = 255
            q = dither(a, (5, 6, 5, 8))
        else:
            q = dither(a, (4, 4, 4, 4))
            if name == 'atlasB':   # cutout texels stay exactly 0/15 (no dithered speckle in the mask)
                q[..., 3] = np.where(img[..., 3] > 0.5, 255, np.where(img[..., 3] < 0.02, 0, q[..., 3]))
        Image.fromarray(q, 'RGBA').save(os.path.join(out, name + '.png'))


# ─── pycgfx conversion, patches, validation ───────────────────────────────
def convert(out, gltf_path, keys_count):
    import gltflib
    import main as pycgfx
    from cgfx import swizzler
    from cgfx.mtob import DepthFlag, MTOBFlag
    from cgfx.sobj import BillboardMode
    from cgfx.txob import TextureFormat
    from cgfx.canm import CANMBoneTransform

    _refresh = CANMBoneTransform.refresh_struct

    def _refresh_rotw_absent(self):     # MDK v3: flag the unused rotation-W slot absent
        _refresh(self)
        self.flags = int(self.flags) | 0x400000
    CANMBoneTransform.refresh_struct = _refresh_rotw_absent

    def get_texture(cgfx, gltf, image_id, normal=False):
        image = gltf.model.images[image_id]
        name = image.name
        if name in cgfx.data.textures:
            return cgfx.data.textures[name]
        im = Image.open(os.path.join(out, image.uri)).convert('RGBA')
        for v in im.size:
            if v < 8 or v > 256 or v & (v - 1):
                raise SystemExit('texture %s is %s: not power-of-two 8..256' % (name, im.size))
        fmt = TextureFormat.RGB565 if name.endswith('_rgb565') else TextureFormat.RGBA4
        txob = swizzler.to_txob(im.transpose(Image.Transpose.FLIP_TOP_BOTTOM), fmt)
        txob.name = name
        cgfx.data.textures.add(name, txob)
        return txob
    pycgfx.gltf_get_texture = get_texture

    gltf = gltflib.GLTF.load(gltf_path, load_file_resources=True)
    doc = json.load(open(gltf_path))
    cgfx = pycgfx.convert_gltf(gltf)
    cmdl = cgfx.data.models['COMMON']
    bones = cmdl.skeleton.bones
    for n in doc['nodes']:
        bones[n['name']].billboard_mode = BillboardMode(n['extras']['billboardMode'])
    for m in items(cmdl.meshes):
        m.mesh_node_name = m.name.split('_')[0]
    for mat in doc['materials']:
        mtob = cmdl.materials[mat['name']]
        mtob.flags = MTOBFlag(0)                     # unlit
        tc = mtob.fragment_shader.texture_combiners
        tc[0].src_rgb = 0x003 if NOVCOL else 0x030   # texture0 * primary (vertex) colour
        tc[0].combine_rgb = 0 if NOVCOL else 1
        tc[0].src_alpha = 0x030 if (mat['extras']['mode'] != 'opaque' and not NOVCOL) else 0x003
        tc[0].combine_alpha = 1 if (mat['extras']['mode'] != 'opaque' and not NOVCOL) else 0
        for c in tc[1:]:
            c.src_rgb = c.src_alpha = 0xFFF
            c.combine_rgb = c.combine_alpha = 0
        mode, layer = mat['extras']['mode'], mat['extras']['layer']
        mtob.transluscency_kind = layer
        dop = mtob.fragment_operations.depth_operation
        dop.flags = DepthFlag.TestEnabled | DepthFlag.MaskEnabled
        dop.commands[0].param = (dop.commands[0].param & ~1) | 1
        if mode == 'blend':                           # cutout + blended logo parts: blend, test, write depth
            mtob.fragment_shader.alpha_test.enabled = True
            mtob.fragment_shader.alpha_test.cutoff = 8
    for sh in items(cmdl.shapes):                     # u8 vertex colour is normalized by the stream scale
        for va in items(sh.vertex_attributes):
            if va.usage.name == 'Color' and not COLFLOAT:
                va.scale = 1.0 / 255.0
    canm = cgfx.data.skeletal_animations['COMMON']
    canm.frame_size = HOLD_FRAMES
    canm.looping = True
    data = pycgfx.write(cgfx)
    return cgfx, data, doc


def items(coll):
    if hasattr(coll, 'data') and hasattr(coll.data, 'contents'):
        return list(coll.data.contents)
    return [coll[n] for n in coll]


def validate(cgfx, data, doc):
    errors = []
    cmdl = cgfx.data.models['COMMON']
    if list(cgfx.data.models) != ['COMMON']:
        errors.append('models dict is %s, want [COMMON]' % list(cgfx.data.models))
    if list(cgfx.data.skeletal_animations) != ['COMMON']:
        errors.append('skeletal animation is not named COMMON')
    if list(cgfx.data.material_animations):
        errors.append('material animation present (the HOME Menu ignores it)')
    bones = cmdl.skeleton.bones
    order = [b for b in bones][1:]
    want = [n['name'] for n in doc['nodes']]
    if order != want:
        errors.append('bone order %s != glTF node order %s' % (order, want))
    for n in want:
        b = bones[n]
        if b.parent_id != 0:
            errors.append('bone %s is not a child of the scene root' % n)
        if int(b.billboard_mode) != 5:
            errors.append('bone %s billboard %d, want 5' % (n, int(b.billboard_mode)))
        p = b.position
        if n in ON_AXIS_BONES:
            if abs(p.x) > 1e-6 or abs(p.z) > 1e-6:
                errors.append('bone %s is off the turn axis' % n)
        elif (p.x, p.y, p.z) != (0, 0, 0):
            errors.append('bone %s rest pose is not at the origin' % n)
    for sh in items(cmdl.shapes):
        for ps in items(sh.primitive_sets):
            if ps.skinning_mode != 0:
                errors.append('a shape uses skinning')
        for va in items(sh.vertex_attributes):
            if va.usage.name in ('BoneIndex', 'BoneWeight'):
                errors.append('a shape has bone streams')
    canm = cgfx.data.skeletal_animations['COMMON']
    for name in canm.member_animations_data:
        mb = canm.member_animations_data[name]
        mb.refresh_struct()
        fl = int(mb.flags)
        slots = [mb.scale_x, mb.scale_y, mb.scale_z, mb.rot_x, mb.rot_y, mb.rot_z, None, mb.pos_x, mb.pos_y, mb.pos_z]
        for i, v in enumerate(slots):
            if not isinstance(v, (int, float)) and v is not None:
                continue
            if not fl & (0x10000 << i) and not fl & (0x40 << i):
                errors.append('member %s slot %d has no curve and is neither absent nor constant' % (name, i))
        if int(mb.primitive_type) != 5:
            errors.append('member %s is not Transform (5)' % name)
    tex = 0
    for t in cgfx.data.textures:
        tx = cgfx.data.textures[t]
        if int(tx.hw_format) not in (3, 4):
            errors.append('texture %s is not RGB565/RGBA4' % t)
        tex += len(tx.pixel_based_image.data)
    st = dict(meshes=len(items(cmdl.meshes)), bones=len(list(bones)), members=len(list(canm.member_animations_data)), tex=tex)
    for k, lim in LIMITS.items():
        if st[k] > lim:
            errors.append('%s = %d exceeds %d' % (k, st[k], lim))
    if len(data) >= CGFX_LIMIT:
        errors.append('CGFX is %d bytes, limit %d' % (len(data), CGFX_LIMIT))
    st['size'] = len(data)
    return errors, st


# ─── main ─────────────────────────────────────────────────────────────────
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--rig', choices=['A', 'B', 'S'], required=True)
    ap.add_argument('--pitch', choices=['on', 'off'], default='on')
    ap.add_argument('--scene', default=os.path.join(OUT_DEFAULT, 'scene'))
    ap.add_argument('--out', default=None)
    ap.add_argument('--audio', default=os.path.join(OUT_DEFAULT, 'audio', 'banner.wav'))
    args = ap.parse_args()
    out = args.out or os.path.join(OUT_DEFAULT, 'rig%s_pitch%s' % (args.rig, args.pitch))
    os.makedirs(out, exist_ok=True)
    A = pickle.load(open(os.path.join(args.scene, 'atlas.pkl'), 'rb'))
    sky = np.array(Image.open(os.path.join(args.scene, 'sky.png')).convert('RGBA'), float) / 255.0
    mp = bm.Mapping(K, False)
    q = place(args.rig, A, mp)
    TEXTURES.clear(); MATERIALS.clear()
    TEXTURES.update(sky=(sky, 'RGB565'), ground=(A['ground_tex'], 'RGB565'),
                    atlasA=(A['pages']['A'], 'RGB565'), atlasB=(A['pages']['B'], 'RGBA4'))
    MATERIALS.update(sky_mat=('sky', 'opaque', 0), ground_mat=('ground', 'opaque', 0),
                     envA_mat=('atlasA', 'opaque', 0), envB_mat=('atlasB', 'blend', 1))
    save_textures(out)
    classes = (('ground', 'ground_mat'), ('A', 'envA_mat'), ('B', 'envB_mat'))
    if args.rig == 'S':
        nodes_spec, anims, keys = rig_s(A, q, classes)
    else:
        nodes_spec = [('sky', [('sky_mat', sky_quad())], (0, 0, 0)),
                      ('scene', [(mn, indexed(q[c], A[c]['uv'], A[c]['col'])) for c, mn in classes], (0, 0, 0))]
        keys = motion_keys(args.rig, args.pitch == 'on', mp)
        anims = {'scene': keys}
    gltf_path = write_gltf(out, nodes_spec, anims)
    pickle.dump(dict(rig=args.rig, pitch=args.pitch, keys=keys, K=K, T_START=T_START), open(os.path.join(out, 'motion.pkl'), 'wb'))
    prims = {n: p for n, p, _ in nodes_spec}
    cgfx, data, doc = convert(out, gltf_path, len(keys))
    errors, st = validate(cgfx, data, doc)
    path = os.path.join(out, 'turok_banner.cgfx')
    open(path, 'wb').write(data)
    nv = sum(len(p[1][0]) for n in prims if n != 'sky' for p in prims[n]); nt = sum(len(p[1][3]) // 3 for n in prims if n != 'sky' for p in prims[n])
    print('%s: %d bytes (%.1f%% of 512 KiB); meshes %d, bones %d, members %d, texture bytes %d; scene %d verts %d tris; %d keys' % (
        path, st['size'], 100 * st['size'] / CGFX_LIMIT, st['meshes'], st['bones'], st['members'], st['tex'], nv, nt, len(keys)))
    for e in errors:
        print('ERROR:', e)
    if errors:
        sys.exit(1)
    if os.path.exists(args.audio):
        bnr = os.path.join(out, 'turok_banner.bnr')
        subprocess.run([os.path.join(REPO, 'tools', '3ds-cia', 'bannertool'), 'makebanner', '-ci', path,
                        '-a', args.audio, '-o', bnr], check=True, stdout=subprocess.DEVNULL)
        print('bnr', bnr, os.path.getsize(bnr))


if __name__ == '__main__':
    main()
