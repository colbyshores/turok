"""The static scene of the zoom shot: the union of every static mesh DRAW the engine staged over the
shot. A draw is keyed by (mesh, transform, material): Turok draws some sections twice (a decal /
second pass with another texture), so the mesh and transform alone are not unique. Each keeps the
record of its LAST non-culled stage (final-pose lights, texgen axes), and the list is in the engine's
stage order (latest frame's order first), which preserves pass order. Draws staged in only one frame
(the arrow follows the camera, so its transform changes every frame) are returned apart."""
import collections
import scene_dump as sd


def _key(r):
    m = r['mat']
    return (r['mesh'], r['mv'].round(1).tobytes(), m['tex'], m['combine'], m['render'], m['flags'], m['prim'])


def collect(D, nframes=60):
    frames = sd.frames(D)[:nframes]
    rec, frames_of, order, dyn_by_frame = {}, collections.defaultdict(set), [], {}
    per_frame = []
    for i, f in enumerate(frames):
        k = i + 1
        recs = sd.read_frame(f)
        dyn_by_frame[k] = [r for r in recs if r['kind'] != 'mesh']
        keys = []
        for r in recs:
            if r['kind'] != 'mesh':
                continue
            key = _key(r)
            frames_of[key].add(k)
            keys.append(key)
            if key not in rec or not r['culled']:
                rec[key] = r
        per_frame.append(keys)
    seen = set()
    for keys in reversed(per_frame):
        for key in keys:
            if key not in seen:
                seen.add(key); order.append(key)
    static, animated = [], []
    for key in order:
        r = dict(rec[key], frames=sorted(frames_of[key]))
        (static if len(frames_of[key]) > 1 else animated).append(r)
    return static, animated, dyn_by_frame
