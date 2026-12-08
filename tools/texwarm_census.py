#!/usr/bin/env python3
"""texwarm_census.py — offline model of which texture sets each LEVEL draws (roadmap M2b).

WHY THIS EXISTS
    M2 warmed the *global* texture-sets index (1033 sets) and measured worse than baseline at
    warp 2000: index order spends the FCRAM budget on sets the level never uses
    (docs/TEXTURE_CACHE_WARMING_ROADMAP.md, M2 measured outcome). M2b must warm only what the
    level draws. Before any runtime C walks that chain, this tool walks the SAME chain over the
    cart offline and answers two questions with numbers instead of guesses:

      1. size: how many sets / (bitmap x palette) textures / GPU bytes does each level's used
         population cost? (decides whether a whole-level warm fits texwarm_budget_kb at all)
      2. coverage: is every texture the runtime actually decodes inside the prediction?
         (`--check DUMPDIR LEVEL`, fed by the existing TUROK_BAKE_DUMP instrument). A runtime
         key outside the prediction is an enumeration gap, and it FAILS — the lesson of
         findings/phase5b-the-levels-embed-their-own-texture-sets.md is that a miss counter
         without a coverage model reads as a runtime mystery for three turns.

THE CHAIN (mirrors the runtime; every hop cites where the engine does it)
    level block (CART_ROOT_isLevels[n])
      +- CART_LEVEL_usInstances          dynamic instances; CROMObjectInstance.m_nObjType @0
      |                                  (scene.c CScene__DecompressInstances, interleaved)
      +- CART_LEVEL_isGridSections[i]    each grid section block (scene.c:2500ff):
      |     usEStaticInstances           CROMEfficientStaticInstance.m_nObjType @4
      |     usStaticInstances            CROMStaticInstance.m_nObjType @36
      |     usSimpleInstances            CROMSimpleInstance.m_nObjType @16
      +- CART_LEVEL_isSkyTextureSet      the level-embedded set (scene.c:1205)
    m_nObjType is the graphic-object index (scene.c: CIndexedSet__GetROMAddress(&isObjectsIndex,
    ..., m_nObjType)); object -> CART_GRAPHOBJ_isGeometry -> nodes -> parts -> sections ->
    CART_SECTION_section = CROMSection, m_nTextureSet = BE DWORD @0, -1 = untextured
    (romstruc.c:5107 CGameSection__TakeFromRomSection) — an index into the GLOBAL sets.
    Particle effects (CART_ROOT_isParticleEffects/usParticles, raw not interleaved,
    CROMParticleEffect.m_nTextureSet = BE short @72, particle.c:1554) are reported as a
    separate global population: which effects a level fires is decided at runtime (anim events,
    weapons, impacts), not by the level block.

USAGE
    tools/texwarm_census.py                         # per-level table
    tools/texwarm_census.py --level 8 --sets        # one level, list its set indices
    tools/texwarm_census.py --check DUMPDIR LEVEL   # coverage of a TUROK_BAKE_DUMP run
    tools/texwarm_census.py --warp 2000             # which level a warp id lands in
    tools/texwarm_census.py --order 4 X Z           # the M2b warm order from spawn (X, Z):
                                                    # count + FNV, the C enumeration's gate

Exit: 0 ok, 1 coverage gap, 2 setup problem.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import section_census as sc  # noqa: E402
import bake_3ds as bk  # noqa: E402

CART_ROOT_isGraphicObjects = 0
CART_ROOT_usObjectTypes = 2
CART_ROOT_isTextureSets = 3
CART_ROOT_isParticleEffects = 4
CART_ROOT_isLevels = 6
CART_ROOT_isWarpDests = 8
CART_GRAPHOBJ_isGeometry = 1
CART_GEOMETRY_isNodes = 1
CART_NODE_isParts = 2
CART_SECTION_section = 0
CART_PARTICLEEFFECTS_usParticles = 1
CART_LEVEL_usInstances = 2
CART_LEVEL_isGridSections = 4
CART_LEVEL_isSkyTextureSet = 5
CART_GRIDSECTION = (("estatic", 4), ("static", 36), ("simple", 16))  # (kind, m_nObjType offset)
CART_WARPDESTS_usIDs, CART_WARPDESTS_usWarpDests = 0, 1


def dec(block):
    payload, _ = sc.rnc_block_at(block, 0)
    return payload if payload is not None else block


def child(block, i):
    cnt, o = sc.iset_header(block)
    if i >= cnt:
        return None
    return block[o[i]:o[i + 1]]


def uset_words(us, off, interleaved):
    """Yield the BE WORD at byte `off` of every block of a CUnindexedSet.

    Interleaved sets store byte k of block b at data[k*count + b] (cart.c:933
    CUnindexedSet__DeinterleaveCopy); raw sets are plain arrays of blockSize records.
    """
    size, count = sc.uset_header(us)
    data = us[8:]
    for b in range(count):
        if interleaved:
            hi, lo = data[off * count + b], data[(off + 1) * count + b]
        else:
            hi, lo = data[b * size + off], data[b * size + off + 1]
        yield (hi << 8) | lo


def uset_fields(us, off, n, interleaved):
    """Yield the n raw BE bytes at byte `off` of every block of a CUnindexedSet."""
    size, count = sc.uset_header(us)
    data = us[8:]
    for b in range(count):
        if interleaved:
            yield bytes(data[(off + j) * count + b] for j in range(n))
        else:
            yield bytes(data[b * size + off: b * size + off + n])


SCALING_FACTOR = 1024.0 / 100.0   # scaling.h SCALING_FAR_CLIP / SCALING_MAX_VISIBLE_DISTANCE


def sf2float(w):
    """romstruc.c SF2FLOAT: an SF is the top 16 bits of an IEEE float."""
    return struct.unpack(">f", struct.pack(">I", (w & 0xFFFF) << 16))[0]


def s8(v):
    return v - 256 if v & 0x80 else v


def uset_boxes(us, kind, grid_distance):
    """Yield (m_nObjType, minx, maxx, minz, maxz) per instance: its XZ footprint in world units.

    static : m_vPos @0 + SF bounds @24..35 (CGameStaticInstance__TakeFromROMStaticInstance)
    estatic: BYTE m_nPosX @16 / m_nPosZ @17 x m_GridDistance, signs in m_bFlags @14, plus
             signed-char extents @18..23 x SCALING_FACTOR (..TakeFromROMEfficientStaticInstance)
    simple : m_vPos @0 (a point)     dynamic: CROMObjectInstance m_vPos @12 (a point)
    The footprint, not the pivot, is what the camera meets first: world geometry is built from
    large static objects whose pivot can sit far from their nearest surface.
    """
    if kind == "estatic":
        rows = zip(uset_words(us, 4, True), uset_fields(us, 14, 1, True),
                   uset_fields(us, 16, 1, True), uset_fields(us, 17, 1, True),
                   uset_fields(us, 18, 6, True))
        for gi, f, x, z, ext in rows:
            px = x[0] * grid_distance * (-1 if f[0] & 0x10 else 1)
            pz = z[0] * grid_distance * (-1 if f[0] & 0x20 else 1)
            yield (gi, px + s8(ext[0]) * SCALING_FACTOR, px + s8(ext[1]) * SCALING_FACTOR,
                   pz + s8(ext[4]) * SCALING_FACTOR, pz + s8(ext[5]) * SCALING_FACTOR)
        return
    if kind == "static":
        for gi, pos, bb in zip(uset_words(us, 36, True), uset_fields(us, 0, 12, True),
                               uset_fields(us, 24, 12, True)):
            x, _, z = struct.unpack(">fff", pos)
            w = struct.unpack(">6H", bb)
            yield (gi, x + sf2float(w[0]), x + sf2float(w[3]),
                   z + sf2float(w[2]), z + sf2float(w[5]))
        return
    off_obj, off_pos = {"simple": (16, 0), "dynamic": (0, 12)}[kind]
    for gi, pos in zip(uset_words(us, off_obj, True), uset_fields(us, off_pos, 12, True)):
        x, _, z = struct.unpack(">fff", pos)
        yield gi, x, x, z, z


def box_dist2(box, p):
    _, x0, x1, z0, z1 = box
    dx = max(x0 - p[0], 0.0, p[0] - x1)
    dz = max(z0 - p[1], 0.0, p[1] - z1)
    return dx * dx + dz * dz


class Cart:
    def __init__(self, blob):
        self.blob = blob
        cnt, self.root = sc.iset_header(blob)
        if cnt != 11:
            raise sc.RncError("root blockCount %d != 11" % cnt)
        self._obj_sets = {}
        self._set_cost = None

    def root_child(self, i):
        return self.blob[self.root[i]:self.root[i + 1]]

    # ---- graphic object -> global texture-set indices -------------------------------
    def object_sets(self, gi):
        if gi in self._obj_sets:
            return self._obj_sets[gi]
        out = set()
        gos = self.root_child(CART_ROOT_isGraphicObjects)
        n_go, go_offs = sc.iset_header(gos)
        if gi < n_go:
            gob = gos[go_offs[gi]:go_offs[gi + 1]]
            geom = child(gob, CART_GRAPHOBJ_isGeometry)
            if geom:
                geom = dec(geom)
                nodes = child(geom, CART_GEOMETRY_isNodes)
                n_nodes, noffs = sc.iset_header(nodes)
                for ni in range(n_nodes):
                    parts = child(nodes[noffs[ni]:noffs[ni + 1]], CART_NODE_isParts)
                    n_parts, poffs = sc.iset_header(parts)
                    for pi in range(n_parts):
                        part = parts[poffs[pi]:poffs[pi + 1]]
                        n_sec, soffs = sc.iset_header(part)
                        for si in range(n_sec):
                            sec = child(part[soffs[si]:soffs[si + 1]], CART_SECTION_section)
                            if sec is None or len(sec) < 4:
                                continue
                            ts = struct.unpack_from(">I", sec, 0)[0]
                            if ts != 0xFFFFFFFF:
                                out.add(ts)
        self._obj_sets[gi] = out
        return out

    # ---- per-set GPU cost (POT-padded RGBA8 per bitmap x palette, no mips) -------------
    def set_costs(self):
        if self._set_cost is None:
            cost, keys = {}, {}
            for rec in bk.walk_texture_sets(self.blob):
                if "error" in rec:
                    continue
                site = (rec["site"], rec["set"])
                c = cost.setdefault(site, [0, 0])
                c[0] += 1
                c[1] += bk.c3d_next_pot(rec["w"]) * bk.c3d_next_pot(rec["h"]) * 4
                keys.setdefault("%016x" % rec["key"], set()).add(site)
            self._set_cost, self._key_sites = cost, keys
        return self._set_cost

    def key_sites(self):
        self.set_costs()
        return self._key_sites

    # ---- levels ---------------------------------------------------------------------
    def n_levels(self):
        return sc.iset_header(self.root_child(CART_ROOT_isLevels))[0]

    def level(self, li):
        lv = self.root_child(CART_ROOT_isLevels)
        _, o = sc.iset_header(lv)
        return dec(lv[o[li]:o[li + 1]])

    def level_population(self, li):
        """Return {"objects": {gi: kind}, "geom": set, "sky": bool, ...} for one level."""
        lv = self.level(li)
        objs = {}
        inst = child(lv, CART_LEVEL_usInstances)
        if inst:
            for gi in uset_words(dec(inst), 0, True):
                objs.setdefault(gi, "dynamic")
        grid = child(lv, CART_LEVEL_isGridSections)
        n_grid = 0
        if grid:
            grid = dec(grid)
            n, goffs = sc.iset_header(grid)
            n_grid = n
            for g in range(n):
                gs = dec(grid[goffs[g]:goffs[g + 1]])
                if len(gs) < 8 or sc.iset_header(gs)[0] == 0:
                    continue
                for ci, (kind, off) in enumerate(CART_GRIDSECTION):
                    us = child(gs, ci)
                    if us:
                        for gi in uset_words(us, off, True):
                            objs.setdefault(gi, kind)
        geom = set()
        for gi in objs:
            geom |= self.object_sets(gi)
        sky = child(lv, CART_LEVEL_isSkyTextureSet)
        return {"objects": objs, "geom": geom, "grid_sections": n_grid,
                "sky": bool(sky and len(sky) > 8)}

    def level_order(self, li, spawn_xz):
        """Return [global set index] for level li, ordered by each object's nearest instance
        FOOTPRINT (XZ AABB) distance from spawn_xz (sky set first). The warm order M2b proposes: what the
        player can see first is warmed first, so a budget stop drops the far end."""
        lv = self.level(li)
        gd = struct.unpack(">f", dec(child(lv, 0))[:4])[0]
        best = {}

        def take(box):
            d = box_dist2(box, spawn_xz)
            if d < best.get(box[0], float("inf")):
                best[box[0]] = d
        inst = child(lv, CART_LEVEL_usInstances)
        if inst:
            for box in uset_boxes(dec(inst), "dynamic", gd):
                take(box)
        grid = dec(child(lv, CART_LEVEL_isGridSections))
        n, goffs = sc.iset_header(grid)
        for g in range(n):
            gs = dec(grid[goffs[g]:goffs[g + 1]])
            if len(gs) < 8 or sc.iset_header(gs)[0] == 0:
                continue
            for ci, (kind, _) in enumerate(CART_GRIDSECTION):
                us = child(gs, ci)
                if us:
                    for box in uset_boxes(us, kind, gd):
                        take(box)
        order, seen = [], set()
        for gi in sorted(best, key=lambda k: (best[k], k)):
            for ts in sorted(self.object_sets(gi)):
                if ts not in seen:
                    seen.add(ts)
                    order.append(("global", ts))
        sky = child(lv, CART_LEVEL_isSkyTextureSet)
        if sky and len(sky) > 8:
            order.insert(0, ("level:%d" % li, li))
        return order

    def warp_point(self, warp_id):
        wd = dec(self.root_child(CART_ROOT_isWarpDests))
        ids = child(wd, CART_WARPDESTS_usIDs)
        dests = child(wd, CART_WARPDESTS_usWarpDests)
        isz, icnt = sc.uset_header(ids)
        dsz, _ = sc.uset_header(dests)
        for k in range(icnt):
            if struct.unpack_from(">I", ids, 8 + k * isz)[0] == warp_id:
                x, y, z = struct.unpack_from(">fff", dests, 8 + k * dsz)
                lvl = struct.unpack_from(">H", dests, 8 + k * dsz + 16)[0]
                return lvl, (x, z)
        return None, None

    def particle_sets(self):
        pe = dec(self.root_child(CART_ROOT_isParticleEffects))
        us = child(pe, CART_PARTICLEEFFECTS_usParticles)
        out = set()
        for v in uset_words(us, 72, False):
            if v != 0xFFFF:
                out.add(v)
        return out

    def warp_level(self, warp_id):
        wd = dec(self.root_child(CART_ROOT_isWarpDests))
        ids = child(wd, CART_WARPDESTS_usIDs)
        dests = child(wd, CART_WARPDESTS_usWarpDests)
        isz, icnt = sc.uset_header(ids)
        dsz, _ = sc.uset_header(dests)
        for k in range(icnt):
            if struct.unpack_from(">I", ids, 8 + k * isz)[0] == warp_id:
                return struct.unpack_from(">H", dests, 8 + k * dsz + 16)[0]
        return None

    def cost_of(self, sites):
        c = self.set_costs()
        tex = sum(c.get(s, (0, 0))[0] for s in sites)
        byt = sum(c.get(s, (0, 0))[1] for s in sites)
        return tex, byt


def order_fnv(order):
    """FNV-1a 32 over the ordered entries, each a BE u32: global set n -> n, sky -> 0xFF000000|level.
    The runtime walk (src/PR/tengine/texwarm.c) logs the same digest; equal digests = same order."""
    h = 0x811C9DC5
    for site, i in order:
        v = i if site == "global" else (0xFF000000 | i)
        for byte in struct.pack(">I", v):
            h = ((h ^ byte) * 0x01000193) & 0xFFFFFFFF
    return h


def predicted_sites(cart, li, with_particles):
    pop = cart.level_population(li)
    sites = {("global", s) for s in pop["geom"]}
    if pop["sky"]:
        sites.add(("level:%d" % li, li))
    if with_particles:
        sites |= {("global", s) for s in cart.particle_sets()}
    return pop, sites


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--rom", default=sc.DEFAULT_ROM)
    ap.add_argument("--level", type=int)
    ap.add_argument("--sets", action="store_true", help="list the set indices")
    ap.add_argument("--warp", type=int, help="print the level a warp id lands in")
    ap.add_argument("--order", nargs=3, metavar=("LEVEL", "X", "Z"),
                    help="print the warm order for LEVEL from spawn (X, Z) with its FNV")
    ap.add_argument("--check", nargs=2, metavar=("DUMPDIR", "LEVEL"),
                    help="coverage of a TUROK_BAKE_DUMP dir against LEVEL's prediction")
    a = ap.parse_args(argv)
    if not os.path.exists(a.rom):
        print("no ROM at %s" % a.rom, file=sys.stderr)
        return 2
    blob, _ = sc.load_cart_blob("rom", a.rom)
    cart = Cart(blob)

    if a.warp is not None:
        lvl, xz = cart.warp_point(a.warp)
        print("warp %d -> level %s spawn %s" % (a.warp, lvl, xz))
        return 0

    if a.order:
        li = int(a.order[0])
        order = cart.level_order(li, (float(a.order[1]), float(a.order[2])))
        print("level %d order n=%d fnv=%08x" % (li, len(order), order_fnv(order)))
        print("   ", " ".join(("s%d" % i if site == "global" else "sky") for site, i in order))
        return 0

    part = {("global", s) for s in cart.particle_sets()}
    pt, pb = cart.cost_of(part)

    if a.check:
        ddir, li = a.check[0], int(a.check[1])
        pop, geo = predicted_sites(cart, li, False)
        ks = cart.key_sites()
        dumped = sorted(f[:-4] for f in os.listdir(ddir) if f.endswith(".bin"))
        if not dumped:
            print("FAIL: empty dump %s (the instrument did not fire)" % ddir)
            return 1
        cls = {"level": 0, "particle-only": 0, "outside": 0, "unknown-key": 0}
        outside = []
        for k in dumped:
            s = ks.get(k)
            if s is None:
                cls["unknown-key"] += 1
                outside.append((k, "not in any cart set"))
            elif s & geo:
                cls["level"] += 1
            elif s & part:
                cls["particle-only"] += 1
            else:
                cls["outside"] += 1
                outside.append((k, sorted(s)[:4]))
        print("level %d: dumped %d  in-level %d  particle-only %d  outside %d  unknown %d"
              % (li, len(dumped), cls["level"], cls["particle-only"], cls["outside"],
                 cls["unknown-key"]))
        for k, why in outside:
            print("  ! %s  %s" % (k, why))
        return 1 if outside else 0

    levels = [a.level] if a.level is not None else range(cart.n_levels())
    print("particle-effect population (global): %d sets, %d textures, %.0f KB"
          % (len(part), pt, pb / 1024.0))
    print("%5s %6s %5s %5s %4s %6s %9s %10s"
          % ("level", "grids", "objs", "sets", "sky", "tex", "KB", "KB+part"))
    for li in levels:
        try:
            pop, sites = predicted_sites(cart, li, False)
        except (sc.RncError, struct.error, IndexError) as e:
            print("%5d  (unreadable: %s)" % (li, e))
            continue
        t, b = cart.cost_of(sites)
        _, b2 = cart.cost_of(sites | part)
        print("%5d %6d %5d %5d %4s %6d %9.0f %10.0f"
              % (li, pop["grid_sections"], len(pop["objects"]), len(sites),
                 "y" if pop["sky"] else "-", t, b / 1024.0, b2 / 1024.0))
        if a.sets:
            print("   sets:", sorted(s for _, s in sites))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
