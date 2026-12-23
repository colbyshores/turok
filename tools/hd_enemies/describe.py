#!/usr/bin/env python3
"""List an actor's nodes: parent, place in the first pose, and what each draws. describe.py <object> [model]"""
import os, sys
import numpy as np
import rom_actor

DATA = os.environ.get('HD_ENEMIES_DATA', '/mnt/nas/Development/turok/run-data/hd-enemies')
a = rom_actor.Actor(f'{DATA}/rom/obj_{int(sys.argv[1]):04d}.bin')
m = int(sys.argv[2]) if len(sys.argv) > 2 else 0
pose = a.pose(a.anims[0], 0)
for n in a.order:
    s = a.part(n, m)
    sets = ' '.join(f'{x.texset if x.texset != rom_actor.NO_TEXTURE else "-"}/{x.flags:x}:{len(x.tris)}' for x in s if len(x.tris))
    size = np.ptp(np.concatenate([x.pos for x in s if len(x.pos)]), 0).tolist() if any(len(x.pos) for x in s) else ''
    print(f'{n:3d} <{a.parent[n]:3d}  at {pose[n][3, :3].round().astype(int).tolist()}  {size}  {sets}')
