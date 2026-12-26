"""The cart's block formats (src/PR/tengine/cart.h), all big-endian: an indexed set is a count, count + 1 offsets from the
set's base, then the blocks; an unindexed set is a block size, a block count, then the rows."""
import struct


def be32(b, o=0):
    return struct.unpack_from('>I', b, o)[0]


def is_count(s):
    return be32(s)


def is_block(s, i):
    a, b = (be32(s, 4 + 4 * k) & 0x3fffffff for k in (i, i + 1))      # the top two bits are a block version
    return s[a:b]


def is_blocks(s):
    return [is_block(s, i) for i in range(is_count(s))]


def is_pack(blocks):
    """An indexed set of these blocks, each on 8 bytes as the cart's own tools placed them."""
    head = 4 + 4 * (len(blocks) + 1)
    start, out, offs = head + -head % 8, bytearray(), []
    for b in blocks:
        offs.append(start + len(out))
        out += bytes(b) + bytes(-len(b) % 8)
    offs.append(start + len(out))
    return struct.pack(f'>{len(offs) + 1}I', len(blocks), *offs) + bytes(-head % 8) + bytes(out)


def us_rows(s):
    size, n = be32(s), be32(s, 4)
    return [bytes(s[8 + size * i:8 + size * (i + 1)]) for i in range(n)]


def us_pack(size, rows):
    return struct.pack('>2I', size, len(rows)) + b''.join(rows)


def planes(rows):
    """The byte-plane order a vertex set is stored in (cart.c CUnindexedSet__DeinterleaveCopy undoes it)."""
    return b''.join(bytes(r[k] for r in rows) for k in range(len(rows[0]))) if rows else b''


def unplanes(s):
    size, n = be32(s), be32(s, 4)
    return [bytes(s[8 + k * n + i] for k in range(size)) for i in range(n)]
