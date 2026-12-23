#!/usr/bin/env python3
"""Compare the skinned draw of the original actors with the node-by-node one, frame by frame, over many warps.

usage: skin_ab.py <turok binary> <out dir> [--warps 2000,4002,...] [--frames N] [--jobs N]
Every warp runs twice from the same state (TICK_FPS 0: one logic step a frame), with actor_skin 0 and 1, and every frame is
captured. A warp whose two arms stage the same number of draws in every frame showed no actor and proves nothing: it is listed
as empty. FAIL: a frame with more than MAX_BAD pixels off by more than 16 levels. The worst frame of each warp is kept.
With --models <enemy_models.pak> the arms are the original models and the pack's, both skinned: nothing can fail, and the frame
kept is the one the new models change most (where to look)."""
import argparse, os, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SIZE = ['320', '240']
MAX_BAD = 300                           # of 320 x 240 = 76,800: a missing hand is over 1,000 at the distances enemies fight


def run(binary, warp, frames, skin, fake, pack):
    d = tempfile.mkdtemp(prefix='skinab_', dir='/dev/shm')
    open(f'{d}/turok.cfg', 'w').write('hdtex 0\n' + (f'enemy_models {skin}\n' if pack else ''))
    open(f'{d}/turok.dev.cfg', 'w').write(f'actor_skin {1 if pack else skin}\n')
    if pack:                                # the game looks beside its binary and in the working directory
        os.symlink(os.path.abspath(pack), f'{d}/enemy_models.pak')
    env = {k: v for k, v in os.environ.items() if k != 'DISPLAY'}
    env.update(TUROK_CFG=f'{d}/turok.cfg', TUROK_ROM=f'{ROOT}/baserom.us.v12.z64', TUROK_CARTDATA=f'{ROOT}/src/PR/cartdata.dat',
               TUROK_WIN_W=SIZE[0], TUROK_WIN_H=SIZE[1], TUROK_FPS='0', TUROK_TICK_FPS='0', TUROK_WARP=str(warp),
               TUROK_MAX_FRAMES=str(frames), TUROK_CAPTURE_ALL=f'{d}/c', TUROK_DRAWSTATS='1', TUROK_FAKEINPUT=str(fake))
    os.makedirs(f'{d}/c', exist_ok=True)
    with open(f'{d}/log', 'wb') as log:
        rc = subprocess.run([binary], env=env, cwd=d, stdout=log, stderr=log, timeout=900).returncode
    draws = {int(f): (int(n), int(v)) for f, n, v in
             re.findall(r'\[drawstats\] f=(\d+) draws=(\d+).*meshverts=(\d+)', open(f'{d}/log', errors='replace').read())}
    return d, rc, draws


def shots(d):
    out = {}
    for root, _, names in os.walk(d):
        for n in names:
            m = re.search(r'(\d+)\.png$', n)
            if m:
                out[int(m.group(1))] = os.path.join(root, n)
    return out


def one(a, warp):
    (d0, rc0, s0), (d1, rc1, s1) = (run(a.binary, warp, a.frames, k, a.fakeinput, a.models) for k in (0, 1))
    try:
        p0, p1 = shots(d0), shots(d1)
        common = sorted(set(p0) & set(p1))
        seen = [f for f in s0 if f in s1 and s0[f] != s1[f]]
        if rc0 or rc1 or not common:
            return warp, 'ERROR', f'rc {rc0}/{rc1}, {len(common)} frames'
        if not seen:
            return warp, 'empty', ''
        worst, bad_frames, peak = (-1, 0), 0, 0
        for f in common:
            x, y = (np.asarray(Image.open(p[f]).convert('RGB')).astype(int) for p in (p0, p1))
            diff = np.abs(x - y).max(2)
            bad = int((diff > 16).sum())
            peak = max(peak, float(np.abs(x - y).mean()))
            bad_frames += bad > MAX_BAD
            worst = max(worst, (bad, f))
        f = worst[1]
        x, y = (np.asarray(Image.open(p[f]).convert('RGB')) for p in (p0, p1))
        z = np.repeat(np.clip(np.abs(x.astype(int) - y).max(2) * 8, 0, 255).astype('uint8')[..., None], 3, 2)
        Image.fromarray(np.concatenate([x, y, z], 1)).save(f'{a.out}/w{warp}_f{f}.png')
        n0, n1 = (sum(s[f][0] for f in seen) / len(seen) for s in (s0, s1))
        return warp, 'look' if a.models else 'FAIL' if bad_frames else 'same', (f'{len(seen)} of {len(common)} frames with actors, draws {n0:.0f} -> {n1:.0f}, '
                                                        f'worst frame {f}: {worst[0]} px, mean error at most {peak:.3f}')
    finally:
        shutil.rmtree(d0)
        shutil.rmtree(d1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('binary')
    ap.add_argument('out')
    ap.add_argument('--warps')
    ap.add_argument('--frames', type=int, default=240)
    ap.add_argument('--jobs', type=int, default=3)
    ap.add_argument('--fakeinput', type=int, default=0)
    ap.add_argument('--models')
    ap.add_argument('--size', default='320x240')
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    SIZE[:] = a.size.split('x')
    warps = ([int(w) for w in a.warps.split(',')] if a.warps else
             [int(m) for m in re.findall(r'^\s*(\d+)', open(f'{ROOT}/tools/tex_census_warps.txt').read(), re.M)])
    count = {}
    with ThreadPoolExecutor(a.jobs) as ex:
        for w, verdict, text in ex.map(lambda w: one(a, w), warps):
            count[verdict] = count.get(verdict, 0) + 1
            print(f'warp {w:5d}  {verdict:5s}  {text}', flush=True)
    print('skin_ab:', ', '.join(f'{n} {v}' for v, n in sorted(count.items())))
    sys.exit(1 if count.get('FAIL') or count.get('ERROR') or not (count.get('same') or count.get('look')) else 0)


main()
