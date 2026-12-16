"""Turn TUROK_BANNER_DUMP records into raster.py draws, using the engine's own vertex/combiner math
(port/src/gl/02_program.inc, 05_material.inc). Used two ways:
  * replay a dumped frame through its recorded projection and compare with the engine's own capture
    (TUROK_CAPTURE_ALL): this validates the dump decoding and the rasterizer;
  * bake the scene (world positions, uv, shade, fog) for the banner build.
"""
import os
import numpy as np
import scene_dump as sd

RM_OPAQUE = {7, 8, 9, 10, 11}
RM_EDGE = {6, 17, 18, 26 + 1}          # FOG_SHADE_A_TEX_EDGE, TEX_EDGE, TEX_EDGE_NODEPTH, TEX_EDGE_OPAQUE_NODEPTH
RM_INVISIBLE = {20, 22}
RM_2D = {25, 26}
EDGE_REF = 0.19


def rgb_sel(m, t0, t1, pr, en, sh, cb, lod, primlod):
    one = np.ones_like(t0[:, :3])
    if m == 0: return cb[:, :3]
    if m == 1: return t0[:, :3]
    if m == 2: return t1[:, :3]
    if m == 3: return pr[:, :3]
    if m == 4: return sh[:, :3]
    if m == 5: return en[:, :3]
    if m == 6: return one
    if m == 7: return cb[:, 3:4] * one
    if m == 8: return t0[:, 3:4] * one
    if m == 9: return t1[:, 3:4] * one
    if m == 10: return pr[:, 3:4] * one
    if m == 11: return sh[:, 3:4] * one
    if m == 12: return en[:, 3:4] * one
    if m == 13: return lod * one
    if m == 14: return primlod * one
    return 0 * one


def a_sel(m, t0, t1, pr, en, sh, cb):
    if m == 0: return cb[:, 3]
    if m == 1: return t0[:, 3]
    if m == 2: return t1[:, 3]
    if m == 3: return pr[:, 3]
    if m == 4: return sh[:, 3]
    if m == 5: return en[:, 3]
    if m == 6: return np.ones(len(t0))
    return np.zeros(len(t0))


def wrapv(x, lo, hi):
    return np.mod(x - lo, hi - lo) + lo


def make_combiner(sel, mat):
    pr0 = np.array(mat['prim'], float) / 255.0
    en0 = np.array(mat['env'], float) / 255.0
    two = bool(mat['cy2'])
    primlod = 0.0   # prim_lod is not in the dump; TRILERP collapses because TEXEL1 == TEXEL0

    def cyc(r, a, t0, pr, en, sh, cb):
        rgb = (rgb_sel(r[0], t0, t0, pr, en, sh, cb, 0.0, primlod) - rgb_sel(r[1], t0, t0, pr, en, sh, cb, 0.0, primlod)) \
            * rgb_sel(r[2], t0, t0, pr, en, sh, cb, 0.0, primlod) + rgb_sel(r[3], t0, t0, pr, en, sh, cb, 0.0, primlod)
        al = (a_sel(a[0], t0, t0, pr, en, sh, cb) - a_sel(a[1], t0, t0, pr, en, sh, cb)) * \
            a_sel(a[2], t0, t0, pr, en, sh, cb) + a_sel(a[3], t0, t0, pr, en, sh, cb)
        return np.hstack([rgb, al[:, None]])

    def comb(t0, sh):
        n = len(t0)
        pr = np.tile(pr0, (n, 1)); en = np.tile(en0, (n, 1))
        c0 = cyc(sel[0:4], sel[4:8], t0, pr, en, sh, np.zeros((n, 4)))
        if two:
            c0 = wrapv(c0, -1.01, 1.01)
            c = cyc(sel[8:12], sel[12:16], t0, pr, en, sh, c0)
        else:
            c = c0
        c = np.clip(wrapv(c, -0.51, 1.51), 0, 1)
        return c
    return comb


class Textures:
    def __init__(self, d):
        self.d, self.cache = d, {}

    def get(self, h):
        if not h:
            return None
        if h not in self.cache:
            self.cache[h] = sd.read_tex(self.d, h).astype(np.float64) / 255.0
        return self.cache[h]


class Meshes:
    def __init__(self, d):
        self.d, self.cache = d, {}

    def get(self, h):
        if h not in self.cache:
            self.cache[h] = sd.read_mesh(self.d, h)
        return self.cache[h]


def mesh_attrs(rec, verts, tex):
    """World position, uv, shade (0..1 RGBA) for one mesh draw record."""
    m = rec['mat']
    p = np.stack([verts['x'], verts['y'], verts['z'], np.ones(len(verts))], 1).astype(np.float64)
    world = (p @ rec['mv'].astype(np.float64))[:, :3]
    cn = verts['cn'].astype(np.float64)
    nrm = verts['cn'].view(np.int8).astype(np.float64)[:, :3]
    if m['flags'] & sd.MF_LIGHTING:
        n, lc, lk = rec['lights']
        s = np.tile(lk[n - 1].astype(np.float64), (len(verts), 1)) if n else np.zeros((len(verts), 3))
        for i in range(n - 1):
            dd = (nrm @ lc[i].astype(np.float64)) / 127.0
            s += np.where(dd > 0, dd, 0)[:, None] * lk[i][None, :]
        shade = np.hstack([np.clip(s, 0, 255) / 255.0, cn[:, 3:4] / 255.0])
    else:
        shade = cn / 255.0
    uv = None
    if tex is not None:
        th, tw = tex.shape[:2]
        bias = np.array([0.5 / tw, 0.5 / th])
        ts = np.array(m['tex_scale'], np.float64)
        q = np.array(m['tex_q'], np.float64)
        st = np.stack([verts['s'], verts['t']], 1).astype(np.float64)
        if m['flags'] & sd.MF_TEXGEN and rec['lookat'][0]:
            la = rec['lookat'][1].astype(np.float64)
            dx = np.clip(nrm @ la[0] / 127.0, -1, 1)
            dy = np.clip(nrm @ la[1] / 127.0, -1, 1)
            uv = np.stack([dx + 1, dy + 1], 1) * 0.25 * ts * 65536.0 + bias
        elif q[0] != 0 and q[1] != 0:
            uv = np.floor(st * q) * (ts / q) + bias
        else:
            uv = st * ts + bias
    return world, uv, shade


def wrap_of(flags):
    def one(cl, mi):
        return 'mirror' if flags & mi else 'clamp' if flags & cl else 'wrap'
    return (one(sd.MF_CLAMP_S, sd.MF_MIRROR_S), one(sd.MF_CLAMP_T, sd.MF_MIRROR_T))


def mode_of(m):
    r = m['render']
    if r in RM_OPAQUE:
        return 'opaque'
    if r in (6, 17, 18, 27):
        return 'cutout'
    return 'blend'


def fog_of(rec, world, proj):
    m = rec['mat']
    if not (m['flags'] & sd.MF_FOG and m['gf'] and m['df']):
        return None, None
    clip = np.hstack([world, np.ones((len(world), 1))]) @ proj
    f = np.clip(clip[:, 2] / clip[:, 3] * m['fmul'] + m['foff'], 0, 255) / 255.0
    return f, np.array(m['fog'][:3], float) / 255.0


def draws_for_frame(recs, sel, texs, meshes, include_dyn=True, include_2d=False, fog_override=None):
    """raster.py draws (in world space) for every non-culled record of one frame, in stage order."""
    out = []
    for rec in recs:
        m = rec['mat']
        if m['render'] in RM_INVISIBLE:
            continue
        if rec['kind'] == 'mesh':
            if rec['culled']:
                continue
            verts, idx = meshes.get(rec['mesh'])
            tex = texs.get(m['tex'])
            world, uv, shade = mesh_attrs(rec, verts, tex)
            mm = rec['mat']
            fogon = bool(mm['flags'] & sd.MF_FOG and mm['gf'] and mm['df'])
            fogp = (fog_override or (mm['fmul'], mm['foff'], mm['fog'][:3])) if fogon else None
            out.append(dict(pos=world, uv=uv, col=shade, fog=None,
                            fogp=fogp[:2] if fogp else None,
                            fogc=np.array(fogp[2], float) / 255.0 if fogp else None, idx=idx.reshape(-1, 3),
                            tex=tex, wrap=wrap_of(m['flags']), mode=mode_of(m), alpha_ref=EDGE_REF,
                            ztest=bool(m['dt']), zwrite=bool(m['du']), cull='back' if m['flags'] & sd.MF_CULL_BACK else 'none',
                            combine=make_combiner(sel[m['combine']], m), rec=rec))
        elif include_dyn:
            if m['render'] in RM_2D and not include_2d:
                continue
            v = rec['verts']
            p = np.stack([v['x'], v['y'], v['z'], np.ones(len(v))], 1).astype(np.float64)
            world = (p @ rec['mv'].astype(np.float64))[:, :3]
            n = len(v)
            prim = rec['prim']
            if prim == 0:
                idx = np.arange(n - n % 3).reshape(-1, 3)
            elif prim == 1:
                idx = np.array([[i, i + 1, i + 2] if i % 2 == 0 else [i + 1, i, i + 2] for i in range(n - 2)])
            elif prim == 2 or prim == 4:
                idx = np.array([[q, q + 1, q + 2] for q in range(0, n - 3, 4)] + [[q, q + 2, q + 3] for q in range(0, n - 3, 4)])
            else:
                continue
            tex = texs.get(m['tex'])
            uv = None
            if tex is not None:
                st = np.stack([v['u'], v['v']], 1).astype(np.float64)
                ts = np.array(m['tex_scale'], np.float64); q = np.array(m['tex_q'], np.float64)
                bias = np.array([0.5 / tex.shape[1], 0.5 / tex.shape[0]])
                if q[0] != 0 and q[1] != 0:
                    uv = np.floor(st * q) * (ts / q) + bias
                elif ts[0] != 0:
                    uv = st * ts + bias
                else:
                    uv = st
            out.append(dict(pos=world, uv=uv, col=v['rgba'].astype(np.float64) / 255.0, idx=idx, tex=tex,
                            wrap=wrap_of(m['flags']), mode=mode_of(m), alpha_ref=EDGE_REF,
                            ztest=bool(m['dt']), zwrite=bool(m['du']), cull='none',
                            combine=make_combiner(sel[m['combine']], m), rec=rec, fog=None, fogc=None))
    return out
