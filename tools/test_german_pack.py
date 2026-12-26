#!/usr/bin/env python3
"""The encoders of tools/german/make_german_pack.py against the cart itself: the three objects' US geometry and every texture
set, taken apart and put together again, must come out byte for byte. Needs the ROM (skips without it), not the mod.

usage: tools/test_german_pack.py [baserom.us.v12.z64]"""
import os
import subprocess
import struct
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, f'{HERE}/german')
import cart                      # noqa: E402
import make_german_pack as pack  # noqa: E402


class Section:
    pass


def triangles(stream, nverts):
    """The absolute vertices of a polygon stream, by walking the vertex cache as the engine does."""
    rows, slot, out, i = [struct.unpack('>H', r)[0] for r in cart.us_rows(stream)], [-1] * 32, [], 0
    first, load = 0, 0
    while i < len(rows):
        n, at = (32, 0) if not load else (16, 0 if load & 1 else 16)
        for k in range(min(n, nverts - first)):
            slot[at + k] = first + k
        first, load = first + n, load + 1
        while i < len(rows):
            w = rows[i]
            i += 1
            out.append([slot[w & 31], slot[w >> 5 & 31], slot[w >> 10 & 31]])
            if w & 0x8000:
                break
    return np.array(out)


def section(block):
    head, stream, verts = cart.is_blocks(block)
    s, rows = Section(), cart.unplanes(verts)
    v = np.array([struct.unpack('>4h2h3bB', r) for r in rows])
    s.pos, s.uv, s.normal, s.tris = v[:, :3], v[:, 4:6], v[:, 6:9], triangles(stream, len(rows))
    return cart.is_pack([head[:20], pack.polystream(s.tris, len(rows)), pack.vertices(s)])


def geometry(block):
    info, nodes = cart.is_blocks(block)
    out = []
    for node in cart.is_blocks(nodes):
        kids, index, parts = cart.is_blocks(node)
        rows = cart.us_rows(index)
        parts = [cart.is_pack([section(s) for s in cart.is_blocks(p)]) for p in cart.is_blocks(parts)]
        out.append(cart.is_pack([kids, cart.us_pack(4, rows), cart.is_pack(parts)]))
    return cart.is_pack([info, cart.is_pack(out)])


def main():
    rom = sys.argv[1] if len(sys.argv) > 1 else f'{HERE}/../baserom.us.v12.z64'
    if not os.path.exists(rom):
        print('test_german_pack: PASS (skipped: no ROM)')
        return
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([f'{HERE}/german/make_german_pack.sh', '--blocks', rom, d], check=True)
        read = lambda n: open(f'{d}/{n}', 'rb').read()
        for n in pack.MODELS:
            b = read(f'geo_{n:04d}.bin')
            assert geometry(b) == b, f'object {n}: the geometry does not come out as it went in'
            broken = bytearray(b)
            broken[-1] ^= 1                                 # the control: a vertex alpha the encoder would never write
            assert geometry(bytes(broken)) != bytes(broken)
        sets = [f for f in sorted(os.listdir(d)) if f.startswith('tex_')]
        sets = [(f, b) for f, b in ((f, read(f)) for f in sets) if cart.is_block(b, 0)[0] in (pack.CI8, pack.CI4, pack.CI4_IA)]
        for f, b in sets:
            fmt, bitmaps, palettes = cart.is_blocks(b)
            assert cart.is_pack([fmt, cart.is_pack(cart.is_blocks(bitmaps)), cart.is_pack(cart.is_blocks(palettes))]) == b, f
    print(f'test_german_pack: PASS ({len(pack.MODELS)} objects, {len(sets)} texture sets rebuilt byte for byte)')


if __name__ == '__main__':
    main()
