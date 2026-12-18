#!/usr/bin/env python3
"""Far visibility guard (tools/check.sh --full gate `farvis`): nothing in view may vanish in the middle of the
draw distance and come back nearer.

Runs a GFX=egl host binary under the 3DS split policy (TUROK_FAR_SPLIT=1) at draw distance 2 and 3, with the
render camera moving in a straight line (TUROK_FARVIS_PATH), and reads the TUROK_FARVIS_CENSUS lines: per present,
every static (S opaque, T translucent), simple (p opaque, P translucent) and actor (A opaque, B translucent) the far
visibility policy says is in view (inside the visual frustum, active, in a state that draws), with its distance and
whether it drew. A VANISH is an object that drew, then failed to draw on a later present while still in view and
nearer than it was, then drew again: the waterfall of 2026-12-17, whatever the class. Scenery (S T p P) has no state
that hides it, so for scenery any miss in view is a failure (a pop-in too), not only the vanish. Actors can be out
of reach for a frame or two for reasons that are not distance (the far store builds one block a frame), so for them
only the vanish fails. The census ignores occlusion, so this is about the decision to draw, not about pixels.

The far budgets (tengine.h FARVIS_*) keep their candidates nearest first (tengine.c CEngineApp__FarListSlot), and
the census line names where each one cut this frame: tstaticcut and tsimplecut (the far translucent scenery budget,
FARVIS_FAR_DRAWS_MAX draws / FARVIS_FAR_VERTS_MAX vertices, spent on statics first, then simples) and stillcut
(FARVIS_STILL_MAX, opaque far still actors and devices). A miss at or past its class's cut is the policy working (the
farthest is what a full budget leaves out) and is counted as `budget`, not as a vanish. A far draw that
is waiting for its blocks (the far store builds one a frame) is counted as `waiting`, and fails only if it waits more
than PENDING_MAX presents in a row (store thrash). Anything else
that misses fails the gate, whatever its class. Objects the fog hides completely (CEngineApp__FarFoggedOut) are not
in view for the census.

Usage: python3 tools/farvis_monotonic.py BIN       (exit 0 and a PASS line when no vanish)
"""
import os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# warp, path "x0,y0,z0,x1,y1,z1,yaw,pitch,f0,f1": each walks 2700-3000 units, from the start or toward a waterfall
SCENES = [
    ("w1000-waterfall", 1000, "-4894,800,1205,-4894,800,3905,3.14159,-0.2,40,240"),
    ("w0-start",           0, "-1837,413,-3290,-1837,413,-6290,0,0,40,240"),
    ("w2000-start",     2000, "0,200,-13548,0,200,-10548,3.14159,0,40,240"),
    ("w3000-start",     3000, "-153,200,-535,-153,200,2465,3.14159,0,40,240"),
    ("w4000-start",     4000, "287,1514,-10353,287,1514,-7353,3.14159,0,40,240"),
]
DRAWDISTS = (2, 3)
HEAD = re.compile(r"^\[farvis\] f(\d+) .* tstaticcut=(-?\d+) tsimplecut=(-?\d+) stillcut=(-?\d+) :")
ENTRY = re.compile(r" ([STpPAB])(-?\d+)@(-?\d+),(-?\d+),(-?\d+):(\d+):([012])")
PENDING_MAX = 15    # presents a far draw may wait for its blocks (the far store builds one a frame) before it fails
# the budget (tengine.h FARVIS_*) a class's far draws go through, as an index into the census line's cuts:
# T, P -> the far translucent scenery budget (FARVIS_FAR_DRAWS_MAX / FARVIS_FAR_VERTS_MAX, statics first, then simples),
# A -> FARVIS_STILL_MAX. B (translucent actors and devices) is NOT covered by the far draws: they keep the gameplay
# distance (cost: a far still skeletal draw), so for B only a vanish fails.
CUT = {"T": 0, "P": 1, "A": 2}


def census(binary, warp, path, dd, tmp):
    cfg = Path(tmp) / ("dd%d.cfg" % dd)
    cfg.write_text("drawdist %d.0000\n" % dd)
    env = dict(os.environ)
    env.pop("DISPLAY", None)
    env.update(TUROK_FARVIS_CENSUS="1", TUROK_FARVIS_PATH=path, TUROK_CFG=str(cfg), TUROK_FAR_SPLIT="1",
               TUROK_CARTDATA=str(ROOT / "src/PR/cartdata.dat"), TUROK_ROM=str(ROOT / "baserom.us.v12.z64"),
               TUROK_PAK=str(Path(tmp) / "farvis.pak"), TUROK_WIN_W="160", TUROK_WIN_H="120",
               TUROK_FPS="0", TUROK_TICK_FPS="0", TUROK_WARP=str(warp), TUROK_MAX_FRAMES="250")
    out = subprocess.run([binary], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=300).stderr
    f0, f1 = (int(float(v)) for v in path.split(",")[8:10])
    frames = []     # (cuts, {key: (dist, drawn)})
    for line in out.decode("latin-1").splitlines():
        m = HEAD.match(line)
        if m and f0 + 2 <= int(m.group(1)) <= f1:
            cuts = tuple(int(m.group(i)) for i in (2, 3, 4))
            frames.append((cuts, {(k, int(ot), int(x), int(y), int(z)): (int(d), int(d1))
                                  for k, ot, x, y, z, d, d1 in ENTRY.findall(line)}))
    return frames


def budget_miss(kind, d, cuts):
    c = CUT.get(kind)
    return c is not None and cuts[c] >= 0 and d >= cuts[c] - 1


def vanishes(frames):
    """[(key, drawn-at, missed-at)]: drawn, then missed in view and nearer (not a budget cut), then drawn again"""
    hist = {}
    for cuts, fr in frames:
        for key, (d, how) in fr.items():
            # how: 1 drew, 2 waiting for its blocks (counts as drawn, unless it waits too long), 0 not drawn
            hist.setdefault(key, []).append((d, how != 0, budget_miss(key[0], d, cuts), how == 2))
    out, nbudget, npend = [], 0, 0
    for key, h in hist.items():
        nbudget += sum(1 for (_, dr, b, _) in h if not dr and b)
        npend += sum(1 for (_, _, _, p) in h if p)
        run = 0
        for (d, _, _, p) in h:
            run = run + 1 if p else 0
            if run > PENDING_MAX:
                out.append((key, -2, d))
                break
        if run > PENDING_MAX:
            continue
        h = [(d, dr, b) for (d, dr, b, _) in h]
        if key[0] in "STpP":
            miss = [d for (d, dr, b) in h if not dr and not b]
            if miss:
                out.append((key, -1, max(miss)))
                continue
        for j, (dj, drj, bj) in enumerate(h):
            if drj or bj:
                continue
            before = [d for (d, dr, _) in h[:j] if dr and d > dj]
            if before and any(dr for (_, dr, _) in h[j + 1:]):
                out.append((key, max(before), dj))
                break
    return out, nbudget, npend


def main():
    if len(sys.argv) != 2 or not os.access(sys.argv[1], os.X_OK):
        print(__doc__)
        return 2
    fail = 0
    with tempfile.TemporaryDirectory(prefix="farvis.") as tmp:
        for name, warp, path in SCENES:
            for dd in DRAWDISTS:
                frames = census(sys.argv[1], warp, path, dd, tmp)
                if len(frames) < 150:
                    print("farvis: %s dd%d: only %d census frames (no level, or no split?)" % (name, dd, len(frames)))
                    fail += 1
                    continue
                seen = {}
                for _, fr in frames:
                    for key, (_, how) in fr.items():
                        s = seen.setdefault(key[0], [0, 0])
                        s[0] += 1
                        s[1] += how == 1
                v, nbudget, npend = vanishes(frames)
                fail += len(v)
                print("farvis: %-16s dd%d frames=%d in-view/drawn %s budget-cut=%d waiting=%d vanish=%d" % (
                    name, dd, len(frames), " ".join("%s:%d/%d" % (k, s[0], s[1]) for k, s in sorted(seen.items())),
                    nbudget, npend, len(v)))
                for key, dfar, dnear in v[:8]:
                    if dfar == -2:
                        print("    %s%d @%d,%d,%d waited for its blocks more than %d presents (at %d)" % (key + (PENDING_MAX, dnear)))
                    elif dfar < 0:
                        print("    %s%d @%d,%d,%d missed in view (scenery), e.g. at %d" % (key + (dnear,)))
                    else:
                        print("    %s%d @%d,%d,%d drew at %d, missed at %d (in view), drew again nearer" % (key + (dfar, dnear)))
    print("farvis: %s" % ("PASS" if fail == 0 else "FAIL (%d objects vanished or scenery missed in view)" % fail))
    return 0 if fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
