#!/usr/bin/env python3
"""water_cube_bake.py -- bake the fx_water 2 cube maps (variant C) of a level, at build time, from the player's ROM.

The PC renderer is the baker: for each water body the camera is put at the body's capture point
(TUROK_FARVIS_PATH: a fixed position, yaw and pitch) and the game renders one view per direction; at the overlay
point of the capture frame the GL backend dumps the picture, its depth and the world projection
(TUROK_FXW_BAKE, port/src/common/09_fxwater.inc). The views are then resampled into six cube faces through each
view's own projection, so the face texel looks exactly where the view's pixel did. Pixels on or above the sky plane
get alpha 0 (the runtime composites the live, scrolling sky there). Nothing is read from the ROM by this script:
everything comes out of the renderer the player built, and the output is the player's own (never shipped).

  water_cube_bake.py --bin <egl turok> --warp 1105 --out water_cubes \\
      --body "189.4,-1229,3060,307,4289" [--cap x,y,z] [--eye 60] [--n 128] [--top 900]

--body is "plane,x0,z0,x1,z1" (the runtime prints its bodies under `debug 1`: [fxw] body ...); the capture point
defaults to the box centre, `--eye` units over the water. Output: <out>/water_<level>.twc (the level is read from
the run's [fxw] line). Several --body arguments make several bodies in one file.
"""
import argparse, os, struct, subprocess, sys, tempfile, re
from concurrent.futures import ThreadPoolExecutor
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DATA = os.environ.get("TUROK_DATA_ROOT", ROOT)   # where baserom.us.v12.z64 and src/PR/cartdata.dat live
if not os.path.exists(os.path.join(DATA, "baserom.us.v12.z64")):   # a worktree: the main checkout holds the ROM
    try:
        DATA = os.path.dirname(os.path.abspath(subprocess.run(["git", "-C", ROOT, "rev-parse", "--git-common-dir"],
                                                              capture_output=True, text=True).stdout.strip()))
    except OSError:
        pass
YAWS = [i * np.pi / 4 for i in range(8)]
PITCHES = [-0.70, 0.0, 0.70]
TOP_VIEWS = [(y, 1.45) for y in (0.0, np.pi / 2, np.pi, 3 * np.pi / 2)]


def run_view(binp, warp, cap, yaw, pitch, out, frame, w, h, cfg):
    env = dict(os.environ)
    env.pop("DISPLAY", None)
    env.update({
        "TUROK_CARTDATA": os.path.join(DATA, "src/PR/cartdata.dat"), "TUROK_ROM": os.path.join(DATA, "baserom.us.v12.z64"),
        "TUROK_CFG": cfg, "TUROK_FPS": "0", "TUROK_TICK_FPS": "0", "TUROK_PAK": out + ".pak",
        "TUROK_MAX_FRAMES": str(frame + 40), "TUROK_WIN_W": str(w), "TUROK_WIN_H": str(h), "TUROK_WARP": str(warp),
        "TUROK_FARVIS_PATH": "%f,%f,%f,%f,%f,%f,%f,%f,0,0" % (cap[0], cap[1], cap[2], cap[0], cap[1], cap[2], yaw, pitch),
        "TUROK_FXW_BAKE": out, "TUROK_FXW_BAKE_FRAME": str(frame),
    })
    r = subprocess.run([binp], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=600)
    m = re.search(rb"\[fxw-bake\] level=(-?\d+)", r.stderr)
    return int(m.group(1)) if m else None


def load_view(path):
    d = open(path, "rb").read()
    assert d[:4] == b"TWB2", path
    w, h = struct.unpack("<ii", d[4:12])
    P = np.frombuffer(d[12:76], "<f4").reshape(4, 4).astype(np.float64)
    e = np.frombuffer(d[76:92], "<f4").astype(np.float64)
    rgba = np.frombuffer(d[92:92 + w * h * 4], np.uint8).reshape(h, w, 4)[::-1].astype(np.float64)   # rows top-down
    dep = np.frombuffer(d[92 + w * h * 4:], "<f4").reshape(h, w)[::-1].astype(np.float64)
    # world y of every pixel (unproject): sky = on or above the sky plane, or nothing drawn
    ys, xs = np.mgrid[0:h, 0:w]
    ndc = np.stack([(xs + 0.5) / w * 2 - 1, 1 - (ys + 0.5) / h * 2, dep * 2 - 1, np.ones_like(dep)], -1)
    X = ndc @ np.linalg.inv(P)
    wy = X[..., 1] / X[..., 3]
    sky = (dep >= 0.999999) | (wy >= e[3] - 2.0)
    return dict(w=w, h=h, P=P, eye=e[:3], rgba=rgba, sky=sky)


def face_dirs(n):
    s = (np.arange(n) + 0.5) / n * 2 - 1
    tc, sc = np.meshgrid(s, s, indexing="ij")     # row j -> t, column i -> s (GL: row 0 is t = 0)
    one = np.ones_like(sc)
    return [np.stack(v, -1) for v in (
        (one, -tc, -sc), (-one, -tc, sc), (sc, one, tc), (sc, -one, -tc), (sc, -tc, one), (-sc, -tc, -one))]


def bilinear(img, x, y):
    h, w = img.shape[:2]
    x = np.clip(x - 0.5, 0, w - 1.001); y = np.clip(y - 0.5, 0, h - 1.001)
    x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int); fx = (x - x0)[..., None]; fy = (y - y0)[..., None]
    a = img[y0, x0]; b = img[y0, x0 + 1]; c = img[y0 + 1, x0]; d = img[y0 + 1, x0 + 1]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def bake_faces(views, cap, n):
    faces, cover = [], []
    for D in face_dirs(n):
        best = np.full(D.shape[:2], -1.0)
        out = np.zeros(D.shape[:2] + (4,))
        for v in views:
            Xw = np.concatenate([cap + D * 50.0, np.ones(D.shape[:2] + (1,))], -1)
            c = Xw @ v["P"]
            wv = c[..., 3]
            ok = wv > 1e-3
            nx = np.where(ok, c[..., 0] / np.where(ok, wv, 1), 9)
            ny = np.where(ok, c[..., 1] / np.where(ok, wv, 1), 9)
            score = 1 - np.maximum(np.abs(nx), np.abs(ny))
            take = ok & (score > 0.01) & (score > best)
            if not take.any():
                continue
            px = (nx + 1) * 0.5 * v["w"]; py = (1 - ny) * 0.5 * v["h"]
            col = bilinear(v["rgba"], px, py)
            sk = bilinear(v["sky"][..., None].astype(np.float64), px, py)[..., 0]
            col[..., 3] = 255.0 * (1.0 - sk)
            out[take] = col[take]
            best[take] = score[take]
        faces.append(np.clip(out + 0.5, 0, 255).astype(np.uint8))
        cover.append(best > 0)
    return faces, cover


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True); ap.add_argument("--warp", type=int, required=True)
    ap.add_argument("--out", required=True); ap.add_argument("--body", action="append", required=True)
    ap.add_argument("--cap", action="append"); ap.add_argument("--eye", type=float, default=60.0)
    ap.add_argument("--n", type=int, default=128); ap.add_argument("--top", type=float, default=0.0)
    ap.add_argument("--frame", type=int, default=60); ap.add_argument("--jobs", type=int, default=6)
    ap.add_argument("--keep", help="directory to keep the views and face PNGs in")
    a = ap.parse_args()
    tmp = a.keep or tempfile.mkdtemp(prefix="wbake.")
    os.makedirs(tmp, exist_ok=True)
    cfg = os.path.join(tmp, "bake.cfg")
    with open(cfg, "w") as f:   # the golden capture settings, HD on, every effect off but fx_water 2 (the level print)
        for l in open(os.path.join(ROOT, "docs/gbi-free/golden/capture.cfg")):
            if not l.startswith(("fx_", "hdtex")): f.write(l)
        f.write("hdtex 1\nfx_water 2\nfx_glow 0\nfx_rays 0\nfx_shadows 0\nfx_heat 0\ndebug 1\n")
    bodies, level = [], None
    for bi, spec in enumerate(a.body):
        pl, x0, z0, x1, z1 = [float(v) for v in spec.split(",")]
        cap = np.array([float(v) for v in a.cap[bi].split(",")]) if a.cap and bi < len(a.cap) else \
            np.array([(x0 + x1) / 2, pl + a.eye, (z0 + z1) / 2])
        top = a.top if a.top > 0 else pl + min(max(0.5 * max(x1 - x0, z1 - z0), 240.0), 1600.0)
        views = [(y, p) for y in YAWS for p in PITCHES] + TOP_VIEWS
        paths = [os.path.join(tmp, "b%d_v%02d.twb" % (bi, k)) for k in range(len(views))]
        with ThreadPoolExecutor(a.jobs) as ex:
            lv = list(ex.map(lambda k: run_view(a.bin, a.warp, cap, views[k][0], views[k][1], paths[k], a.frame, 640, 480, cfg),
                             range(len(views))))
        level = next((l for l in lv if l is not None), level)
        vs = [load_view(p) for p in paths if os.path.exists(p)]
        print("body %d: %d/%d views, cap %s, top %.0f" % (bi, len(vs), len(views), np.round(cap, 1), top))
        faces, cover = bake_faces(vs, cap, a.n)
        up = [c[: a.n // 2 + a.n // 4].mean() for c in cover]
        print("  coverage per face (+X -X +Y -Y +Z -Z): %s; sky share %.2f" %
              (" ".join("%.3f" % c.mean() for c in cover), np.mean([1 - f[..., 3].mean() / 255 for f in faces])))
        if a.keep:
            from PIL import Image
            for k, f in enumerate(faces):
                Image.fromarray(f).save(os.path.join(tmp, "b%d_face%d.png" % (bi, k)))
        bodies.append((pl, (x0, z0, x1, z1), top, cap, faces))
    if level is None:
        sys.exit("no [fxw] level line from the runs (is fx_water 2 / debug 1 reaching the binary?)")
    os.makedirs(a.out, exist_ok=True)
    path = os.path.join(a.out, "water_%d.twc" % level)
    with open(path, "wb") as f:
        f.write(b"TWC1" + struct.pack("<II", level, len(bodies)))
        for pl, box, top, cap, faces in bodies:
            f.write(struct.pack("<9fI", pl, box[0], box[1], box[2], box[3], top, cap[0], cap[1], cap[2], a.n))
            for fc in faces:
                f.write(fc.tobytes())
    print("wrote %s (%d bytes, level %d)" % (path, os.path.getsize(path), level))


if __name__ == "__main__":
    main()
