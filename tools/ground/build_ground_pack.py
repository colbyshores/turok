#!/usr/bin/env python3
"""build_ground_pack.py -- merge the per-level mask bakes (GRB2, port/host/grass_bake.c) into grass_masks.pak.

  build_ground_pack.py --rom baserom.us.v12.z64 --in DIR --out grass_masks.pak [--report DIR] [--warps tsv]
                       [--sheet PNG LEVEL]

DIR holds one LEVEL.grb per baked level (tools/ground/make_ground_pack.sh). The pack (format: the comment "the baked
masks" in port/src/common/09_fxgrass.inc) keeps an entry for every grass instance whose mask is not all grass or that
has visible water; an all-grass instance without water needs no entry (the run time then looks as it does without
the pack). Masks are stored as 8 x 8 tiles of 8 x 8 texels: a tile that is all 255 or all 0 costs two bits.

--report writes coverage.tsv (per level: grid sections, static instances drawn, grass-set placements and what they
were, instances baked), water.tsv (every grass instance whose visible water height and collision water height
disagree, with the water draw's texture set), water_draws.tsv (every water-surface draw the bake saw) and
summary.txt. The pack is derived from the user's ROM: a build artifact, never committed.
"""
import argparse, glob, os, struct, sys, zlib

MASK_W = 64
NO_WATER = -1.0e6


def cart_id(rom_path):
    """The CRC-32 of the cart's texture-set index (what turokHdCartId computes at run time from the same bytes)."""
    rom = open(rom_path, "rb").read()
    blob = rom[0x1F00:]
    be = lambda o: struct.unpack_from(">I", blob, o)[0]
    if be(0) != 11:
        sys.exit("build_ground_pack: %s: the asset directory at 0x1F00 is not the retail one" % rom_path)
    ts = be(4 + 4 * 3)                    # CART_ROOT_isTextureSets
    n = be(ts)
    return zlib.crc32(blob[ts:ts + 4 + 4 * (n + 1)]) & 0xFFFFFFFF


def read_grb(path):
    d = open(path, "rb").read()
    if d[:4] != b"GRB2":
        raise ValueError("%s: not a GRB2 file" % path)
    ver, level, ninst, nwat, nthin = struct.unpack_from("<IiIII", d, 4)
    stats = struct.unpack_from("<16I", d, 24)
    o = 24 + 64
    inst = []
    for _ in range(ninst):
        f = struct.unpack_from("<11f", d, o); o += 44
        wset, wbmp, iset, ibmp, flags = struct.unpack_from("<iiiiI", d, o); o += 20
        mask = d[o:o + MASK_W * MASK_W]; o += MASK_W * MASK_W
        inst.append(dict(mn=f[0:3], mx=f[3:6], cy=f[6], wy=f[7], x0=f[8], z0=f[9], size=f[10],
                         wset=wset, wbmp=wbmp, set=iset, bmp=ibmp, nontrivial=flags & 1, noplane=(flags >> 1) & 1, mask=mask))
    wat = []
    for _ in range(nwat):
        f = struct.unpack_from("<6f", d, o); o += 24
        s, b = struct.unpack_from("<ii", d, o); o += 8
        wat.append(dict(mn=f[0:3], mx=f[3:6], set=s, bmp=b))
    thin = []
    for _ in range(nthin):
        f = struct.unpack_from("<6f", d, o); o += 24
        s, b = struct.unpack_from("<ii", d, o); o += 8
        thin.append(dict(mn=f[0:3], mx=f[3:6], set=s, bmp=b))
    if o != len(d):
        raise ValueError("%s: %d trailing bytes" % (path, len(d) - o))
    names = ("grids", "grids_complete", "statics", "statics_drawn", "gset", "gset_grass", "gset_other_bitmap",
             "gset_untagged", "refused", "frames", "water_draws", "thin", "other_ground", "frames_max", "grids_capped", "x")
    return dict(level=level, stats=dict(zip(names, stats)), inst=inst, water=wat, thin=thin)


def encode_mask(mask):
    """16 bytes of 2-bit tile codes (0 all 255, 1 all 0, 2 stored), then 64 bytes per stored tile."""
    codes = bytearray(16)
    raw = bytearray()
    for tile in range(64):
        tx, tz = (tile & 7) * 8, (tile >> 3) * 8
        t = b"".join(mask[(tz + y) * MASK_W + tx:(tz + y) * MASK_W + tx + 8] for y in range(8))
        c = 0 if t == b"\xff" * 64 else 1 if t == b"\x00" * 64 else 2
        codes[tile >> 2] |= c << ((tile & 3) * 2)
        if c == 2:
            raw += t
    return bytes(codes) + bytes(raw)


def decode_mask(blob):
    m = bytearray(MASK_W * MASK_W)
    used = 0
    for tile in range(64):
        c = (blob[tile >> 2] >> ((tile & 3) * 2)) & 3
        tx, tz = (tile & 7) * 8, (tile >> 3) * 8
        for y in range(8):
            row = (tz + y) * MASK_W + tx
            if c == 2:
                m[row:row + 8] = blob[16 + used * 64 + y * 8:16 + used * 64 + y * 8 + 8]
            else:
                m[row:row + 8] = (b"\x00" if c == 1 else b"\xff") * 8
        used += c == 2
    return bytes(m)


def build(levels, cart):
    """The pack's bytes and per-level counts."""
    blobs = []
    counts = {}
    for lv in sorted(levels, key=lambda L: L["level"]):
        ents, masks = [], bytearray()
        for it in lv["inst"]:
            has_w = it["wy"] > NO_WATER * 0.5
            if not it["nontrivial"] and not has_w and not it.get("noplane"):
                continue
            ents.append(it)
        base = len(ents) * 36
        out = bytearray()
        moffs = []
        for it in ents:
            if it["nontrivial"]:
                moffs.append(base + len(masks))
                masks += encode_mask(it["mask"])
            else:
                moffs.append(0xFFFFFFFF)
        for it, mo in zip(ents, moffs):
            noplane = it.get("noplane", 0)
            flags = (1 if it["wy"] > NO_WATER * 0.5 and not noplane else 0) | (2 if it["nontrivial"] else 0) | (4 if noplane else 0)
            out += struct.pack("<7fII", it["mn"][0], it["mn"][1], it["mn"][2],
                               it["wy"] if flags & 1 else 0.0, it["x0"], it["z0"], it["size"], flags, mo)
        out += masks
        if ents:
            blobs.append((lv["level"], bytes(out), len(ents)))
        counts[lv["level"]] = (len(ents), sum(1 for e in ents if e["nontrivial"]), len(out))
    table = bytearray()
    off = 32 + 20 * len(blobs)
    for level, b, n in blobs:
        table += struct.pack("<IIIII", level, off, len(b), n, zlib.crc32(b) & 0xFFFFFFFF)
        off += len(b)
    maxblob = max((len(b) for _, b, _ in blobs), default=0)
    hdr = b"TUROKGM2" + struct.pack("<IIIIII", 1, cart, len(blobs), maxblob, zlib.crc32(bytes(table)) & 0xFFFFFFFF, off)
    return hdr + bytes(table) + b"".join(b for _, b, _ in blobs), counts, maxblob


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", required=True)
    ap.add_argument("--in", dest="inp", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--report")
    ap.add_argument("--warps", help="level -> warp tsv (the bake's), for the report")
    ap.add_argument("--sheet", nargs=2, metavar=("PNG", "LEVEL"))
    a = ap.parse_args()
    cart = cart_id(a.rom)
    files = sorted(glob.glob(os.path.join(a.inp, "*.grb")))
    if not files:
        sys.exit("build_ground_pack: no .grb files in %s" % a.inp)
    levels = [read_grb(f) for f in files]
    seen = {}
    for lv in levels:
        if lv["level"] in seen:
            sys.exit("build_ground_pack: level %d baked twice (%s)" % (lv["level"], seen[lv["level"]]))
        seen[lv["level"]] = lv
    pak, counts, maxblob = build(levels, cart)
    tmp = a.out + ".tmp"
    with open(tmp, "wb") as f:
        f.write(pak)
    os.replace(tmp, a.out)
    raw = sum(len(lv["inst"]) * (MASK_W * MASK_W + 36) for lv in levels)
    print("[groundpack] %d levels baked, %d with entries, %d instances, %d entries (%d masks), %d bytes "
          "(raw would be %d), largest level blob %d, cart %08x -> %s"
          % (len(levels), sum(1 for c in counts.values() if c[0]), sum(len(lv["inst"]) for lv in levels),
             sum(c[0] for c in counts.values()), sum(c[1] for c in counts.values()), len(pak), raw, maxblob, cart, a.out))
    if a.report:
        report(a.report, levels, counts, a.warps, len(pak), raw, maxblob, cart)
    if a.sheet:
        sheet(a.sheet[0], seen[int(a.sheet[1])])


def report(d, levels, counts, warps_tsv, pak_bytes, raw, maxblob, cart):
    os.makedirs(d, exist_ok=True)
    warp = {}
    if warps_tsv:
        for line in open(warps_tsv):
            p = line.split()
            if len(p) >= 2 and not line.startswith("#"):
                warp[int(p[0])] = int(p[1])
    tot = dict(grids=0, gdone=0, stat=0, sdrawn=0, gset=0, gg=0, gother=0, gun=0, inst=0, refused=0, capped=0)
    with open(os.path.join(d, "coverage.tsv"), "w") as f:
        f.write("level\twarp\tgrid_sections\tcomplete\tstatics\tstatics_drawn\tgrass_set_placements\tgrass_identity\t"
                "other_bitmap\tuntagged\tinstances_baked\tentries\tmasks\tblob_bytes\trefused_meshes\tframes\n")
        for lv in sorted(levels, key=lambda L: L["level"]):
            s = lv["stats"]
            c = counts.get(lv["level"], (0, 0, 0))
            f.write("%d\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n" % (
                lv["level"], warp.get(lv["level"], ""), s["grids"], s["grids_complete"], s["statics"], s["statics_drawn"],
                s["gset"], s["gset_grass"], s["gset_other_bitmap"], s["gset_untagged"], len(lv["inst"]), c[0], c[1], c[2],
                s["refused"], s["frames"]))
            tot["grids"] += s["grids"]; tot["gdone"] += s["grids_complete"]; tot["stat"] += s["statics"]
            tot["sdrawn"] += s["statics_drawn"]; tot["gset"] += s["gset"]; tot["gg"] += s["gset_grass"]
            tot["gother"] += s["gset_other_bitmap"]; tot["gun"] += s["gset_untagged"]; tot["inst"] += len(lv["inst"])
            tot["refused"] += s["refused"]; tot["capped"] += s["grids_capped"]
    with open(os.path.join(d, "water.tsv"), "w") as f:
        f.write("level\twarp\tbox_min\tbox_max\tcollision_water\tvisible_water\tdelta\twater_draw_set\twater_draw_bitmap\tgrass_set\tpack_uses\n")
        for lv in sorted(levels, key=lambda L: L["level"]):
            for it in lv["inst"]:
                cw, vw = it["cy"] > NO_WATER * 0.5, it["wy"] > NO_WATER * 0.5
                if cw == vw and (not cw or abs(it["cy"] - it["wy"]) <= 1.0):
                    continue
                f.write("%d\t%s\t%.0f,%.0f,%.0f\t%.0f,%.0f,%.0f\t%s\t%s\t%s\t%d\t%d\t%d\t%s\n" % (
                    lv["level"], warp.get(lv["level"], ""), *it["mn"], *it["mx"],
                    "%.1f" % it["cy"] if cw else "none", "%.1f" % it["wy"] if vw else "none",
                    "%.1f" % (it["wy"] - it["cy"]) if cw and vw else "", it["wset"], it["wbmp"], it["set"],
                    "per-texel (no plane)" if it.get("noplane") else ("visible plane" if vw else "collision plane")))
    with open(os.path.join(d, "water_draws.tsv"), "w") as f:
        f.write("level\twarp\tbox_min\tbox_max\tset\tbitmap\n")
        for lv in sorted(levels, key=lambda L: L["level"]):
            for w in lv["water"]:
                f.write("%d\t%s\t%.0f,%.0f,%.0f\t%.0f,%.0f,%.0f\t%d\t%d\n" % (lv["level"], warp.get(lv["level"], ""),
                        *w["mn"], *w["mx"], w["set"], w["bmp"]))
    with open(os.path.join(d, "summary.txt"), "w") as f:
        f.write("cart %08x\nlevels baked %d\ngrid sections %d, toured to completion %d, at the frame cap %d\n"
                "static instances %d, drew %d\ngrass-set section placements %d: grass identity %d, other bitmap %d, "
                "untagged (missed) %d\ngrass instances baked %d\nshell meshes refused %d\n"
                "pack %d bytes (raw 64x64 masks for every instance: %d), largest level blob %d\n" % (
                    cart, len(levels), tot["grids"], tot["gdone"], tot["capped"], tot["stat"], tot["sdrawn"], tot["gset"],
                    tot["gg"], tot["gother"], tot["gun"], tot["inst"], tot["refused"], pak_bytes, raw, maxblob))
    print(open(os.path.join(d, "summary.txt")).read(), end="")


def sheet(png, lv):
    from PIL import Image
    inst = [it for it in lv["inst"]]
    cols = 16
    rows = (len(inst) + cols - 1) // cols
    img = Image.new("L", (cols * 66, max(1, rows) * 66), 40)
    for i, it in enumerate(inst):
        img.paste(Image.frombytes("L", (MASK_W, MASK_W), it["mask"]), ((i % cols) * 66 + 1, (i // cols) * 66 + 1))
    img.save(png)


if __name__ == "__main__":
    main()
