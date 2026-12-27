#!/usr/bin/env python3
"""Fixture test for tools/water_pack_cap.py (the 3DS water pack: 64x64 faces only).

Builds a small synthetic water_cubes.pak in the bake's exact layout (tools/water_cube_bake.py), with 128 and 64
probes and random chain bytes, caps it to 64 and checks:
  - every probe's 64 chain in the capped pack is byte-identical to the bytes the runtime loader would upload from
    the uncapped pack (fxw_probes_load's skip rule, ported from port/src/effects/water_cube.inc and read from it),
  - header top, n, levels, face_bytes and data offsets are consistent; index / signatures / probe fields unchanged,
  - capping again is a no-op (no rewrite), capping to the pack's own top is the identical file,
  - a 64 pack within the cap is untouched; --selftest (a cap that keeps the top level) fails the identity check.
"""
import os, random, re, struct, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import water_pack_cap as W   # noqa: E402

fails = 0
def ok(c, what):
    global fails
    print("%-100s %s" % (what, "ok" if c else "FAIL"))
    if not c: fails += 1

# the loader's skip rule must still be the one this test models
src = (ROOT / "port/src/effects/water_cube.inc").read_text()
ok("while ((n >> lv) > want && lv + 1 < levels) { skip += (n >> lv) * (n >> lv); lv++; }" in src,
   "water_cube.inc: the loader skips whole ETC1A4 levels (1 byte a texel) down to the wanted face size")
ok(re.search(r"#if defined\(PLATFORM_3DS\)\s*return 64;", src) is not None, "water_cube.inc: the 3DS wants 64x64 faces")


def make_pack(probes_by_level, top):
    hdr_len, ix_len = 32, 16 * len(probes_by_level)
    pr_len = 68 * sum(len(p) for _, _, p in probes_by_level)
    data_off = hdr_len + ix_len + pr_len
    ix, prs, data, poff = b"", b"", b"", hdr_len + ix_len
    for lv, sig, recs in probes_by_level:
        ix += struct.pack("<iIII", lv, sig, len(recs), poff)
        poff += 68 * len(recs)
        for fl, n, chains in recs:
            nlev = 0; s = n
            while s >= 8: nlev += 1; s //= 2
            prs += struct.pack("<f4f4ff3fIIII", *fl, n, nlev, data_off + len(data), len(chains[0]))
            data += b"".join(chains)
    return b"TRKWCP01" + struct.pack("<IIIIII", 1, len(probes_by_level), hdr_len, data_off + len(data), top, 0) + ix + prs + data


def loader_faces(blob, want):
    """What fxw_probes_load uploads per probe: (n, six chains) after its skip."""
    _, _, nlevel, io, _, _, _ = W.HDR.unpack_from(blob, 0)
    out = []
    for i in range(nlevel):
        lv, sig, npr, po = W.IX.unpack_from(blob, io + 16 * i)
        for k in range(npr):
            p = W.PR.unpack_from(blob, po + 68 * k)
            n, levels, doff, fb = p[13:17]
            skip, l = 0, 0
            while (n >> l) > want and l + 1 < levels:
                skip += (n >> l) * (n >> l); l += 1
            out.append((lv, sig, p[:13], n >> l, [blob[doff + f * fb + skip: doff + (f + 1) * fb] for f in range(6)]))
    return out


rng = random.Random(7)
def chains(n):
    return [bytes(rng.getrandbits(8) for _ in range(W.chain_bytes(n, {128: 5, 64: 4, 256: 6}[n]))) for _ in range(6)]
def fl():
    return [rng.uniform(-3000, 3000) for _ in range(13)]
levels = [(4, 0x1234, [(fl(), 128, chains(128)), (fl(), 128, chains(128))]),
          (7, 0xBEEF, [(fl(), 128, chains(128))]),
          (10, 0x5555, [(fl(), 64, chains(64))])]          # a probe already at 64 inside a 128 pack
big = make_pack(levels, 128)
capped = W.cap(big, 64)
ok(capped is not None and len(capped) < len(big), "a 128 pack is cut (%d -> %d bytes)" % (len(big), len(capped or b"")))
h = W.HDR.unpack_from(capped, 0)
ok(h[0] == b"TRKWCP01" and h[1] == 1 and h[4] == len(capped) and h[5] == 64, "header: magic, version, file size, top 64")
a, b = loader_faces(big, 64), loader_faces(capped, 64)
ok(len(a) == len(b) == 4, "every probe kept, in order")
ok(all(x[0] == y[0] and x[1] == y[1] and x[2] == y[2] for x, y in zip(a, b)), "levels, region signatures and probe fields unchanged")
ok(all(x[3] == y[3] == 64 and x[4] == y[4] for x, y in zip(a, b)),
   "the 3DS loader uploads the same 64x64 chains from the capped pack as from the 128 pack")
for _, _, _, n, ch in b:
    pass
ok(all(W.PR.unpack_from(capped, 32 + 16 * 3 + 68 * k)[13] == 64 for k in range(4)), "every probe's level-0 size is 64")
ok(W.cap(capped, 64) is None, "capping again changes nothing")
ok(W.cap(big, 128) is None, "capping to the pack's own top changes nothing")
small = make_pack([(10, 1, [(fl(), 64, chains(64))])], 64)
ok(W.cap(small, 64) is None, "a 64 pack is within the cap")
with tempfile.TemporaryDirectory() as td:
    p = os.path.join(td, "w.pak"); open(p, "wb").write(big)
    r = subprocess.run([sys.executable, "-I", str(ROOT / "tools/water_pack_cap.py"), p, p, "64"], capture_output=True, text=True)
    ok(r.returncode == 0 and open(p, "rb").read() == capped, "the CLI caps in place (in == out)")
    r = subprocess.run([sys.executable, "-I", str(ROOT / "tools/water_pack_cap.py"), p, p, "64"], capture_output=True, text=True)
    ok(r.returncode == 0 and "already within 64" in r.stdout and open(p, "rb").read() == capped, "the CLI leaves a capped pack alone")
if "--selftest" in sys.argv:   # the class this guards: a cap that keeps the 128 level would not be what the 3DS reads
    wrong = loader_faces(big, 128)
    ok(all(x[4] == y[4] for x, y in zip(wrong, b)), "selftest: the 128 chains are what the 3DS reads (must FAIL)")
print("test_water_pack_cap: %s" % ("PASS" if fails == 0 else "FAIL (%d)" % fails))
sys.exit(1 if fails else 0)
