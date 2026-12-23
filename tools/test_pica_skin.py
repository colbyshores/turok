#!/usr/bin/env python3
"""test_pica_skin.py -- the skinned vertex of the native PICA program (port/include/turok_skin.h).

Assembles shaders/tgfx_native.v.pica and runs the compiled program in tools/pica_vsh_equiv.py's interpreter:
  * position, lit colour and reflect-map texcoord of a skinned vertex against the same blend done here, over random bones,
    every bone index and every weight step;
  * a skinned vertex on one identity bone against the same vertex unskinned: identical outputs, whatever its code;
  * the bones fit the program: TGFX_SKIN_BONES * 3 rows in `fx`, and the GL program declares as many.
picasso is required (PICASSO, PATH, devkitPro): without it the test fails."""
import os, re, shutil, subprocess, sys, tempfile
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from pica_vsh_equiv import F, Shader, sample


def fail(text):
    print('test_pica_skin: FAIL:', text)
    sys.exit(1)


def rotation(rng):
    q = rng.standard_normal(4)
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def main():
    header = open(f'{ROOT}/port/include/turok_skin.h').read()
    bones = int(re.search(r'#define TGFX_SKIN_BONES (\d+)', header).group(1))
    gl = int(re.search(r'uniform vec4 u_bones\[(\d+)\]', open(f'{ROOT}/port/src/gl/02_program.inc').read()).group(1))
    if gl != bones * 3:
        fail(f'the GL program holds {gl} bone rows, turok_skin.h names {bones} bones')
    picasso = os.environ.get('PICASSO') or shutil.which('picasso') or '/opt/devkitpro/tools/bin/picasso'
    with tempfile.TemporaryDirectory() as d:
        try:
            subprocess.run([picasso, '-o', f'{d}/n.shbin', f'{ROOT}/port/fast3d/shaders/tgfx_native.v.pica'], check=True)
        except (OSError, subprocess.CalledProcessError) as e:
            fail(f'picasso: {e}')
        sh = Shader(f'{d}/n.shbin')
    first, last = sh.unif['fx']
    if last - first + 1 < bones * 3:
        fail(f'fx holds {last - first + 1} rows, {bones} bones need {bones * 3}')
    reg = {typ: r for typ, r, _ in sh.outs}
    pos, tc0, col = reg[0], reg[3], reg[2]

    rng = np.random.default_rng(7)
    worst = 0.0
    n = 0
    off = dict(uv_quant=False, fog_en=False, fogwinv=False, shade_white=False, eye3d=False, water_en=False,
               heat_en=False, grass_en=False, wrefl_en=False)
    for k in range(4000):
        attrs, fv, ndir = sample(rng, 2 * k)
        rows = np.zeros((bones, 3, 4))
        for b in rows:
            b[:, :3], b[:, 3] = rotation(rng), rng.uniform(-300, 300, 3)
        a, b, w = k % bones, int(rng.integers(bones)), (k // bones) % 32
        attrs[0, :3] = rng.integers(-2000, 2000, 3)
        attrs[0, 3] = a | b << 5 | w << 10
        fv['fx'] = rows.reshape(-1, 4).astype(F)
        fv['mvp'] = rng.standard_normal((4, 4)).astype(F)
        lit, gen = bool(k & 1), bool(k & 2)
        out = sh.run(attrs, fv, dict(off, skin_en=True, light_en=lit, texgen_en=gen, light_more=ndir > 1))
        m = rows[a] + (rows[b] - rows[a]) * (w / 62.0)
        p = m @ np.append(attrs[0, :3].astype(float), 1)
        want = fv['mvp'].astype(float) @ np.append(p, 1)
        scale = np.abs(fv['mvp']).sum() * (np.abs(p).sum() + 1)
        worst = max(worst, float(np.abs(out[pos] - want).max() / scale))
        nrm = attrs[2, :3].astype(float)
        nrm = m[:, :3] @ ((nrm - 256 * (nrm > 127)) / 127)
        if lit:
            c = fv['lights'][0, :3].astype(float)
            for i in range(ndir):
                c = c + max(float(fv['lights'][1 + i, :3].astype(float) @ nrm), 0) * fv['lights'][5 + i, :3]
            worst = max(worst, float(np.abs(out[col, :3] - np.minimum(c, 255) / 255).max()) / 10)
        if gen:
            uv = np.clip(fv['tgv'][:, :3].astype(float) @ nrm, -1, 1) + 1
            u = uv * fv['uvx'][2, :2] + fv['uvx'][2, 2:]
            worst = max(worst, float(np.abs(out[tc0, :2] - [u[0], 1 - u[1]]).max()) / 10)
        n += 1

        one = np.zeros((bones, 3, 4), F)
        one[:, 0, 0] = one[:, 1, 1] = one[:, 2, 2] = 1
        same = sh.run(attrs, dict(fv, fx=one.reshape(-1, 4)), dict(off, skin_en=True, light_en=lit, texgen_en=gen, light_more=ndir > 1))
        attrs[0, 3] = 1
        plain = sh.run(attrs, fv, dict(off, skin_en=False, light_en=lit, texgen_en=gen, light_more=ndir > 1))
        if np.abs(same - plain).max() > 1e-3 * (1 + np.abs(plain).max()):
            fail(f'vertex {k}: identity bones change the output by {np.abs(same - plain).max()}')
    if worst > 2e-6:
        fail(f'a skinned vertex is off by {worst:.2e} of its scale')
    print(f'test_pica_skin: PASS ({n} vertices, {bones} bones, worst relative error {worst:.1e})')


main()
