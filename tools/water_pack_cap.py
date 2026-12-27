#!/usr/bin/env python3
"""water_pack_cap.py -- cap a water_cubes.pak to a largest face size (the 3DS pack: 64).

  water_pack_cap.py <in.pak> <out.pak> <top>        (in and out may be the same file)

The 3DS loads only the 64x64 level of each face (port/src/effects/water_cube.inc, fxw_face_want), so a pack baked
at the PC's default top (128: ~45 MB for the whole game) carries ~34 MB the console never reads. This keeps, per
probe, the tail of each face's ETC1A4 mip chain from the largest level <= <top> down to 8: exactly the bytes the
loader would have skipped to and uploaded from the larger pack, so the 3DS draws the same cube either way. Probe
records, index, region signatures and order are kept; the header's top and each probe's n / levels / data_off /
face_bytes are rewritten. A pack already within <top> is left untouched (no rewrite). Deterministic.

Pack format: port/src/effects/water_cube.inc ("the probes (the cube pack)"), written by tools/water_cube_bake.py.
"""
import os, struct, sys

HDR = struct.Struct("<8sIIIIII")          # magic, version, nlevel, index_off, file_size, top, 0
IX = struct.Struct("<iIII")               # level, signature, nprobe, probe_off
PR = struct.Struct("<f4f4ff3fIIII")       # elev, cell[4], box[4], top, cap[3], n, levels, data_off, face_bytes


def chain_bytes(n, levels):
    return sum((n >> k) * (n >> k) for k in range(levels))   # ETC1A4: one byte a texel


def cap(blob, top):
    magic, ver, nlevel, ix_off, fsize, ptop, z = HDR.unpack_from(blob, 0)
    if magic != b"TRKWCP01" or ver != 1 or fsize != len(blob):
        raise ValueError("not a version-1 water_cubes.pak (or truncated)")
    index = [IX.unpack_from(blob, ix_off + IX.size * i) for i in range(nlevel)]
    probes = []                            # (index slot, probe fields)
    for li, (lv, sig, nprobe, poff) in enumerate(index):
        for k in range(nprobe):
            probes.append((li, list(PR.unpack_from(blob, poff + PR.size * k))))
    if ptop <= top and all(p[13] <= top for _, p in probes):
        return None                        # nothing above the cap
    data_off = HDR.size + IX.size * nlevel + PR.size * len(probes)
    data, prs = bytearray(), bytearray()
    for _, p in probes:
        n, levels, doff, fb = p[13], p[14], p[15], p[16]
        if fb != chain_bytes(n, levels):
            raise ValueError("probe face_bytes %d is not an ETC1A4 chain of %d from %d" % (fb, levels, n))
        skip, k = 0, 0
        while (n >> k) > top and k + 1 < levels:
            skip += (n >> k) * (n >> k); k += 1
        nn, nl = n >> k, levels - k
        nfb = fb - skip
        off = data_off + len(data)
        for f in range(6):
            data += blob[doff + f * fb + skip: doff + (f + 1) * fb]
        p[13], p[14], p[15], p[16] = nn, nl, off, nfb
        prs += PR.pack(*p)
    ix, poff = bytearray(), HDR.size + IX.size * nlevel
    for lv, sig, nprobe, _ in index:
        ix += IX.pack(lv, sig, nprobe, poff)
        poff += PR.size * nprobe
    newtop = min(ptop, top)
    total = data_off + len(data)
    return HDR.pack(magic, ver, nlevel, HDR.size, total, newtop, z) + bytes(ix) + bytes(prs) + bytes(data)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    src, dst, top = sys.argv[1], sys.argv[2], int(sys.argv[3])
    if top < 8 or top & (top - 1):
        sys.exit("water_pack_cap: <top> must be a power of two >= 8")
    blob = open(src, "rb").read()
    out = cap(blob, top)
    if out is None:
        if os.path.abspath(src) != os.path.abspath(dst):
            open(dst + ".tmp", "wb").write(blob); os.replace(dst + ".tmp", dst)
        print("[waterpack] %s: already within %d (%d bytes)" % (dst, top, len(blob)))
        return
    open(dst + ".tmp", "wb").write(out)
    os.replace(dst + ".tmp", dst)
    print("[waterpack] capped to %dx%d faces: %s (%d -> %d bytes)" % (top, top, dst, len(blob), len(out)))


if __name__ == "__main__":
    main()
