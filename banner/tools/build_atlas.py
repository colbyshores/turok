"""Stage 1b: pack the baked scene's textures and place its triangles in atlas space.

Classes (each becomes one CGFX mesh/material):
  ground  the one heavily tiled ground texture: its own 32x32 RGB565 texture with HARDWARE repeat
  A       opaque draws: one 256x256 RGB565 atlas
  B       cutout + blended draws: one 256x256 RGBA4 atlas (cutout alpha binarised at the engine's
          TEX_EDGE threshold 0.19; blended alpha kept); one material with alpha test + blend
Budget steps (handoff §11): never-seen geometry is already culled (bake_scene); if a page does not
fit, (1) halve the textures only pass-by objects use, (2) drop the pre-tiling where that adds the
fewest triangles; if it still does not fit the build stops (the handoff says: stop and ask).
"""
import os, pickle, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import atlas

GROUND = 0xd6ba8872dc490db
EDGE_REF = 0.19
PASSBY_Z = 28.0           # an object entirely nearer than this to the final eye is only seen in passing
WHITE = 'white'


def page_of(mode):
    return 'A' if mode == 'opaque' else 'B'


MAG_HALVE = 0.6


def halve(v, pg):
    v[0] = v[0].reshape(v[0].shape[0] // 2, 2, v[0].shape[1] // 2, 2, 4).mean((1, 3))
    if pg == 'B' and all(d['mode'] == 'cutout' for d in v[5]):
        v[0][..., 3] = (v[0][..., 3] > 0.5).astype(float)
    v[3] = atlas.needs(np.concatenate([d['uv'] for d in v[5]]), v[1], v[0].shape)[1]


def main(scene_dir):
    S = pickle.load(open(os.path.join(scene_dir, 'scene.pkl'), 'rb'))
    draws, textures = S['draws'], S['textures']
    groups = {}
    for t in draws:
        if t['tex'] == GROUND:
            continue
        key = (t['tex'], page_of(t['mode'])) if t['tex'] else (WHITE, page_of(t['mode']))
        groups.setdefault(key, []).append(t)
    entries = {'A': {}, 'B': {}}
    scale = {}
    for (h, pg), ds in groups.items():
        if h == WHITE:
            entries[pg][h] = (np.ones((4, 4, 4)), ('clamp', 'clamp'), (1, 1), (2, 2))
            continue
        img, wr = textures[h]
        img = img.copy()
        if pg == 'B' and all(d['mode'] == 'cutout' for d in ds):
            img[..., 3] = (img[..., 3] > EDGE_REF).astype(float)
        uv = np.concatenate([d['uv'] for d in ds])
        rep, pad = atlas.needs(uv, wr, img.shape)
        passby = max(d['zfinal'].max() for d in ds) < PASSBY_Z
        entries[pg][h] = [img, wr, rep, pad, passby, ds]
    log = []

    def try_pack(pg):
        ent = {k: tuple(v[:4]) for k, v in entries[pg].items()}
        return atlas.pack(ent)

    pages = {}
    for pg in ('A', 'B'):
        res = try_pack(pg)
        if res is None:
            # step 0: a texture never shown above MAG_HALVE banner pixels per texel loses nothing
            for h, v in entries[pg].items():
                if h != WHITE and S['mag'].get(h, 99) < MAG_HALVE and min(v[0].shape[:2]) >= 32:
                    halve(v, pg)
                    log.append('%s: halved minified texture %x (peak %.2f px/texel) -> %dx%d' % (pg, h, S['mag'][h], v[0].shape[1], v[0].shape[0]))
            res = try_pack(pg)
        if res is None:
            for h, v in entries[pg].items():
                if h != WHITE and v[4] and v[0].shape[0] >= 32 and v[0].shape[1] >= 32:
                    halve(v, pg)
                    log.append('%s: halved pass-by-only texture %x -> %dx%d' % (pg, h, v[0].shape[1], v[0].shape[0]))
            res = try_pack(pg)
        while res is None:
            best = None
            for h, v in entries[pg].items():
                if h == WHITE or v[2] == (1, 1):
                    continue
                saved = atlas.tile_image(*v[:4]).size - atlas.tile_image(v[0], v[1], (1, 1), v[3]).size
                extra = sum(len(atlas.place_tris(d['pos'], d['uv'], d['col'], v[1], (1, 1))[0]) - len(d['pos']) for d in v[5])
                cost = extra / max(saved, 1)
                if best is None or cost < best[0]:
                    best = (cost, h, extra)
            if best is None:
                raise SystemExit('atlas page %s does not fit even untiled: STOP (handoff: ask the owner)' % pg)
            entries[pg][best[1]][2] = (1, 1)
            log.append('%s: untiled %x (+%d triangles)' % (pg, best[1], best[2]))
            res = try_pack(pg)
        pages[pg] = res
    # place triangles
    out = {c: dict(pos=[], uv=[], col=[], obj=[]) for c in ('ground', 'A', 'B')}
    for t in draws:
        if t['tex'] == GROUND:
            c = 'ground'
            p, u, col = t['pos'], t['uv'], t['col']
        else:
            c = page_of(t['mode'])
            h = t['tex'] if t['tex'] else WHITE
            img, wr, rep, pad = entries[c][h][:4]
            if h == WHITE:
                p, u, col = t['pos'], np.full(t['pos'].shape[:2] + (2,), 0.5), t['col']
            else:
                p, u, col = atlas.place_tris(t['pos'], t['uv'], t['col'], wr, rep)
            u = atlas.to_atlas_uv(u, pages[c][1][h])
        out[c]['pos'].append(p); out[c]['uv'].append(u); out[c]['col'].append(col)
        out[c]['obj'].append(np.full(len(p), t['obj']))
    res = {}
    for c, v in out.items():
        res[c] = {k: np.concatenate(v[k]) for k in ('pos', 'uv', 'col', 'obj')}
    res['pages'] = {pg: pages[pg][0] for pg in pages}
    res['ground_tex'] = textures[GROUND][0]
    res['log'] = log
    pickle.dump(res, open(os.path.join(scene_dir, 'atlas.pkl'), 'wb'))
    for l in log:
        print(l)
    for c in ('ground', 'A', 'B'):
        print('%-6s %5d triangles' % (c, len(res[c]['pos'])))
    return res


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', 'build', 'scene'))
