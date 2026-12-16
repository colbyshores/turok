"""Score the software replay of dumped frames against the engine's own captures (same frame)."""
import sys, numpy as np
from PIL import Image
import scene_dump as sd, replay

def score(a, b):
    return float(np.abs(a.astype(float) - b.astype(float)).mean())

if __name__ == '__main__':
    D = sys.argv[1]; idxs = [int(x) for x in sys.argv[2].split(',')]; off = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    out = sys.argv[4] if len(sys.argv) > 4 else None
    tiles = []
    for n in idxs:
        recs = sd.read_frame(sd.frames(D)[n])
        fogc = next((tuple(r['mat']['fog'][:3]) for r in recs if r['kind'] == 'mesh'), (0, 0, 0))
        rep = replay.render_frame(D, sd.frames(D)[n], 320, 240, np.array(fogc) / 255.0)
        cap = np.array(Image.open('%s/cap/cap_%05d.png' % (D, n + off)).convert('RGB').resize((320, 240), Image.BILINEAR))
        print('frame %d (cap %d): mean |diff| = %.2f / 255' % (n, n + off, score(rep, cap)))
        tiles.append(np.hstack([rep, cap, np.clip(np.abs(rep.astype(int) - cap.astype(int)) * 3, 0, 255).astype(np.uint8)]))
    if out:
        Image.fromarray(np.vstack(tiles)).save(out)
