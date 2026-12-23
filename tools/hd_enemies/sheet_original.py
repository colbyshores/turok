"""Sheets of the original actors: every human style, then every other enemy and boss, in their first animation.
blender.sh sheet_original.py <outdir>"""
import csv, math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bl_actor as B, human, rom_actor
import numpy as np

out = B.args()[0]
os.makedirs(out, exist_ok=True)
rows = [r for r in csv.DictReader(open(f'{B.DATA}/rom/instances.tsv'), delimiter='\t')]


def sheet(name, cast, columns, turn=0.6, px=300):
    """Each cast member (actor, model_of, frame_of, animation) in its own cell, scaled to fill it."""
    B.clear()
    n_rows = math.ceil(len(cast) / columns)
    for i, (actor, model_of, frame_of, anim) in enumerate(cast):
        pose = actor.pose(actor.anims[anim], 0)
        lo, hi = B.body_extent(actor, pose, model_of)
        at = B.cell((i % columns, 0, -(i // columns)), (lo + hi) / 2, 0.9 / float(np.linalg.norm(hi - lo)), turn)
        B.place(B.original(actor, model_of, frame_of, f'a{i}'), pose, at)
    B.sheet_scene(px * columns, px * n_rows, ((columns - 1) / 2, 0, -(n_rows - 1) / 2), columns)
    B.render(f'{out}/{name}.png')


H = rom_actor.Actor(f'{B.DATA}/rom/obj_0476.bin')
styles = sorted({(int(r['style']), int(r['model'])) for r in rows if r['type'] == '2'})
sheet('orig_humans', [(H, human.model(s, m, human.WEAPONS.get(s, (m,))[0], 2 if s in human.SHINS else 3), human.texture(s, i % 7), 0)
                      for i, (s, m) in enumerate(styles)], 8)
load = lambda o: (rom_actor.Actor(f'{B.DATA}/rom/obj_{o:04d}.bin'), lambda n: 0, lambda n: 0, 0)
sheet('orig_enemies', [load(o) for o in (478, 468, 469, 474, 487, 465, 475, 488, 470, 467, 471, 481, 473, 489, 472, 490, 492, 658)], 6)
sheet('orig_bosses', [load(o) for o in (477, 466, 491, 479, 480)], 5, px=400)
