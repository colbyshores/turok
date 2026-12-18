/* texset_dump — decode every texture in the retail cart to RGBA8, exactly as the runtime does.
 *
 * Why: the HD-pack mapping (tools/hd/hd_map.py) is proven numerically against the N64 originals,
 * so the originals must be bit-identical to what turokNativeDecodeTexture (textload.c) uploads.
 * This tool walks the same structures the engine walks — the asset blob at ROM 0x1F00 (romdata.c
 * Path B), root item CART_ROOT_isTextureSets, one RNC block per set — decompresses with the in-tree
 * RNC decoder, applies the R/B version swap of CTextureLoader__Decompress, and decodes with the
 * same per-format rules. Host tool, little-endian x86, built -m32 (pp.h's ULONG must be 32-bit).
 *
 * usage: texset_dump <baserom.us.v12.z64> <outdir>
 *   writes <outdir>/index.tsv (one row per set) and, per animation frame f of each set, the texture
 *   the engine draws for it — bitmap f % nbitmaps with palette f % npalettes — as
 *   <outdir>/SSSS_BB_PP.rgba (w*h*4 RGBA8), and cart_id.txt: the CRC-32 of the texture-set index (the pack's
 *   cart fingerprint). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef unsigned char BYTE;
typedef unsigned short WORD;
extern WORD UnpackRNC(void *FilePtr, BYTE *OutputBuffer);

static uint32_t be32(const BYTE *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

/* CIndexedSet: DWORD count, then count+1 big-endian offsets relative to the set base. */
static uint32_t is_count(const BYTE *s) { return be32(s); }
static uint32_t is_off(const BYTE *s, int i) { return be32(s + 4 + 4 * i); }

static BYTE scale58(int v) { return (BYTE)((v * 255) / 31); }
static uint16_t sw16(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }

static void decode(int fmt, int n, const BYTE *bmp, const uint16_t *pal, BYTE *rgba)
{
	int i;
	memset(rgba, 0, (size_t)n * 4);
	switch (fmt) {
	case 0: /* CI8_RGBA */
		for (i = 0; i < n; i++) {
			uint16_t pe = pal ? sw16(pal[bmp[i]]) : 0;
			rgba[4*i+0] = scale58(pe >> 11); rgba[4*i+1] = scale58((pe >> 6) & 31);
			rgba[4*i+2] = scale58((pe >> 1) & 31); rgba[4*i+3] = (pe & 1) ? 255 : 0;
		}
		break;
	case 1: case 3: /* CI4_RGBA, CI4_IA */
		for (i = 0; i < n; i++) {
			BYTE b = bmp[i >> 1]; int idx = (i & 1) ? (b & 15) : (b >> 4);
			uint16_t pe = pal ? sw16(pal[idx]) : 0;
			if (fmt == 3) {
				rgba[4*i+0] = rgba[4*i+1] = rgba[4*i+2] = (BYTE)(pe & 0xff); rgba[4*i+3] = (BYTE)(pe >> 8);
			} else {
				rgba[4*i+0] = scale58(pe >> 11); rgba[4*i+1] = scale58((pe >> 6) & 31);
				rgba[4*i+2] = scale58((pe >> 1) & 31); rgba[4*i+3] = (pe & 1) ? 255 : 0;
			}
		}
		break;
	case 2: memcpy(rgba, bmp, (size_t)n * 4); break; /* 32_RGBA */
	case 4: /* MM16RGBA: base level */
		for (i = 0; i < n; i++) {
			uint16_t c = (uint16_t)((bmp[2*i] << 8) | bmp[2*i+1]);
			rgba[4*i+0] = scale58(c >> 11); rgba[4*i+1] = scale58((c >> 6) & 31);
			rgba[4*i+2] = scale58((c >> 1) & 31); rgba[4*i+3] = (c & 1) ? 255 : 0;
		}
		break;
	}
}

/* CTextureLoader__Decompress: version != 0 rewrites every CI palette entry in host order (the
 * runtime reads the big-endian WORD little-endian here and the decode swaps afterwards). */
static void version_swap(int fmt, BYTE *pals)
{
	uint32_t np = is_count(pals), p;
	if (fmt != 0 && fmt != 1) return;
	for (p = 0; p < np; p++) {
		uint32_t o = is_off(pals, p), sz = is_off(pals, p + 1) - o, c;
		uint16_t *col = (uint16_t *)(pals + o);
		for (c = 0; c < sz / 2; c++) {
			unsigned v = col[c];
			unsigned r = (v >> 8) & 0xf8, g = (v >> 3) & 0xf8, b = (v << 2) & 0xf8, a = v & 1;
			col[c] = (uint16_t)((g << 8) | (r << 3) | (b >> 2) | a);
		}
	}
}

/* zlib's CRC-32; names the cart's texture-set list so a pack cannot be applied to another cart. */
static uint32_t crc32_bytes(const BYTE *p, size_t n)
{
	uint32_t c = 0xFFFFFFFFu;
	size_t i;
	int k;
	for (i = 0; i < n; i++)
		for (c ^= p[i], k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
	return ~c;
}

static int write_file(const char *path, const void *p, size_t n)
{
	FILE *f = fopen(path, "wb");
	if (!f) return -1;
	if (fwrite(p, 1, n, f) != n) { fclose(f); return -1; }
	return fclose(f);
}

int main(int argc, char **argv)
{
	FILE *f; long romSize; BYTE *rom, *blob, *tsIndex; uint32_t nsets, s; char path[1024];
	FILE *idx; int ndec = 0, nfail = 0;

	if (argc != 3) { fprintf(stderr, "usage: %s <rom.z64> <outdir>\n", argv[0]); return 2; }
	f = fopen(argv[1], "rb");
	if (!f) { perror(argv[1]); return 1; }
	fseek(f, 0, SEEK_END); romSize = ftell(f); fseek(f, 0, SEEK_SET);
	rom = malloc((size_t)romSize);
	if (!rom || fread(rom, 1, (size_t)romSize, f) != (size_t)romSize) { fprintf(stderr, "short read\n"); return 1; }
	fclose(f);
	if (be32(rom) != 0x80371240u) { fprintf(stderr, "not a big-endian .z64\n"); return 1; }
	blob = rom + 0x1F00;
	if (is_count(blob) != 11) { fprintf(stderr, "cart root count %u != 11\n", is_count(blob)); return 1; }
	tsIndex = blob + is_off(blob, 3);              /* CART_ROOT_isTextureSets */
	nsets = is_count(tsIndex);
	{	/* the index as the runtime receives it (scene.c CScene__TextureSetsIndexReceived): count + offsets */
		FILE *cf;
		snprintf(path, sizeof path, "%s/cart_id.txt", argv[2]);
		cf = fopen(path, "w");
		if (!cf || fprintf(cf, "%08x\n", crc32_bytes(tsIndex, 4 + 4 * ((size_t) nsets + 1))) < 0 || fclose(cf) != 0)
			{ perror(path); return 1; }
	}
	snprintf(path, sizeof path, "%s/index.tsv", argv[2]);
	idx = fopen(path, "w");
	if (!idx) { perror(path); return 1; }
	fprintf(idx, "set\tfmt\tw\th\tnbmp\tnpal\tspeed\teffect\tversion\tsetbytes\n");
	for (s = 0; s < nsets; s++) {
		uint32_t off = is_off(tsIndex, s), len = is_off(tsIndex, s + 1) - off;
		uint32_t ver = off >> 30, roff = off & 0x3fffffffu;
		const BYTE *src = tsIndex + roff; BYTE *set; uint32_t usize; BYTE *fmtp, *bmps, *pals;
		int fmt, w, h, n, nb, np, b, p;
		if (len == 0 || (size_t)(src - rom) + 18 > (size_t)romSize) { fprintf(idx, "%u\t-1\n", s); continue; }
		if (memcmp(src, "RNC", 3) == 0) {
			usize = be32(src + 4);
			set = calloc(1, usize + 16);
			if (!set || UnpackRNC((void *)src, set) != 0) { fprintf(stderr, "set %u: RNC fail\n", s); nfail++; free(set); continue; }
		} else {
			usize = len; set = malloc(len); memcpy(set, src, len);
		}
		if (is_count(set) < 3) { fprintf(idx, "%u\t-1\n", s); free(set); continue; }
		fmtp = set + is_off(set, 0); bmps = set + is_off(set, 1); pals = set + is_off(set, 2);
		fmt = fmtp[0]; w = 1 << fmtp[2]; h = 1 << fmtp[3]; n = w * h;
		nb = (int)is_count(bmps); np = (int)is_count(pals);
		if (ver) version_swap(fmt, pals);
		fprintf(idx, "%u\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%u\t%u\n", s, fmt, w, h, nb, np, fmtp[1], fmtp[4], ver, usize);
		{
			/* frame f draws (f % nbitmaps, f % npalettes): geometry.c CGeometry__DrawSection */
			int nf = nb > np ? nb : np, fr;
			BYTE *rgba = malloc((size_t)n * 4);
			for (fr = 0; fr < nf; fr++) {
				b = fr % nb; p = np > 0 ? fr % np : 0;
				decode(fmt, n, bmps + is_off(bmps, b), np > 0 ? (const uint16_t *)(pals + is_off(pals, p)) : NULL, rgba);
				snprintf(path, sizeof path, "%s/%04u_%02d_%02d.rgba", argv[2], s, b, p);
				if (write_file(path, rgba, (size_t)n * 4) != 0) { perror(path); return 1; }
				ndec++;
			}
			free(rgba);
		}
		free(set);
	}
	fclose(idx);
	fprintf(stderr, "texset_dump: %u sets, %d textures decoded, %d RNC failures\n", nsets, ndec, nfail);
	return nfail ? 1 : 0;
}
