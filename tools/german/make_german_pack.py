#!/usr/bin/env python3
"""make_german_pack.py - build german.pak (port/include/turok_german.h) from robotsde.kpf and the user's US ROM.

usage: make_german_pack.py <robotsde.kpf> <cart_blocks dir> <mkvoicepack> <out/german.pak>      (run by make_german_pack.sh)

What goes in, all of it in the cart's own formats, so the engine's loader reads it like any other block:
  - the geometry of the three objects the German cart changed: the human (six robots), the Longhunter, the triceratops with its
    rider. The animations, bounds and events stay the US cart's: the skeletons are the same, joint for joint;
  - the texture sets those models use and the US cart does not have. One it does have keeps its US number;
  - the six waves the German cart changed, as DSP-ADPCM (a voice pack of their own), and the one sound that uses another wave.
The output is mod and ROM data: it is never committed."""
import glob
import os
import struct
import subprocess
import sys
import tempfile
import zlib

import numpy as np

import cart
import kpf

MODELS = {476: 'dyn_human_grunt01', 479: 'dyn_human_longhunter', 492: 'dyn_monster_rider'}
SET_BASE = 0x8000               # turok_german.h TUROK_GERMAN_SET: a section's number of a German texture set
WAVES = {63: 'hmflnc1p', 64: 'hmflnc3p', 65: 'death3ap', 67: 'death2p', 68: 'death3p', 69: 'scream1p'}  # by sample number
# The archive's other waves are the US ROM's, sample for sample. "Human fall grunt" plays the robot's voice instead of a grunt:
SOUNDS = [(513, 187, 0xC496)]   # sound type (sfx.h SOUND_GENERIC_128), sample number, pitch: -1200 cents as the cart's short float
TEXTURED, REFLECTS = 1 << 3, 1 << 4                             # matdefs.h
GLOWS = 1 << 1 | 1 << 2 | TEXTURED | 1 << 8 | 1 << 10           # lit by itself, two-sided, transparent, pseudo-coloured
WHITE, BLACK = (255, 255, 255, 255), (0, 0, 0, 255)
CI8, CI4, CI4_IA = 0, 1, 3      # romstruc.h TEXTURE_FORMAT_*
VERTEX_CACHE = 32


def die(msg):
    sys.exit(f'make_german_pack: {msg}')


# ---- textures ----

class Textures:
    """Numbers for the images: a US set with the same texels and palettes, else a new set."""

    def __init__(self, archive, blocks):
        self.zip, self.sets, self.number = archive, [], {}
        self.known = {}
        for path in sorted(glob.glob(f'{blocks}/tex_*.bin')):
            with open(path, 'rb') as f:
                self.known.setdefault(texels(f.read()), int(path[-8:-4]))

    def get(self, image):
        """(set number, texels across one unit of u, of v)"""
        stem = image[:-6]                                       # textures/tex_n64_NNNN_PP.png
        if stem not in self.number:
            names = self.zip.names(stem)
            px = np.stack([self.zip.image(n) for n in names])
            w = px.shape[2]
            if w == 128:                                        # wider than the texture memory: a tile and its repeat
                if (px[:, :, 64:] != px[:, :, :64]).any():
                    die(f'{stem}: 128 wide and not a repeated half')
                px = px[:, :, :64]
            block = texture_set(px)
            n = self.known.setdefault(texels(block), SET_BASE + len(self.sets))
            if n == SET_BASE + len(self.sets):
                self.sets.append(block)
            self.number[stem] = n, w, px.shape[1]
        return self.number[stem]


def texels(block):
    """What a texture set draws: its size and the colours of every animation frame (bitmap f % bitmaps, palette f % palettes)."""
    fmt, bitmaps, palettes = cart.is_blocks(block)
    if fmt[0] not in (CI8, CI4, CI4_IA):
        return None, bytes(block)
    w, h, frames = 1 << fmt[2], 1 << fmt[3], []
    bitmaps = [np.frombuffer(b, 'u1') for b in cart.is_blocks(bitmaps)]
    if fmt[0] != CI8:
        bitmaps = [np.stack([b >> 4, b & 15], 1).reshape(-1) for b in bitmaps]
    palettes = [np.resize(np.frombuffer(p, '>u2'), 256).astype('>u2') for p in cart.is_blocks(palettes)]
    for f in range(max(len(bitmaps), len(palettes))):
        frames.append(palettes[f % len(palettes)][bitmaps[f % len(bitmaps)][:w * h]].tobytes())
    return fmt[0] == CI4_IA, w, h, tuple(frames)


def texture_set(px):
    """One bitmap and a palette per image: the images of one set differ in their palettes only."""
    n, h, w = px.shape[:3]
    ia = (px[..., 3] != 255).any()
    if ia:
        if (px != px[..., :1]).any() or (px % 17).any():
            die('a translucent image that is not a 4-bit intensity')
        entry = px[..., 0].astype(int) * 0x101
    else:
        if (px[..., :3] & 7).any():
            die('an image with more than 5 bits a channel')
        r, g, b = (px[..., k].astype(int) >> 3 for k in range(3))
        entry = r << 11 | g << 6 | b << 1 | 1
    texel = entry.reshape(n, -1).T                              # what each texel is under every palette
    rows, index = np.unique(texel, axis=0, return_inverse=True)
    index = index.reshape(-1)
    if len(rows) > 256 or (ia and len(rows) > 16):
        die(f'{len(rows)} colours in one set')
    size = 16 if len(rows) <= 16 else 256
    palettes = [np.r_[rows[:, p], np.zeros(size - len(rows), int)].astype('>u2').tobytes() for p in range(n)]
    bitmap = index.astype('u1') if size == 256 else (index[::2] << 4 | index[1::2]).astype('u1')
    fmt = bytes([CI4_IA if ia else CI8 if size == 256 else CI4, 1, w.bit_length() - 1, h.bit_length() - 1, 255, 0, 0, 0])
    return cart.is_pack([fmt, cart.is_pack([bitmap.tobytes()]), cart.is_pack(palettes)])


# ---- geometry ----

def polystream(tris, nverts):
    """The cart's triangle list: each field is a slot of the RSP's 32-vertex cache, which is loaded once in full and then half at
    a time (geometry.c turokNativeBuildSectionMesh). A triangle goes to the first load that has all three of its vertices."""
    half = VERTEX_CACHE // 2
    loads = 1 + max(0, -(-(nverts - VERTEX_CACHE) // half))
    out, slot, tri = [], [-1] * VERTEX_CACHE, 0
    for load in range(loads):
        first, count, at = (0, VERTEX_CACHE, 0) if not load else (VERTEX_CACHE + half * (load - 1), half, 0 if load & 1 else half)
        for i in range(min(count, nverts - first)):
            slot[at + i] = first + i
        end, run = first + count, len(out)
        while tri < len(tris) and tris[tri].max() < end:
            try:
                a, b, c = (slot.index(v) for v in tris[tri])
            except ValueError:
                die('a triangle spans more than the vertex cache')
            out.append(a | b << 5 | c << 10)
            tri += 1
        if len(out) == run:
            die('a vertex load without a triangle')
        out[-1] |= 0x8000
    if tri != len(tris):
        die('triangles left over')
    return cart.us_pack(2, [struct.pack('>H', p) for p in out])


def vertices(s):
    rows = [struct.pack('>4h2h3bB', *p, 0, *t, *n, 255) for p, t, n in zip(s.pos, s.uv, s.normal)]
    return struct.pack('>2I', 16, len(rows)) + cart.planes(rows)


def material(archive, textures, name, fallback):
    """The 20 bytes of a section: texture set, flags, colour, second colour, texture steps per unit."""
    m = archive.materials.get(name)
    if m is None:
        if name not in fallback:
            die(f'{name}: neither the archive nor the US cart has it')
        return fallback[name]
    rgb = os.path.basename(m.image)
    if rgb.startswith('texff'):                                 # a plain colour, written out as an image
        return struct.pack('>2I8B2H', 0xffffffff, 0, *archive.image(m.image)[0, 0, :3].tolist(), 255, *WHITE, 0, 0)
    n, w, h = textures.get(m.image)
    if m.reflect:                                               # the engine projects these: no steps of their own
        return struct.pack('>2I8B2H', n, REFLECTS, *BLACK, *WHITE, 0, 0)
    if m.glow:                                                  # the US cart's glow round the same mace (object 476, node 17)
        return struct.pack('>2I8B2H', n, GLOWS, *WHITE, 128, 255, 255, 255, 128 * w, 128 * h)
    return struct.pack('>2I8B2H', n, TEXTURED, *BLACK, *WHITE, 128 * w, 128 * h)


def geometry(archive, textures, name, us, fallback):
    us_info, us_nodes = cart.is_blocks(us)
    us_nodes = cart.is_blocks(us_nodes)
    model, nodes = archive.model(name), []
    if len(model) != len(us_nodes):
        die(f'{name}: {len(model)} nodes, the US cart has {len(us_nodes)}')
    for k, ((kids, index, parts), us_node) in enumerate(zip(model, us_nodes)):
        us_kids, _, _ = cart.is_blocks(us_node)
        if kids != [cart.be32(r) for r in cart.us_rows(us_kids)]:
            die(f'{name}: node {k} has other children than in the US cart')
        blocks = [cart.is_pack([cart.is_pack([material(archive, textures, s.material, fallback), polystream(s.tris, len(s.pos)),
                                              vertices(s)]) for s in part]) for part in parts]
        once = list(dict.fromkeys(blocks))                      # the Longhunter's two choices of part are the same one
        nodes.append(cart.is_pack([us_kids, cart.us_pack(4, [struct.pack('>I', once.index(blocks[i])) for i in index]),
                                   cart.is_pack(once)]))
    return cart.is_pack([us_info, cart.is_pack(nodes)])


def us_section(us, node, part, section):
    b = us
    for i in (1, node, 2, part, section, 0):
        b = cart.is_block(b, i)
    return bytes(b[:20])


# ---- sounds ----

def voice_pack(archive, tool):
    with tempfile.TemporaryDirectory() as d:
        with open(f'{d}/waves.tsv', 'w') as f:
            print('# id bank tbl_offset byte_len type nsamples loop_start loop_end loop_count loopctx', file=f)
            for i, (sample, name) in enumerate(sorted(WAVES.items())):
                w = archive.wave(name)
                w.astype('<i2').tofile(f'{d}/w{i:04d}.s16le')
                print(i, 2, f'0x{sample << 16:06x}', 2 * len(w), 'pcm16', len(w), 0, 0, 0, '-', sep='\t', file=f)
        for step in (('build', d, f'{d}/de.pak'), ('check', d, f'{d}/de.pak')):
            r = subprocess.run([tool, *step], capture_output=True, text=True)
            if r.returncode:
                die(f'mkvoicepack {step[0]}: {r.stdout}{r.stderr}')
        with open(f'{d}/de.pak', 'rb') as f:
            return f.read()


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__.split('\n\n')[1])
    archive_path, blocks, tool, out = sys.argv[1:]
    archive = kpf.Kpf(archive_path)
    read = lambda n: open(f'{blocks}/{n}.bin', 'rb').read()
    textures = Textures(archive, blocks)
    # One plain section of the rifle was the base game's in the archive: it is the Longhunter's rifle, which the US cart has.
    fallback = {'surf_64_0003A': us_section(read('geo_0479'), 18, 0, 5)}
    objects = [(n, geometry(archive, textures, name, read(f'geo_{n:04d}'), fallback)) for n, name in MODELS.items()]
    voices = voice_pack(archive, tool)

    data = bytearray()
    head = 4 * (12 + 3 * len(objects) + 2 * len(textures.sets) + 3 * len(SOUNDS))

    def place(b):
        data.extend(bytes(-len(data) % 16))
        data.extend(b)
        return start + len(data) - len(b), len(b)

    start = head + -head % 16
    table = []
    for n, g in objects:
        table += [n, *place(g)]
    for t in textures.sets:
        table += place(t)
    for s in SOUNDS:
        table += s
    voice_at = place(voices)
    body = struct.pack(f'<{len(table)}i', *table)
    body += bytes(start - head) + bytes(data)
    fields = (len(objects), len(textures.sets), len(SOUNDS), *voice_at)
    rest = struct.pack('<5I', *fields) + body
    pack = b'TRKGERM1' + struct.pack('<5I', 1, zlib.crc32(read('texindex')),
                                     28 + len(rest), zlib.crc32(rest), 0) + rest
    if len(pack) != start + len(data):
        die('layout')
    with open(out, 'wb') as f:
        f.write(pack)
    shared = sorted(n for n, *_ in textures.number.values() if n < SET_BASE)
    print(f'[german] {len(pack) >> 10} KB; ' + ', '.join(f'object {n} {len(g) >> 10} KB (US {len(read(f"geo_{n:04d}")) >> 10})'
                                                                for n, g in objects)
          + f'; {len(textures.sets)} texture sets, {len(shared)} shared with the US cart; {len(voices) >> 10} KB of voices')


if __name__ == '__main__':
    main()
