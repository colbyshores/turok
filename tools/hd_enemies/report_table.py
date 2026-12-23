#!/usr/bin/env python3
"""The per-model table of docs/hd-enemies/REPORT.md, counted from the built models and their checks. Prints Markdown.
usage: report_table.py [look ...]      default: every look that was built"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import looks, pack_models as P, rom_actor

DATA = P.DATA


def row(name):
    look = looks.LOOKS[name]
    actor = rom_actor.Actor(f'{DATA}/rom/obj_{look.object:04d}.bin')
    sect = [(n, s) for n in range(len(actor.nodes)) for s in look.part(actor, n) if len(s.tris)]
    gear = [s for n, s in sect if not look.is_body(n, s)]
    mats = len({(s.texset, s.flags, tuple(s.color), tuple(s.black), s.mult) for s in gear})
    check = json.load(open(f'{DATA}/sheets/{name}/check.json'))
    cells = [name, str(look.object), str(sum(len(s.tris) for _, s in sect)), str(len(sect))]
    draws = {}
    for level in look.levels:
        z = np.load(f'{DATA}/build/{name}/{level}.npz')
        w = np.clip(np.round(z['w'] * 62), 0, 31).astype(int)
        at = {n: k for k, n in enumerate(actor.order)}
        draws[level] = mats + sum(len(P.split_by_bones(z['f'][z['group'] == g], z['a'], z['b'], w, at))
                                  for g in range(look.groups) if (z['group'] == g).any())
    gt = sum(len(s.tris) for s in gear)
    cells += [f'{check[l]["triangles"] + gt:,}' if l in check else '-' for l in ('pc', 'close', 'mid')]
    cells += ['/'.join(str(draws[l]) for l in look.levels),
              '/'.join(f'{check[l]["two_weights"]:.0%}' if 'two_weights' in check[l] else 'rigid' for l in ('pc', 'close'))]
    bad = sorted({f'{l}: {x}' for l in check for x in check[l].get('fail', ())})
    return cells + [', '.join(bad) or 'pass', f'`sheets/{name}/`']


if __name__ == '__main__':
    names = sys.argv[1:] or [n for n in looks.LOOKS if os.path.exists(f'{DATA}/sheets/{n}/check.json')]
    print('| Model | Object | Original triangles | Original draws | New: PC | 3DS close | 3DS mid | Draws by level | Two bones PC/close | Checks | Sheets |')
    print('|' + '---|' * 11)
    for n in names:
        print('| ' + ' | '.join(row(n)) + ' |')
