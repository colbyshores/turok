"""Sky backdrop: the engine's own sky draw at the FINAL camera (wide dump), seen through the banner's
rest mapping and the HOME camera, over the frame clear (the fog colour), resized to the texture."""
import os, sys, numpy as np
from PIL import Image
import scene_dump as sd, engine_view as ev, raster, banner_map as bm

def main(D, out, size=(128, 64), frame=40):
    recs = sd.read_frame(sd.frames(D)[frame - 1])
    sel = sd.cc_table(D)
    fogc = next(np.array(r['mat']['fog'][:3]) / 255.0 for r in recs if r['kind'] == 'mesh' and r['mat']['flags'] & 1)
    sky = [d for d in ev.draws_for_frame([r for r in recs if r['kind'] == 'dyn' and r['mat']['combine'] == 32],
                                          sel, ev.Textures(D), ev.Meshes(D))]
    mp = bm.Mapping(1000.0 / 1024.0, False)
    tg = raster.Target(800, 480, fogc)
    for d in sky:
        d = dict(d); d['pos'] = mp.rest(d['pos']); d['ztest'] = False
        tg.draw(bm.home_proj(), d)
    img = Image.fromarray(tg.image()).resize(size, Image.LANCZOS)
    img.save(out)
    print('sky', out, 'fog/clear colour', (fogc * 255).round())

if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.environ.get('BANNER_DUMP', '/tmp/turok_bnr/dump3'),
         sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'build', 'scene', 'sky.png'))
