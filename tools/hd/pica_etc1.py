"""pica_etc1.py — decode 3DS (PICA200) ETC1 / ETC1A4 texture data to RGBA rows.

Storage conventions, checked against tex3ds's own preview decode by tools/hd/test_hd_pack.py:
  - 8x8 tiles in raster order, each tile = 2x2 ETC blocks in raster order;
  - ETC1A4: per block, 8 alpha bytes then the 8-byte ETC1 block; alpha nibbles column-major;
  - an ETC1 block is the Khronos block stored as a little-endian u64 (bytes reversed). (Forsaken's
    decoder permutes the bytes differently; against tex3ds v2.3.0 previews it is wrong on non-solid
    blocks, so this follows the Khronos layout and the preview, which test_hd_pack.py checks.)
Row 0 of the result is memory row 0: the texture's t=0 edge (the N64 image's top row in this port, since
c3d_tile_rgba8 and the pack build both put the N64 top row first).
"""
MOD = [(2, 8), (5, 17), (9, 29), (13, 42), (18, 60), (24, 80), (33, 106), (47, 183)]


def _ext4(v):
    return (v << 4) | v


def _ext5(v):
    return (v << 3) | (v >> 2)


def _ext3s(v):
    v &= 7
    return v - 8 if v > 3 else v


def decode_block(raw):
    """One stored block -> 16 (r,g,b) in raster order (index y*4+x). The block is the Khronos ETC1
    block as a little-endian u64 (bytes reversed); everything else is the Khronos layout."""
    blk = raw[::-1]
    diff = (blk[3] >> 1) & 1
    flip = blk[3] & 1
    t0 = (blk[3] >> 5) & 7
    t1 = (blk[3] >> 2) & 7
    if diff:
        c0 = [_ext5(blk[c] >> 3) for c in range(3)]
        c1 = [_ext5(max(0, min(31, (blk[c] >> 3) + _ext3s(blk[c] & 7)))) for c in range(3)]
    else:
        c0 = [_ext4((blk[c] >> 4) & 15) for c in range(3)]
        c1 = [_ext4(blk[c] & 15) for c in range(3)]
    msb = (blk[4] << 8) | blk[5]
    lsb = (blk[6] << 8) | blk[7]
    px = [None] * 16
    for x in range(4):
        for y in range(4):
            i = x * 4 + y                          # pixel index bits are column-major
            idx = (((msb >> i) & 1) << 1) | ((lsb >> i) & 1)
            second = (y >= 2) if flip else (x >= 2)
            a, b = MOD[t1 if second else t0]
            mv = (a, b, -a, -b)[idx]
            col = c1 if second else c0
            px[y * 4 + x] = tuple(max(0, min(255, col[c] + mv)) for c in range(3))
    return px


def level_bytes(w, h, alpha):
    return w * h if alpha else w * h // 2


def decode(data, w, h, alpha):
    """data: one level (w*h/2 bytes ETC1, w*h ETC1A4) -> bytearray RGBA8, row-major, w*h*4."""
    out = bytearray(w * h * 4)
    unit = 16 if alpha else 8
    tiles_x = w // 8
    for by in range(h // 4):
        for bx in range(w // 4):
            tile = (by // 2) * tiles_x + (bx // 2)
            off = (tile * 4 + (by % 2) * 2 + (bx % 2)) * unit
            ablk = data[off:off + 8] if alpha else None
            dec = decode_block(data[off + 8:off + 16] if alpha else data[off:off + 8])
            for y in range(4):
                for x in range(4):
                    a = 255
                    if alpha:
                        n = x * 4 + y
                        byte = ablk[n // 2]
                        a = ((byte >> 4) if n % 2 else byte & 15) * 17
                    r, g, b = dec[y * 4 + x]
                    o = ((by * 4 + y) * w + bx * 4 + x) * 4
                    out[o:o + 4] = bytes((r, g, b, a))
    return out
