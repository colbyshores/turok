"""Stage 1 of the banner build: bake the zoom shot's static scene into game-space triangles.

Input: a TUROK_BANNER_DUMP of warp 32003 taken WIDER than 5:3 (dump_scene.sh with TUROK_WIN_W=1200
TUROK_WIN_H=480), so every instance a 5:3 banner can see was staged by the engine.

Per draw (scene_union, engine stage order):
  * world positions, uv (the engine's quantised texcoords) and shade (lights, prim, texgen, all
    from the draw's last visible record = the final camera pose) from engine_view.mesh_attrs;
  * the combiner reduced to `texel * vertex_colour` (checked per material, the build fails on a
    combiner that is not of that form), so a vertex colour carries shade * prim;
  * N64 fog (near 16, far 1024: the reference video is N64) baked into the vertex colour at the
    distance where the object is largest on screen during the banner window (fog colour (16,0,24)
    is near black, so fog is a darkening; the additive fog term is dropped, < 0.07 of 255);
  * cull: a triangle stays if, at any game stage time in the banner window (or the final pose with
    the shake's full vertical travel), it is not trivially outside the 5:3 view volume between the
    N64 near (16) and far (1024) planes.
Output: banner/build/scene/scene.pkl (triangles + their texture keys) + the source textures.
"""
import os, pickle, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import scene_dump as sd, engine_view as ev, scene_union as su, gamecam as gc

T_START = 0.352            # game stage time of the approved first frame f_0045 (timing_fit.py)
N64_NEAR, FAR = 16.0, 1024.0
# The arrow (model 494): three meshes that follow the camera during the push and stay stuck in the logo's
# globe afterwards. Pass 1 has no arrow (owner); Pass 2 adds it as its own animated bone.
ARROW_MESHES = {0xfd2dc3ef26cfa293, 0x2d131e764deac7d5, 0x26e81bab02c246e2}
SHAKE_MAX = 40.0           # CCamera__SetShakeY(20) -> first sample 2*20 world units
X_LIMIT = 1.25 * 1.03      # banner 5:3 half-width in game-ndc units (+3 %)
Y_LIMIT = 1.03


def n64_fog(depth, fmul, foff):
    n, f = N64_NEAR, FAR
    z = (f + n) / (f - n) - 2 * f * n / ((f - n) * np.maximum(depth, 1e-3))
    return np.clip(z * fmul + foff, 0, 255) / 255.0


def cameras(pf):
    out = []
    for tau in np.arange(T_START, 1.0001, 0.01):
        out.append(gc.view(gc.eye_at(tau)) @ pf)
    for sy in (-SHAKE_MAX, SHAKE_MAX):                   # the shake: a pure eye translation (camera.c)
        T = np.eye(4); T[3, 1] = -sy
        out.append(T @ gc.view(gc.eye_at(1.0)) @ pf)
    out.append(gc.view(gc.eye_at(1.0)) @ pf)               # last: the final pose
    return out


def fog_cols(col, fog):
    """(N,3,4) colours x (1 - fog) per corner (fog (N,3) or None). The fog colour (16,0,24) is near black,
    so N64 fog is a darkening here; its additive term (< 0.07 of full scale) is dropped."""
    if fog is None:
        return col
    col = col.copy()
    col[..., :3] *= (1 - fog[..., None])
    return col


def tri_visible(tri, cams):
    """(N,3,3) world triangles -> bool (N,) visible at any camera; also the min view depth while visible."""
    n = len(tri)
    vis = np.zeros(n, bool)
    best_depth = np.full(n, np.inf)
    h = np.concatenate([tri, np.ones((n, 3, 1))], 2)
    for P in cams:
        c = h @ P
        x, y, w = c[..., 0], c[..., 1], c[..., 3]
        out = ((x > X_LIMIT * w).all(1) | (x < -X_LIMIT * w).all(1) |
               (y > Y_LIMIT * w).all(1) | (y < -Y_LIMIT * w).all(1) |
               (w < N64_NEAR).all(1) | (w > FAR).all(1))
        v = ~out
        vis |= v
        md = np.where(v, np.clip(w, N64_NEAR, None).min(1), np.inf)
        best_depth = np.minimum(best_depth, md)
    return vis, best_depth


def reduce_combiner(d):
    """Return (vertex rgba (N,4), rgb_textured, alpha_textured): colour = texel^[textured] * vcol,
    reduced separately for rgb and alpha (the PICA TEV sources the two independently)."""
    n = len(d['pos'])
    comb = d['combine']
    sh = d['col']
    white, black, grey = np.ones((n, 4)), np.zeros((n, 4)), np.full((n, 4), 0.5)
    c1, c0, cm = comb(white, sh), comb(black, sh), comb(grey, sh)
    has_tex = d['tex'] is not None
    flags = []
    for ch in (slice(0, 3), slice(3, 4)):
        if not has_tex or np.allclose(c1[:, ch], c0[:, ch], atol=1e-6):
            flags.append(False)
            continue
        if not (np.allclose(c0[:, ch], 0, atol=1e-6) and np.allclose(cm[:, ch], 0.5 * c1[:, ch], atol=2e-3)):
            raise SystemExit('combiner %d is not texel*colour on %s' % (d['rec']['mat']['combine'], ch))
        flags.append(True)
    return c1, flags[0], flags[1]


def texel_magnification(draws, textures, cams):
    """Peak banner pixels per texel (linear) of each texture over the banner window: below ~0.5 the
    texture is always minified at 400x240 and halving it loses nothing visible."""
    mag = {}
    for t in draws:
        if not t['tex']:
            continue
        h, w = textures[t['tex']][0].shape[:2]
        uv = t['uv'] * [w, h]
        a_uv = np.abs((uv[:, 1, 0] - uv[:, 0, 0]) * (uv[:, 2, 1] - uv[:, 0, 1]) -
                      (uv[:, 2, 0] - uv[:, 0, 0]) * (uv[:, 1, 1] - uv[:, 0, 1])) / 2
        good = a_uv > 1e-3
        hc = np.concatenate([t['pos'], np.ones(t['pos'].shape[:2] + (1,))], 2)
        for P in cams:
            c = hc @ P
            w_ = c[..., 3]
            on = good & (w_ > N64_NEAR).all(1) & (np.abs(c[..., 0]) < X_LIMIT * w_).any(1) & (np.abs(c[..., 1]) < Y_LIMIT * w_).any(1)
            if not on.any():
                continue
            sp = c[..., :2] / w_[..., None] * [160.0, 120.0]      # 1 game-ndc unit = 160 banner px (x 0.8*200) / 120 (y)
            a = np.abs((sp[:, 1, 0] - sp[:, 0, 0]) * (sp[:, 2, 1] - sp[:, 0, 1]) -
                       (sp[:, 2, 0] - sp[:, 0, 0]) * (sp[:, 1, 1] - sp[:, 0, 1])) / 2
            mag[t['tex']] = max(mag.get(t['tex'], 0.0), float(np.sqrt(a[on] / a_uv[on]).max()))
    return mag


def main(D, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    st, an, dy = su.collect(D)
    sel = sd.cc_table(D)
    T, M = ev.Textures(D), ev.Meshes(D)
    draws = ev.draws_for_frame(st, sel, T, M, include_dyn=False)
    r0 = next(r for r in sd.read_frame(sd.frames(os.environ.get('BANNER_DUMP43', '/tmp/turok_bnr/dump2'))[39]) if r['kind'] == 'mesh')
    pf = gc.recover_pf(r0['proj'], sd.eye_from_proj(r0['proj'].astype(float)))
    cams = cameras(pf)
    tris_out, ntri_in = [], 0
    textures = {}
    for oi, d in enumerate(draws):
        if d['rec']['mesh'] in ARROW_MESHES:
            continue
        idx = d['idx']
        tri = d['pos'][idx]
        ntri_in += len(tri)
        vis, mind = tri_visible(tri, cams)
        if not vis.any():
            continue
        vcol, rgb_tex, a_tex = reduce_combiner(d)
        textured = rgb_tex or a_tex
        m = d['rec']['mat']
        # Fog, baked per vertex (the banner cannot animate it). A triangle the FINAL camera sees takes the
        # fog of its vertices' depth from the final camera: the 10-minute hold is exact. A triangle seen only
        # during the push takes the fog of its vertices' depth at the middle of the time it is on screen
        # (the far rim of the ground, fully fogged into the purple on N64, would otherwise show as an edge).
        f = 0.0
        if d.get('fogp') is not None:
            fv_tri = np.zeros(idx.shape)
            vis_final, _ = tri_visible(tri, [cams[-1]])
            per_cam = [tri_visible(tri, [P])[0] for P in cams[:-3]]
            hv = np.concatenate([tri, np.ones(tri.shape[:2] + (1,))], 2)
            for ti in np.where(vis)[0]:
                if vis_final[ti]:
                    P = cams[-1]
                else:
                    seen = [k for k, v in enumerate(per_cam) if v[ti]]
                    P = cams[seen[len(seen) // 2]] if seen else cams[-1]
                w = (hv[ti] @ P)[:, 3]
                fv_tri[ti] = np.where(w > N64_NEAR, n64_fog(np.maximum(w, 1e-3), d['fogp'][0], d['fogp'][1]), 0.0)
            f = float(fv_tri.max())
        else:
            fv_tri = None
        keep = np.where(vis)[0]
        th = m['tex'] if textured else 0
        if th:
            textures[th] = (d['tex'], d['wrap'])
        tris_out.append(dict(
            obj=oi, mode=d['mode'], cull=d['cull'], tex=th, wrap=d['wrap'] if th else None,
            pos=tri[keep], uv=(d['uv'][idx][keep] if th else None),
            col=fog_cols(vcol[idx][keep], fv_tri[keep] if fv_tri is not None else None),
            zfinal=tri[keep][..., 2] - gc.EYE1[2], fog=f, mesh=d['rec']['mesh'],
            combine=m['combine'], render=m['render'], rgb_tex=rgb_tex, a_tex=a_tex))
    mag = texel_magnification(tris_out, textures, cams)
    with open(os.path.join(out_dir, 'scene.pkl'), 'wb') as fh:
        pickle.dump(dict(draws=tris_out, textures=textures, mag=mag), fh)
    ntri = sum(len(t['pos']) for t in tris_out)
    print('draws kept %d of %d, triangles kept %d of %d, textures used %d' % (
        len(tris_out), len(draws), ntri, ntri_in, len(textures)))
    return tris_out, textures


if __name__ == '__main__':
    D = sys.argv[1] if len(sys.argv) > 1 else os.environ.get('BANNER_DUMP', '/tmp/turok_bnr/dump3')
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '..', 'build', 'scene')
    tris, texs = main(D, out)
    import collections
    print('modes', collections.Counter(t['mode'] for t in tris))
    print('wraps', collections.Counter(str(v[1]) for v in texs.values()))
    tot = 0
    for h, (img, wr) in texs.items():
        tot += img.shape[0] * img.shape[1]
    print('source texels', tot, 'sizes', collections.Counter(v[0].shape[:2] for v in texs.values()))
    uvr = [(t['uv'][..., 0].min(), t['uv'][..., 0].max(), t['uv'][..., 1].min(), t['uv'][..., 1].max()) for t in tris if t['uv'] is not None]
    spans = np.array([(b - a, d - c) for a, b, c, d in uvr])
    print('uv span per draw: max %.1f x %.1f, draws spanning >1: %d' % (spans[:, 0].max(), spans[:, 1].max(), (spans.max(1) > 1.01).sum()))
