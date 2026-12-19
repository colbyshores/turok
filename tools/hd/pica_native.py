"""pica_native.py -- encode and decode the uncompressed PICA200 texture formats the baked N64 pack uses.

Layout (the same as port/include/tgfx_pica_tile.h and tex3ds): 8x8 tiles in raster order; inside a tile the 64
texels in Morton order (x bit 0, y bit 0, x bit 1, y bit 1, x bit 2, y bit 2). Texel encodings (little-endian
words, the GPU's expansion of a field of n bits is bit replication, as Citra's texture decoder and the hardware):
  rgba8     4 B  bytes A,B,G,R
  rgba5551  2 B  u16 RRRRRGGGGGBBBBBA
  la8       2 B  byte0 = alpha, byte1 = luminance
  la4       1 B  luminance << 4 | alpha
  l8        1 B  luminance
Row 0 is memory row 0, the N64 image's top row (as the runtime upload c3d_tile_rgba8 does).
"""
import numpy as np

BPP = {'rgba8': 4, 'rgba5551': 2, 'la8': 2, 'la4': 1, 'l8': 1}


def _morton64():
    o = np.zeros(64, np.int64)
    for y in range(8):
        for x in range(8):
            m = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3)
            o[y * 8 + x] = m
    return o


_M = _morton64()


def tile_order(w, h):
    """index[i] = linear texel (y*w+x) stored at tiled position i."""
    ys, xs = np.mgrid[0:h, 0:w]
    lin = (ys * w + xs)
    t = (ys // 8) * (w // 8) + (xs // 8)
    pos = t * 64 + _M[(ys % 8) * 8 + (xs % 8)]
    out = np.empty(w * h, np.int64)
    out[pos.ravel()] = lin.ravel()
    return out


def ext5(v):
    return (v << 3) | (v >> 2)


def ext4(v):
    return (v << 4) | v


def encode_level(rgba, fmt):
    """rgba: (h, w, 4) uint8, values already representable (quantised by round-to-nearest) -> tiled bytes."""
    h, w = rgba.shape[:2]
    t = rgba.reshape(-1, 4)[tile_order(w, h)].astype(np.uint32)
    r, g, b, a = t[:, 0], t[:, 1], t[:, 2], t[:, 3]
    if fmt == 'rgba8':
        return (a | (b << 8) | (g << 16) | (r << 24)).astype('<u4').tobytes()
    if fmt == 'rgba5551':
        q = lambda c: (c * 31 + 127) // 255
        return ((q(r) << 11) | (q(g) << 6) | (q(b) << 1) | (a >= 128)).astype('<u2').tobytes()
    if fmt == 'la8':
        return (a | (r << 8)).astype('<u2').tobytes()
    if fmt == 'la4':
        q = lambda c: (c * 15 + 127) // 255
        return ((q(r) << 4) | q(a)).astype(np.uint8).tobytes()
    if fmt == 'l8':
        return r.astype(np.uint8).tobytes()
    raise ValueError(fmt)


def decode_level(data, w, h, fmt):
    """tiled bytes -> (h, w, 4) uint8 as the GPU samples it."""
    n = w * h
    if fmt == 'rgba8':
        v = np.frombuffer(data, '<u4', n).astype(np.uint32)
        px = np.stack([v >> 24, (v >> 16) & 255, (v >> 8) & 255, v & 255], 1)
    elif fmt == 'rgba5551':
        v = np.frombuffer(data, '<u2', n).astype(np.uint32)
        px = np.stack([ext5(v >> 11), ext5((v >> 6) & 31), ext5((v >> 1) & 31), (v & 1) * 255], 1)
    elif fmt == 'la8':
        v = np.frombuffer(data, '<u2', n).astype(np.uint32)
        L = v >> 8
        px = np.stack([L, L, L, v & 255], 1)
    elif fmt == 'la4':
        v = np.frombuffer(data, np.uint8, n).astype(np.uint32)
        L = ext4(v >> 4)
        px = np.stack([L, L, L, ext4(v & 15)], 1)
    elif fmt == 'l8':
        L = np.frombuffer(data, np.uint8, n).astype(np.uint32)
        px = np.stack([L, L, L, np.full(n, 255, np.uint32)], 1)
    else:
        raise ValueError(fmt)
    out = np.empty((n, 4), np.uint8)
    out[tile_order(w, h)] = px.astype(np.uint8)
    return out.reshape(h, w, 4)
