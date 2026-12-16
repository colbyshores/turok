"""Exactness test of banner_map: the banner render's centre 4:3 crop must equal the game render."""
import os
import sys, numpy as np
import scene_dump as sd, engine_view as ev, raster, scene_union as su, refmatch as rm, gamecam as gc, banner_map as bm

D = os.environ.get('BANNER_DUMP', '/tmp/turok_bnr/dump3'); D43 = os.environ.get('BANNER_DUMP43', '/tmp/turok_bnr/dump2')
fog = np.array([16, 0, 24]) / 255.
st, an, dy = su.collect(D)
sel = sd.cc_table(D); T = ev.Textures(D); M = ev.Meshes(D)
base = ev.draws_for_frame(st, sel, T, M, include_dyn=False)
r0 = next(r for r in sd.read_frame(sd.frames(D43)[39]) if r['kind'] == 'mesh')
PF = gc.recover_pf(r0['proj'], sd.eye_from_proj(r0['proj'].astype(float)))


def game(tau, W=320, H=240):
    P = gc.view(gc.eye_at(tau)) @ PF
    tg = raster.Target(W, H, fog)
    for d in base:
        tg.draw(P, d)
    return tg.image()


def banner(mp, tau, pitch=True, near=None):
    s, rx, ty = mp.motion(tau, pitch=pitch)
    Ph = bm.home_proj()
    if near is not None:   # test-only: move the HOME near plane
        n, f = near, bm.FAR
        Ph = Ph.copy(); Ph[:, 2] = 0
        V = np.eye(4); V[3, :3] = -bm.C
        Pm = np.zeros((4, 4)); fy = 1 / np.tan(bm.VFOV / 2)
        Pm[0, 0] = fy / bm.ASPECT; Pm[1, 1] = fy; Pm[2, 2] = (f + n) / (n - f); Pm[2, 3] = -1; Pm[3, 2] = 2 * f * n / (n - f)
        Ph = V @ Pm
    tg = raster.Target(400, 240, fog)
    for d in base:
        dd = dict(d)
        dd['pos'] = bm.bone_apply(mp.rest(d['pos']), s, rx, ty)
        # fog is a function of the GAME camera: evaluate it there (the banner bakes it; see build)
        dd['fogp'] = None
        if d.get('fogp') is not None:
            Pg = gc.view(gc.eye_at(tau)) @ PF
            cl = np.hstack([d['pos'], np.ones((len(d['pos']), 1))]) @ Pg
            dd['fog'] = np.clip(cl[:, 2] / cl[:, 3] * d['fogp'][0] + d['fogp'][1], 0, 255) / 255.0
        tg.draw(Ph, dd)
    return tg.image()

if __name__ == '__main__':
    k = float(sys.argv[1]) if len(sys.argv) > 1 else 0.2
    for flip in ():
        mp = bm.Mapping(k, flip)
        g = game(0.6); b = banner(mp, 0.6, near=0.01)
        print('flip=%s tau=0.6 near~0: centre-crop MAD %.2f' % (flip, rm.mad(b[:, 40:360], g)))
    flip = False
    mp = bm.Mapping(k, flip)
    for tau in (0.35, 0.5, 0.75, 1.0):
        g = game(tau)
        b0 = banner(mp, tau, near=0.01); b1 = banner(mp, tau)
        print('tau=%.2f  exact-rig MAD %.2f   with HOME near 26.5 MAD %.2f   no-pitch MAD %.2f' % (
            tau, rm.mad(b0[:, 40:360], g), rm.mad(b1[:, 40:360], g), rm.mad(banner(mp, tau, pitch=False, near=0.01)[:, 40:360], g)))
