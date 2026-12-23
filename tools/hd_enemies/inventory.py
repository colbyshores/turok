#!/usr/bin/env python3
"""Write docs/hd-enemies/CHECKLIST.md: every enemy and boss of the retail cart, counted from actor_dump's output.

usage: inventory.py <rom dir from actor_dump> <tex dir from texset_dump> <CHECKLIST.md>"""
import collections, csv, os, sys
import rom_actor
from rom_actor import NO_TEXTURE

NAMES = {1: 'Raptor', 2: 'Human (soldier, longhunter men, ancient warrior, cyborg, robosuit, demon)', 4: 'Dimetrodon',
         5: 'Triceratops', 8: 'Subterranean', 9: 'Leaper', 10: 'Alien (Purr-linn)', 11: 'Hulk', 12: 'Robot',
         14: 'Fish (harmless)', 15: 'Sludgeboy', 16: 'Plant', 20: 'Generic, red blood (animals)',
         21: 'Generic, green blood (insects)', 1000: 'Mantis (boss)', 1001: 'T-Rex (boss)', 1002: 'Campaigner (boss)',
         1003: 'Longhunter (boss)', 1004: 'Humvee (boss)', 2001: 'Bunker turret'}


def main():
    rom, tex, out = sys.argv[1:4]
    rows = [r for r in csv.DictReader(open(f'{rom}/instances.tsv'), delimiter='\t') if int(r['type']) in NAMES]
    frames = {int(r['set']): max(int(r['nbmp'] or 0), int(r['npal'] or 0))
              for r in csv.DictReader(open(f'{tex}/index.tsv'), delimiter='\t') if r['nbmp']}
    by_obj = collections.defaultdict(list)
    for r in rows:
        by_obj[int(r['object']), int(r['type'])].append(r)
    lines = []
    for (obj, typ), inst in sorted(by_obj.items(), key=lambda kv: (kv[0][1] >= 1000, -len(kv[1]))):
        a = rom_actor.Actor(f'{rom}/obj_{obj:04d}.bin')
        nodes = range(len(a.nodes))
        models = sorted({int(r['model']) for r in inst})
        tris, sects, mats = [], [], []
        for m in models:
            ss = [s for n in nodes for s in a.part(n, m)]
            tris.append(sum(len(s.tris) for s in ss))
            sects.append(len(ss))
            mats.append(len({(s.texset, s.flags, tuple(s.color), tuple(s.black), s.mult) for s in ss}))
        swaps = [f'{n}:{len(a.nodes[n].parts)}' for n in nodes if len(a.nodes[n].parts) > 1]
        sets = {s.texset for n in a.nodes for p in n.parts for s in p} - {NO_TEXTURE}
        animated = sorted((s for s in sets if frames.get(s, 1) > 1), key=lambda s: -frames[s])
        flags = 0
        for n in a.nodes:
            for p in n.parts:
                for s in p:
                    flags |= s.flags
        kinds = [k for k, b in (('reflective', rom_actor.REFLECT), ('masked', rom_actor.MASK), ('see-through', rom_actor.TRANSPARENT),
                                ('self-lit', rom_actor.SELF_ILLUM), ('prelit', rom_actor.PRELIT)) if flags & b]
        span = lambda v: str(v[0]) if min(v) == max(v) else f'{min(v)}-{max(v)}'
        lines.append((f'| {obj} | {typ} | {NAMES[typ]} | {len(inst)} | {span(tris)} | {span(sects)} | {span(mats)} | {len(nodes)} | '
                      f'{len(a.anims)} ({sum(x.frames for x in a.anims)}) | {",".join(map(str, models))} | '
                      f'{" ".join(swaps) if len(swaps) <= 8 else f"{len(swaps)} nodes, up to {max(len(n.parts) for n in a.nodes)}"} | '
                      f'{", ".join(f"{s} ({frames[s]})" for s in animated[:4]) + (" ..." if len(animated) > 4 else "")} | {", ".join(kinds)} | |'))
    with open(out, 'w') as f:
        f.write('''# Enemies and bosses: inventory and state

Counted from the retail cart by `tools/hd_enemies/inventory.py` (do not edit the table by hand, except the last column).
Placed = actors placed in the levels. Triangles, draws and materials are for the placed model indices. Draws = sections, one
draw each today. Materials = distinct texture, colour and flag sets, which is what a merged actor would draw at one texture
frame; nodes that show different frames of one texture add to it. Swaps = node:parts for nodes with more than one part.

| Object | Type | Name | Placed | Triangles | Draws | Materials | Joints | Animations (frames) | Model indices | Part swaps | Texture sets with frames | Material kinds | State |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
''')
        f.write('\n'.join(lines))
        f.write('''

Notes:
- Morphing nodes: none. `CGeometry__MorphInc` runs only for the portal device and simple instances, so no enemy or boss morphs.
- Declared in the source but never placed in a retail level: saber tiger, moschops, pteranodon, bad fish, ancient warrior and
  high priest as separate types, ceiling turret. Ancient warriors are the human model with other parts and textures.
- Human texture frames are picked per node by attack style (`CGameObjectInstance__GetHumanTextureIndex`), and the held
  weapon, shins and shoulders by `CGameObjectInstance__GetModelIndex`.
''')


main()
