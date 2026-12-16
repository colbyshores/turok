"""Fit the reference-video time of engine zoom stage 0 by matching unique reference frames against the
engine scene rendered at any stage time (static union + the nearest dumped frame's sky)."""
import os
import sys, numpy as np
import scene_dump as sd, engine_view as ev, raster, scene_union as su, refmatch as rm, gamecam as gc

D = sys.argv[1] if len(sys.argv) > 1 else os.environ.get('BANNER_DUMP43', '/tmp/turok_bnr/dump2')
fog = np.array([16, 0, 24]) / 255.
st, an, dy = su.collect(D)
sel = sd.cc_table(D); T = ev.Textures(D); M = ev.Meshes(D)
base = ev.draws_for_frame(st, sel, T, M, include_dyn=False)
r0 = next(r for r in sd.read_frame(sd.frames(D)[39]) if r['kind'] == 'mesh')
PF = gc.recover_pf(r0['proj'], sd.eye_from_proj(r0['proj'].astype(float)))
W, H = 160, 120


def render_tau(tau):
    b = tau / 1.0
    P = gc.view(gc.eye_at(b)) @ PF
    k = int(np.clip(round(b * 20), 1, 20))
    tg = raster.Target(W, H, fog)
    for d in base:
        tg.draw(P, d)
    for d in ev.draws_for_frame([r for r in dy[k] if r['mat']['combine'] == 32], sel, T, M):  # sky fan only
        tg.draw(P, d)
    return tg.image()

taus = np.round(np.arange(0.0, 1.0001, 0.02), 3)
E = {t: render_tau(t) for t in taus}
rows, prev = [], None
for i in range(41, 66):
    R = rm.ref_image(i, W, H)
    if prev is not None and rm.mad(R, prev) < 0.5:
        continue
    prev = R
    sc = np.array([rm.ncc(E[t], R) for t in taus])
    j = int(sc.argmax())
    # parabolic refinement
    if 0 < j < len(taus) - 1:
        a, b_, c = sc[j - 1], sc[j], sc[j + 1]
        dj = 0.5 * (a - c) / (a - 2 * b_ + c) if (a - 2 * b_ + c) != 0 else 0
    else:
        dj = 0
    tb = taus[j] + dj * 0.02
    rows.append((i, rm.ref_time(i), tb, sc[j]))
    print('f_%04d t=%.3f  best tau=%.3f ncc=%.2f  -> stage0 at %.3f' % (i, rm.ref_time(i), tb, sc[j], rm.ref_time(i) - tb))
good = [r for r in rows if r[3] > 0.6 and 0.05 < r[2] < 0.97]
off = np.array([r[1] - r[2] for r in good])
print('stage-0 time: median %.3f  mean %.3f  sd %.3f  (n=%d)' % (np.median(off), off.mean(), off.std(), len(off)))
