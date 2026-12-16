"""Side-by-side + per-frame difference of a built banner against the reference video.

For each reference frame i (timestamp t_i), the banner is rendered FROM ITS CGFX at banner time
t = t_i - 35.469 s (f_0045 is banner 0), i.e. game stage time tau = t_i - 35.117 s (timing_fit.py).
Panels: reference (the 16:9 video un-stretched to its true 4:3) | engine scene at tau (validated replay
of the engine's own geometry, no fade, no particles) | banner 400x240 (HOME camera, with the oval-mask
model outlined). Scores compare the banner's centre 4:3 (x 40..360) with the reference:
  ncc  normalized cross-correlation of blurred luma (structure/placement; 1 = identical)
  mad  mean |difference| per channel, 0..255 (also sensitive to colour/brightness)
    python3 compare.py <cgfx|bnr> <out.png> --frames 45,53,66,110 [--turn 0] [--billboard keep-y]
"""
import argparse, os, sys
import numpy as np
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cgfx_render as cr, refmatch as rm

BANNER_T0 = 35.469
STAGE_T0 = 35.117


SHAKE_REF = [(0.667, 40.0), (0.700, -30.0), (0.734, 0.0), (0.767, 25.0), (0.801, -30.0), (0.834, 0.0),
             (0.867, 0.0), (0.901, 25.0), (0.934, -10.0), (0.967, -10.0), (1.001, 0.0)]   # build_banner.py


def shake_at(t_banner):
    dy = 0.0
    for ts, v in SHAKE_REF:
        if t_banner >= ts - 1001 / 30000 / 2:
            dy = v
    return dy


def engine_at(tau, W=320, H=240, shake_y=0.0):
    """The engine's own geometry through the game camera with the N64's clip planes (near 16, far 1024),
    which also gives the N64's fog (fog is a function of the projected depth); no fade, no particles."""
    import rig_selftest as t, gamecam as gc, raster
    pf = t.PF.copy(); n, f = 16.0, 1024.0
    pf[2, 2] = (f + n) / (n - f); pf[3, 2] = 2 * f * n / (n - f)
    T = np.eye(4); T[3, 1] = -shake_y                 # the shake is a pure eye translation (camera.c)
    P = T @ gc.view(gc.eye_at(min(tau, 1.0))) @ pf
    tg = raster.Target(W, H, t.fog)
    for d in t.base:
        tg.draw(P, d)
    return tg.image()


def outline_oval(img):
    im = Image.fromarray(img)
    ImageDraw.Draw(im).ellipse([0, 0, img.shape[1] - 1, img.shape[0] - 1], outline=(0, 255, 0))
    return np.array(im)


def run(cgfx, frames, turn=0.0, billboard='keep-y', engine=True):
    m = cr.parse(cgfx)
    rows, scores = [], []
    for i in frames:
        tr = rm.ref_time(i)
        tb = tr - BANNER_T0
        ref = rm.ref_image(i, 320, 240)
        ban = cr.render(m, tb * 60.0, turn=turn, billboard=billboard)
        c = ban[:, 40:360]
        s = dict(frame=i, t_banner=tb, ncc=rm.ncc(c, ref), mad=rm.mad(c, ref))
        panels = [np.pad(ref, ((0, 0), (40, 40), (0, 0)))]
        if engine:
            eng = engine_at(tr - STAGE_T0, shake_y=shake_at(tb))
            s['ncc_engine'] = rm.ncc(c, eng)
            panels.append(np.pad(eng, ((0, 0), (40, 40), (0, 0))))
        panels.append(outline_oval(ban))
        rows.append(np.hstack([np.pad(p, ((2, 2), (2, 2), (0, 0)), constant_values=255) for p in panels]))
        scores.append(s)
    return np.vstack(rows), scores


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('cgfx'); ap.add_argument('out')
    ap.add_argument('--frames', default='45,53,66,110')
    ap.add_argument('--turn', type=float, default=0.0)
    ap.add_argument('--billboard', default='keep-y')
    ap.add_argument('--no-engine', action='store_true')
    a = ap.parse_args()
    img, sc = run(a.cgfx, [int(x) for x in a.frames.split(',')], a.turn, a.billboard, not a.no_engine)
    Image.fromarray(img).save(a.out)
    for s in sc:
        print('f_%04d  banner t=%.3f s  ncc %.3f  mad %.1f%s' % (s['frame'], s['t_banner'], s['ncc'], s['mad'],
              ('  (banner vs engine ncc %.3f)' % s['ncc_engine']) if 'ncc_engine' in s else ''))
