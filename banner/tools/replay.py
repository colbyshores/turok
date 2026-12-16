"""Replay one dumped engine frame through the software rasterizer (validation of the dump + raster).
  python replay.py <dump-dir> <frame-file-index> <out.png> [W H]"""
import sys, numpy as np
from PIL import Image
import scene_dump as sd, engine_view as ev, raster

def render_frame(D, path, W=320, H=240, clear=(0, 0, 0)):
    recs = sd.read_frame(path)
    sel = sd.cc_table(D)
    draws = ev.draws_for_frame(recs, sel, ev.Textures(D), ev.Meshes(D))
    tg = raster.Target(W, H, clear)
    for d in draws:
        tg.draw(d['rec']['proj'].astype(np.float64), d)
    return tg.image()

if __name__ == '__main__':
    D, n, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    W, H = (int(sys.argv[4]), int(sys.argv[5])) if len(sys.argv) > 5 else (320, 240)
    img = render_frame(D, sd.frames(D)[n], W, H)
    Image.fromarray(img).save(out)
