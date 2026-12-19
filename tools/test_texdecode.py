#!/usr/bin/env python3
"""Texture-decode fixture: the REAL turokNativeDecodeTexels / turokNativeTexelHash from src/PR/tengine/textload.c
against the per-byte decode they replaced (kept here, verbatim, as the oracle). Every format, every palette size
from none to full (short palettes take the per-texel path), odd texel counts, random content. Asserts the RGBA8
output is byte-identical and that the texel hash pairs images exactly as equality does on the samples."""
import random, re, subprocess, sys, tempfile
from pathlib import Path
repo = Path(__file__).resolve().parent.parent
src = (repo / "src/PR/tengine/textload.c").read_text()
def between(a, b):
    i = src.index(a); return src[i:src.index(b, i)]
helpers = between("static uint16_t turokSwap16(uint16_t v)", "\n#if !defined(PLATFORM_3DS)") + \
          between("#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__",
                  "static void turokNativeDecodeTexture(CIndexedSet")
ORACLE = r'''
/* the byte loop as it was before the table decode (textload.c at e818703b), the oracle */
static int oracle(int fmt, const BYTE *pBitmap, const WORD *pPalette, int n, BYTE *rgba) {
  int i;
  for (i = 0; i < n * 4; i++) rgba[i] = 0;
  switch (fmt) {
  case TEXTURE_FORMAT_CI8_RGBA:
    for (i = 0; i < n; i++) { uint16_t pe = pPalette ? turokSwap16(pPalette[pBitmap[i]]) : 0;
      int a = pe & 1, r = pe >> 11, g = (pe >> 6) & 0x1f, b = (pe >> 1) & 0x1f;
      rgba[4*i+0] = turokScale5to8(r); rgba[4*i+1] = turokScale5to8(g); rgba[4*i+2] = turokScale5to8(b); rgba[4*i+3] = a ? 255 : 0; }
    break;
  case TEXTURE_FORMAT_CI4_RGBA: case TEXTURE_FORMAT_CI4_IA:
    for (i = 0; i < n; i++) { BYTE byte = pBitmap[i >> 1]; int idx = (i & 1) ? (byte & 0x0f) : (byte >> 4);
      uint16_t pe = pPalette ? turokSwap16(pPalette[idx]) : 0;
      if (fmt == TEXTURE_FORMAT_CI4_IA) { BYTE in = (BYTE)(pe & 0xff), al = (BYTE)(pe >> 8);
        rgba[4*i+0] = in; rgba[4*i+1] = in; rgba[4*i+2] = in; rgba[4*i+3] = al; }
      else { int a = pe & 1, r = pe >> 11, g = (pe >> 6) & 0x1f, b = (pe >> 1) & 0x1f;
        rgba[4*i+0] = turokScale5to8(r); rgba[4*i+1] = turokScale5to8(g); rgba[4*i+2] = turokScale5to8(b); rgba[4*i+3] = a ? 255 : 0; } }
    break;
  case TEXTURE_FORMAT_32_RGBA: for (i = 0; i < n * 4; i++) rgba[i] = pBitmap[i]; break;
  case TEXTURE_FORMAT_MM16RGBA:
    for (i = 0; i < n; i++) { uint16_t c = (uint16_t)((pBitmap[2*i] << 8) | pBitmap[2*i+1]);
      int a = c & 1, r = c >> 11, g = (c >> 6) & 0x1f, b = (c >> 1) & 0x1f;
      rgba[4*i+0] = turokScale5to8(r); rgba[4*i+1] = turokScale5to8(g); rgba[4*i+2] = turokScale5to8(b); rgba[4*i+3] = a ? 255 : 0; }
    break;
  default: return 0;
  }
  return 1;
}
'''
DRV = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t BYTE; typedef uint16_t WORD;
#define TEXTURE_FORMAT_CI8_RGBA 0
#define TEXTURE_FORMAT_CI4_RGBA 1
#define TEXTURE_FORMAT_32_RGBA 2
#define TEXTURE_FORMAT_CI4_IA 3
#define TEXTURE_FORMAT_MM16RGBA 4
%HELPERS%
%ORACLE%
static uint32_t rs = 12345u;
static uint32_t rnd(void) { rs = rs * 1664525u + 1013904223u; return rs >> 8; }
int main(void) {
  static BYTE bmp[4 * 4096 + 64]; static WORD pal[256 + 8]; static BYTE a[4 * 4096 + 16]; static uint32_t b[4096 + 4];
  int fail = 0, cases = 0, fmts[5] = {0, 1, 2, 3, 4}, ns[] = {1, 2, 3, 7, 16, 64, 1024, 4096};
  int pals[] = {-1, 0, 1, 15, 16, 17, 128, 255, 256};
  for (int fi = 0; fi < 5; fi++) for (int ni = 0; ni < 8; ni++) for (int pi = 0; pi < 9; pi++) for (int rep = 0; rep < 6; rep++) {
    int f = fmts[fi], n = ns[ni], np = pals[pi];
    for (unsigned k = 0; k < sizeof bmp; k++) bmp[k] = (BYTE) rnd();
    /* the palette array always holds 256 readable entries (as cart memory does past a short block); np says how
     * many of them the BLOCK holds: an index past it must still decode exactly as the byte loop read it */
    for (int k = 0; k < 256 + 8; k++) pal[k] = (WORD) rnd();
    if (rep == 1) for (int k = 0; k < 256; k++) pal[k] = (WORD) (rnd() & 0x0101);     /* sparse / alpha-only */
    if (rep == 2) for (unsigned k = 0; k < sizeof bmp; k++) bmp[k] &= 0x11;            /* few indices */
    const WORD *pp = np < 0 ? NULL : pal;
    memset(a, 0xAB, sizeof a); memset(b, 0xCD, sizeof b);
    int ra = oracle(f, bmp, pp, n, a), rb = turokNativeDecodeTexels(f, bmp, pp, np < 0 ? 0 : np, n, b);
    cases++;
    if (ra != rb || memcmp(a, b, (size_t) n * 4) != 0) {
      if (fail++ < 8) printf("MISMATCH fmt=%d n=%d pal=%d rep=%d (ret %d/%d)\n", f, n, np, rep, ra, rb);
    }
    if (((BYTE *) b)[n * 4] != 0xCD) { if (fail++ < 8) printf("OVERRUN fmt=%d n=%d\n", f, n); }
  }
  if (turokNativeDecodeTexels(9, bmp, pal, 256, 4, b) != 0) { puts("unknown format decoded"); fail++; }
  /* the hash pairs equal images and separates unequal ones (one texel bit, one key byte) */
  { BYTE key[8] = {1, 6, 6, 0, 0, 0, 0, 0}; uint32_t t1[256], t2[256]; int hd = 0;
    for (int k = 0; k < 256; k++) t1[k] = t2[k] = rnd();
    uint64_t h1 = turokNativeTexelHash(key, t1, 256), h2 = turokNativeTexelHash(key, t2, 256);
    if (h1 != h2) hd++;
    t2[200] ^= 1u << 17; if (turokNativeTexelHash(key, t2, 256) == h1) hd++;
    t2[200] ^= 1u << 17; key[3] = 2; if (turokNativeTexelHash(key, t2, 256) == h1) hd++;
    if (hd) { printf("hash pairing wrong (%d)\n", hd); fail++; } }
  printf("cases=%d mismatches=%d\n", cases, fail);
  puts(fail ? "test_texdecode: FAIL" : "test_texdecode: PASS");
  return fail != 0;
}
'''
code = DRV.replace("%HELPERS%", helpers).replace("%ORACLE%", ORACLE)
with tempfile.TemporaryDirectory() as d:
    c = Path(d) / "t.c"; exe = Path(d) / "t"; c.write_text(code)
    for flags in (["-m32", "-O2"], ["-O2"]):
        r = subprocess.run(["gcc", *flags, "-w", "-o", str(exe), str(c)], capture_output=True, text=True)
        if r.returncode: print(r.stderr[:2000]); print("test_texdecode: FAIL (compile)"); sys.exit(1)
        r = subprocess.run([str(exe)], capture_output=True, text=True); print(" ".join(flags), r.stdout.strip())
        if r.returncode: sys.exit(1)
