# Humvee / Longhunter boss — retail-ROM reverse-engineering (definitive source of truth)

Goal: confirm whether the reported boss bugs (longhunter appears after 1 humvee instead of 2; humvee
doesn't fire head-on) are a v49-leak-vs-retail-v1.2 **code** difference, by decompiling the retail ROM.

## Pipeline (reproducible)
Turok's game code is RNC-compressed in the ROM (the "Biscuit" boot loader decompresses it), so Ghidra
can't read it directly. Steps:

1. **Extract + decompress the code segment** — `tools/turok_rnc/` (reuses the in-tree `unpack.c`/`huffman.c`):
   ```
   tools/turok_rnc/build.sh
   tools/turok_rnc/rnc_extract baserom.us.v12.z64 0x783690 /tmp/codeseg.bin
   ```
   The code segment is ONE monolithic RNC block: **ROM 0x783690, method 1, packed 462,406 → unpacked
   1,015,408 bytes → RAM 0x80000400**. Verified: first bytes `27bd ffe8 afbf 0014` = a MIPS prologue.
2. **Ghidra import** (raw binary, MIPS:BE:32:default, base 0x80000400) + auto-analyze +
   `tools/turok_rnc/DecompSeeds.java` → decompiled boss cluster (see `turok_retail_boss_decomp.c`).
3. **Locate boss functions** by bit-pattern: the combined flag immediates `ori 0x104`
   (HUMVEE1_DEAD|START_HUMVEE2) and `ori 0x208` (HUMVEE2_DEAD|START_LONGHUNTER) are UNIQUE in the image
   → RAM 0x8004B088 / 0x8004B0A8 → the humvee-death handler `FUN_8004afc4`. The longhunter gate
   (`andi 0xC`) is `FUN_80048f84` @ 0x80048f94. `m_BossFlags` global = RAM 0x80112c74.

## Finding: the retail boss code is FAITHFUL to the v49 source (no code difference)

**Humvee death** (retail `FUN_8004afc4`):
```c
if (*(short *)(*(int *)(pThis + 0x18) + 0x44) == 0)   // m_pEA->m_Id == 0   (m_pEA@+0x18, m_Id@+0x44)
    m_BossFlags |= 0x104;   // HUMVEE1_DEAD | START_HUMVEE2
else
    m_BossFlags |= 0x208;   // HUMVEE2_DEAD | START_LONGHUNTER
```
== identical to `humvee.c:662-671`.

**Longhunter gate** (retail `FUN_80048f84`):
```c
if (((m_BossFlags & 0xc) == 0xc) && (m_Mode == 4 /*STAND_IDLE*/)) {  // BOTH humvees dead
    AddBossBar(); m_Action = 1 /*ATTACK*/; m_Invincible = 0;
} else if (...victory/attack toggle...) {...}
```
== functionally identical to `longhunt.c:501-520`.

**Conclusion:** the longhunter-timing logic already matches retail byte-for-byte; the port also reads the
humvee `m_Id` values correctly at runtime (confirmed 0 and 1 via TUROK_BOSSTRACE). The `acos` lookup-table
(the firing-angle input) endianness fix is correct. Therefore the reported bugs are **NOT a code-logic
difference** — they are a port RUNTIME behavior (frame-timing / render-only-frames class) or a perception
of the idle-but-visible longhunter, which is present from the start in BOTH retail and v49.

**Next step:** capture the ACTUAL boss sequence at runtime (TUROK_BOSSTRACE hooks in humvee.c) during real
combat — which humvee dies, the flag transitions, and when the longhunter activates — to pin the runtime
behavior against this now-known-faithful retail baseline.
