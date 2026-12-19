#!/usr/bin/env python3
"""water_cube_bake.py -- build water_cubes.pak, the fx_water 2 reflection cubes, from the player's own ROM.

Run by tools/make_water_pack.sh (the build step; see README "Water reflections"). Everything comes out of the PC
renderer the player built and the ROM the player owns; the pack is a build artifact, never committed or shipped.

  water_cube_bake.py --bin <host egl turok> --rom <baserom.us.v12.z64> --out water_cubes.pak
                     [--top 128] [--levels 7,8,10] [--tex3ds tex3ds] [--jobs N] [--keep DIR]

1. Census. For one warp of every level (tools/tex_census_warps.txt) the game runs headless with TUROK_FXW_REGIONS:
   it writes the level's REGFLAG_HASWATER collision regions (pool, water elevation, corners) and the region
   signature (port/src/common/09_fxwater.inc). Pools smaller than MIN_POOL across get no probe (variant A there).
2. Probes. A pool's water is cut on the runtime's FXW_CELL grid (1024 units, aligned to 0); one probe per cell with
   water. The capture point lands ON the water: the centroid of the cell's water triangle nearest the centroid of the
   cell's water, at EYE units over the water elevation.
3. Views. The camera is put at the capture point (TUROK_FARVIS_PATH: position, yaw, pitch; the cull camera moves
   with it) for 28 views; each is dumped at the overlay point (TUROK_FXW_BAKE: no weapon, no HUD) with its depth and
   its exact world projection. Faces are resampled through each view's projection (best-centred view per texel).
   Sky = depth cleared or on/above the sky plane -> alpha 0 (the runtime composites the live sky there).
4. The proxy. The box the runtime runs the reflected ray to is FITTED to the surroundings from the views' depth:
   per horizontal axis the 25th percentile of the geometry's distance in that direction (elevation -5..45 deg),
   never inside the cell's water; the top = the 90th percentile of the geometry's height inside the walls. (The first
   prototype used the union of the water sections' boxes, 1536 x 1229 units at 1105 with its top 768 over the water,
   while the canyon walls stand 120-310 units from the capture point and rise ~320: steep reflected rays left the box
   through its top over open canyon and looked up the cube's sky: the "dome" near the camera.)
5. Encoding. Each face is flipped to the PICA's row order (texture memory row 0 = t = 1) and encoded by tex3ds
   (ETC1A4, Gaussian mips down to 8, the HD pack's settings); the runtime uploads the chains as-is on the 3DS and
   decodes them on the PC, from the level its render size wants (3DS 64, PC 64 / 128 / 256 by height, capped by
   --top).

Pack format: port/src/common/09_fxwater.inc ("the probes (the cube pack)"). Deterministic for the same ROM, tools
and options (views and probes sorted, no timestamps).
"""
import argparse, os, re, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
CELL = 1024.0          # = FXW_CELL in 09_fxwater.inc
EYE = 40.0             # capture height over the water (a wading eye)
MIN_POOL = 160.0       # a pool narrower than this in both axes gets no probe (variant A there)
YAWS = [i * np.pi / 4 for i in range(8)]
PITCHES = [-0.70, 0.0, 0.70]
TOP_VIEWS = [(y, 1.45) for y in (0.0, np.pi / 2, np.pi, 3 * np.pi / 2)]
VIEWS = [(y, p) for y in YAWS for p in PITCHES] + TOP_VIEWS


def run_game(binp, rom, warp, cfg, env_extra, frames, w=640, h=480):
    env = dict(os.environ)
    env.pop("DISPLAY", None)
    for k in ("TUROK_CARTDATA", "TUROK_FARVIS_PATH", "TUROK_FXW_BAKE", "TUROK_FXW_BAKE_FRAME", "TUROK_FXW_REGIONS"):
        env.pop(k, None)
    env.update({"TUROK_ROM": rom, "TUROK_CFG": cfg, "TUROK_FPS": "0", "TUROK_TICK_FPS": "0",
                "TUROK_MAX_FRAMES": str(frames), "TUROK_WIN_W": str(w), "TUROK_WIN_H": str(h), "TUROK_WARP": str(warp)})
    env.update(env_extra)
    return subprocess.run([binp], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=900)


def census(binp, rom, warp, cfg, tmp):
    path = os.path.join(tmp, "regions_%d.txt" % warp)
    run_game(binp, rom, warp, cfg, {"TUROK_FXW_REGIONS": path, "TUROK_PAK": path + ".pak"}, 80)
    if not os.path.exists(path):
        return None
    lines = open(path).read().split("\n")
    m = re.match(r"level (-?\d+) sig (\d+) n (\d+)", lines[0])
    tris = []
    for l in lines[1:]:
        v = l.split()
        if len(v) == 11:
            tris.append((int(v[0]), float(v[1]), np.array([float(x) for x in v[2:]]).reshape(3, 3)))
    return int(m.group(1)), int(m.group(2)), tris


def probes_of(tris):
    """[(elev, cell box, cap, water box in the cell)] for every grid cell of every pool large enough."""
    out = []
    pools = {}
    for p, e, t in tris:
        pools.setdefault(p, []).append((e, t))
    for p in sorted(pools):
        pts = np.concatenate([t for e, t in pools[p]])
        if np.ptp(pts[:, 0]) < MIN_POOL and np.ptp(pts[:, 2]) < MIN_POOL:
            continue
        elev = pools[p][0][0]
        cells = {}
        for e, t in pools[p]:
            c = t.mean(0)
            key = (int(np.floor(c[0] / CELL)), int(np.floor(c[2] / CELL)))
            cells.setdefault(key, []).append(t)
        for (cx, cz) in sorted(cells):
            ts = cells[(cx, cz)]
            cen = np.array([t.mean(0) for t in ts])
            area = np.array([0.5 * abs((t[1, 0] - t[0, 0]) * (t[2, 2] - t[0, 2]) - (t[2, 0] - t[0, 0]) * (t[1, 2] - t[0, 2])) for t in ts])
            mid = (cen * area[:, None]).sum(0) / max(area.sum(), 1e-6)
            k = int(np.argmin(((cen[:, [0, 2]] - mid[[0, 2]]) ** 2).sum(1)))
            cap = np.array([cen[k, 0], elev + EYE, cen[k, 2]])
            allp = np.concatenate(ts)
            wbox = (allp[:, 0].min(), allp[:, 2].min(), allp[:, 0].max(), allp[:, 2].max())
            cell = (cx * CELL, cz * CELL, (cx + 1) * CELL, (cz + 1) * CELL)
            out.append((elev, cell, cap, wbox))
    return out


def load_view(path):
    d = open(path, "rb").read()
    assert d[:4] == b"TWB2", path
    w, h = struct.unpack("<ii", d[4:12])
    P = np.frombuffer(d[12:76], "<f4").reshape(4, 4).astype(np.float64)
    e = np.frombuffer(d[76:92], "<f4").astype(np.float64)
    rgba = np.frombuffer(d[92:92 + w * h * 4], np.uint8).reshape(h, w, 4)[::-1].astype(np.float64)   # rows top-down
    dep = np.frombuffer(d[92 + w * h * 4:], "<f4").reshape(h, w)[::-1].astype(np.float64)
    ys, xs = np.mgrid[0:h, 0:w]
    ndc = np.stack([(xs + 0.5) / w * 2 - 1, 1 - (ys + 0.5) / h * 2, dep * 2 - 1, np.ones_like(dep)], -1)
    X = ndc @ np.linalg.inv(P)
    X = X[..., :3] / X[..., 3:4]
    sky = (dep >= 0.999999) | (X[..., 1] >= e[3] - 2.0)
    return dict(w=w, h=h, P=P, rgba=rgba, sky=sky, X=X)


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
    faces = []
    for D in face_dirs(n):
        best = np.full(D.shape[:2], -1.0)
        out = np.zeros(D.shape[:2] + (4,))
        for v in views:
            c = np.concatenate([cap + D * 50.0, np.ones(D.shape[:2] + (1,))], -1) @ v["P"]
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
    return faces


def fit_proxy(views, cap, wbox, elev):
    pts = np.concatenate([v["X"][::4, ::4][~v["sky"][::4, ::4]] for v in views])
    d = pts - cap
    hor = np.hypot(d[:, 0], d[:, 2]); el = np.degrees(np.arctan2(d[:, 1], np.maximum(hor, 1e-3)))
    walls = []
    for ax, sg in ((0, -1), (2, -1), (0, 1), (2, 1)):          # x0, z0, x1, z1
        other = 2 - ax
        m = (sg * d[:, ax] > 0) & (np.abs(d[:, other]) < np.abs(d[:, ax])) & (el > -5) & (el < 45)
        dist = np.percentile(sg * d[m, ax], 25) if m.sum() > 50 else 2000.0
        walls.append(cap[ax] + sg * dist)
    box = [min(walls[0], wbox[0] - 8), min(walls[1], wbox[1] - 8), max(walls[2], wbox[2] + 8), max(walls[3], wbox[3] + 8)]
    inside = (pts[:, 0] > box[0]) & (pts[:, 0] < box[2]) & (pts[:, 2] > box[1]) & (pts[:, 2] < box[3]) & (pts[:, 1] > elev)
    top = np.percentile(pts[inside, 1], 90) if inside.sum() > 50 else elev + 600.0
    return [float(b) for b in box], float(max(top, elev + 60.0))


def encode(face, tex3ds):
    """ETC1A4 mip chain (PICA tiled), image row 0 = memory row 0 = the face's t = 1 row."""
    with tempfile.TemporaryDirectory() as td:
        src, out = os.path.join(td, "f.png"), os.path.join(td, "f.raw")
        Image.fromarray(np.ascontiguousarray(face[::-1]), "RGBA").save(src)
        subprocess.run([tex3ds, "-f", "etc1a4", "-q", "high", "-m", "gaussian", "-z", "none", "-r", "-o", out, src],
                       check=True, capture_output=True)
        raw = open(out, "rb").read()
    if raw[0] != 0 or int.from_bytes(raw[1:4], "little") != len(raw) - 4:
        raise RuntimeError("unexpected tex3ds raw header")
    return raw[4:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True); ap.add_argument("--rom", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--top", type=int, default=128); ap.add_argument("--levels")
    ap.add_argument("--tex3ds", default="tex3ds"); ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--keep", help="keep the views, faces and census in this directory")
    a = ap.parse_args()
    tmp = a.keep or tempfile.mkdtemp(prefix="wbake.")
    os.makedirs(tmp, exist_ok=True)
    cfg = os.path.join(tmp, "bake.cfg")
    with open(cfg, "w") as f:   # the golden capture settings, every effect off, the N64 textures (no pack needed)
        for l in open(os.path.join(ROOT, "docs/gbi-free/golden/capture.cfg")):
            if not l.startswith(("fx_", "hdtex")): f.write(l)
        f.write("hdtex 0\nfx_water 0\nfx_glow 0\nfx_rays 0\nfx_shadows 0\nfx_heat 0\n")
    warps = {}
    for l in open(os.path.join(ROOT, "tools/tex_census_warps.txt")):
        v = l.split()
        if len(v) == 2 and not l.startswith("#"):
            warps.setdefault(int(v[1]), int(v[0]))
    want = set(int(x) for x in a.levels.split(",")) if a.levels else None
    levels = []
    with ThreadPoolExecutor(a.jobs) as ex:
        res = list(ex.map(lambda L: (L, census(a.bin, a.rom, warps[L], cfg, tmp)),
                          [L for L in sorted(warps) if want is None or L in want]))
    for L, c in res:
        if not c:
            print("[waterpack] level %d: no census (the run wrote nothing)" % L); continue
        lv, sig, tris = c
        probes = probes_of(tris)
        print("[waterpack] level %d: %d water regions, %d probes" % (lv, len(tris), len(probes)))
        if probes:
            levels.append((lv, sig, warps[L], probes))
    blobs, index = [], []
    for lv, sig, warp, probes in levels:
        recs = []
        for pi, (elev, cell, cap, wbox) in enumerate(probes):
            paths = [os.path.join(tmp, "L%d_p%d_v%02d.twb" % (lv, pi, k)) for k in range(len(VIEWS))]
            def view(k):
                y, p = VIEWS[k]
                run_game(a.bin, a.rom, warp, cfg, {
                    "TUROK_PAK": paths[k] + ".pak", "TUROK_FXW_BAKE": paths[k], "TUROK_FXW_BAKE_FRAME": "60",
                    "TUROK_FARVIS_PATH": "%f,%f,%f,%f,%f,%f,%f,%f,0,0" % (cap[0], cap[1], cap[2], cap[0], cap[1], cap[2], y, p)}, 100)
            with ThreadPoolExecutor(a.jobs) as ex:
                list(ex.map(view, range(len(VIEWS))))
            vs = [load_view(p) for p in paths if os.path.exists(p)]
            if len(vs) < len(VIEWS):
                print("[waterpack] level %d probe %d: %d/%d views, skipped" % (lv, pi, len(vs), len(VIEWS))); continue
            faces = bake_faces(vs, cap, a.top)
            box, top = fit_proxy(vs, cap, wbox, elev)
            chains = [encode(f, a.tex3ds) for f in faces]
            if a.keep:
                for k, f in enumerate(faces):
                    Image.fromarray(f).save(os.path.join(tmp, "L%d_p%d_face%d.png" % (lv, pi, k)))
            for p in paths:
                if not a.keep: os.remove(p)
                if os.path.exists(p + ".pak"): os.remove(p + ".pak")
            nlev = 0; s = a.top
            while s >= 8: nlev += 1; s //= 2
            recs.append((elev, cell, box, top, cap, nlev, chains))
            print("[waterpack] level %d probe %d: cap (%.0f, %.0f, %.0f), box (%.0f,%.0f)-(%.0f,%.0f), top %.0f" %
                  (lv, pi, cap[0], cap[1], cap[2], box[0], box[1], box[2], box[3], top))
        if recs:
            index.append((lv, sig, recs))
    # write: header, index, probe records, data
    hdr_len, ix_len, pr_len = 32, 16 * len(index), 68 * sum(len(r) for _, _, r in index)
    data_off = hdr_len + ix_len + pr_len
    ix, prs, data, poff = b"", b"", b"", hdr_len + ix_len
    for lv, sig, recs in index:
        ix += struct.pack("<iIII", lv, sig, len(recs), poff)
        poff += 68 * len(recs)
        for elev, cell, box, top, cap, nlev, chains in recs:
            fb = len(chains[0])
            prs += struct.pack("<f4f4ff3fIIII", elev, *cell, *box, top, *cap, a.top, nlev, data_off + len(data), fb)
            data += b"".join(chains)
    blob = b"TRKWCP01" + struct.pack("<IIIIII", 1, len(index), hdr_len, data_off + len(data), a.top, 0) + ix + prs + data
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    open(a.out, "wb").write(blob)
    print("[waterpack] wrote %s: %d levels, %d probes, %d bytes" % (a.out, len(index), sum(len(r) for _, _, r in index), len(blob)))


if __name__ == "__main__":
    main()
