/* actor_dump: write every animated object of the retail cart in one plain little-endian file per object, for the Python
 * and Blender side of the enemy pipeline (rom_actor.py reads it).
 *
 * It walks the structures the engine walks: the asset blob at ROM 0x1F00, graphic objects, levels, attributes. The RNC and
 * the animation ADPCM decoders are the engine's own sources; the vertex-cache walk is geometry.c
 * turokNativeBuildSectionMesh's. The output is ROM data: it stays out of git.
 *
 * usage: actor_dump <baserom.us.v12.z64> <outdir>     (built by build_actor_dump.sh, host -m32)
 *   <outdir>/obj_NNNN.bin   u32 words and packed arrays, in the order dump_object() writes them
 *   <outdir>/objects.tsv    object index, its type, whether the loader accepts it
 *   <outdir>/instances.tsv  one row per placed actor: level, object, type, attribute row and its variant fields */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef unsigned char BYTE;
typedef unsigned short WORD;
extern WORD UnpackRNC(void *FilePtr, BYTE *OutputBuffer);
extern int adpcmDecode(short **RawBuffers, BYTE *ADPCMBuffer, int NumSignals);
extern int turok_adpcm_cap;

enum { ROOT_OBJECTS = 0, ROOT_ATTRIBUTES = 1, ROOT_TYPES = 2, ROOT_LEVELS = 6 };
enum { OBJ_INFO = 0, OBJ_GEOMETRY = 1, OBJ_ANIMS = 2 };
enum { CACHE = 32, VTX = 16, ROM_SECTION = 20 };

static BYTE *s_rom;
static size_t s_size;

static uint32_t be32(const BYTE *p) { return ((uint32_t) p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static int be16(const BYTE *p) { return (int16_t) ((p[0] << 8) | p[1]); }
static float bef(const BYTE *p) { union { uint32_t u; float f; } v; v.u = be32(p); return v.f; }

static void die(const char *what, int n) { fprintf(stderr, "actor_dump: %s (%d)\n", what, n); exit(1); }

/* CIndexedSet: count, then count + 1 offsets from the set's base. The top two bits of an offset are a block version. */
static uint32_t is_count(const BYTE *s) { return be32(s); }
static uint32_t is_offset(const BYTE *s, int i) { return be32(s + 4 + 4 * i) & 0x3fffffffu; }
static const BYTE *is_block(const BYTE *s, int i) { return s + is_offset(s, i); }
static uint32_t is_size(const BYTE *s, int i) { return is_offset(s, i + 1) - is_offset(s, i); }

/* CUnindexedSet: block size, block count, data. */
static uint32_t us_size(const BYTE *s) { return be32(s); }
static uint32_t us_count(const BYTE *s) { return be32(s + 4); }
static const BYTE *us_data(const BYTE *s) { return s + 8; }

/* The byte-plane transpose of CUnindexedSet__DeinterleaveCopy. */
static BYTE *us_planes(const BYTE *s)
{
	uint32_t	size = us_size(s), count = us_count(s), b, k;
	BYTE		*out = malloc((size_t) size * count + 1);

	for (b = 0; b < count; b++)
		for (k = 0; k < size; k++)
			out[b * size + k] = us_data(s)[k * count + b];
	return out;
}

/* A cart block, unpacked when it is RNC (always a fresh copy: the ADPCM reader may look past the end). */
static BYTE *load(const BYTE *src, uint32_t len)
{
	BYTE	*out;

	if (src < s_rom || (size_t) (src - s_rom) + len > s_size)
		die("block outside the ROM", (int) (src - s_rom));
	if (len > 18 && !memcmp(src, "RNC", 3))
	{
		out = calloc(1, be32(src + 4) + 64);
		if (UnpackRNC((void *) src, out) != 0)
			die("RNC block does not unpack", (int) (src - s_rom));
		return out;
	}
	out = calloc(1, len + 64);
	memcpy(out, src, len);
	return out;
}

static void w32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void wf(FILE *f, float v) { fwrite(&v, 4, 1, f); }
static void w16(FILE *f, int v) { int16_t s = (int16_t) v; fwrite(&s, 2, 1, f); }

static void dump_section(FILE *f, const BYTE *sect)
{
	const BYTE	*rom = is_block(sect, 0), *ps = is_block(sect, 1), *vs = is_block(sect, 2);
	int			nFacets = (int) us_count(ps), nVerts = (int) us_count(vs), slot[CACHE];
	int			loads, load, cVertex = 0, cFacet = 0, i, k = 0;
	BYTE		*v = us_planes(vs);
	uint16_t	*idx = malloc(((size_t) nFacets * 3 + 1) * 2);

	w32(f, be32(rom));					/* texture set, -1 = none */
	w32(f, be32(rom + 4));				/* material flags (matdefs.h) */
	fwrite(rom + 8, 1, 8, f);			/* colour, black colour */
	w32(f, (uint16_t) be16(rom + 16));
	w32(f, (uint16_t) be16(rom + 18));

	loads = (nVerts <= CACHE) ? 1 : 1 + (nVerts - CACHE + CACHE / 2 - 1) / (CACHE / 2);
	for (i = 0; i < CACHE; i++) slot[i] = -1;
	for (load = 0; load < loads && cFacet < nFacets; load++)
	{
		int	room = load ? CACHE / 2 : CACHE, v0 = (!load || (load & 1)) ? 0 : CACHE / 2;
		int	count = (nVerts - cVertex < room) ? nVerts - cVertex : room;

		for (i = 0; i < count; i++) slot[v0 + i] = cVertex + i;
		cVertex += count;
		while (cFacet < nFacets)
		{
			unsigned	poly = (uint16_t) be16(us_data(ps) + 2 * cFacet++);
			int			a = slot[poly & 31], b = slot[(poly >> 5) & 31], c = slot[(poly >> 10) & 31];

			if (a < 0 || b < 0 || c < 0) die("facet names an empty cache slot", cFacet);
			idx[k++] = (uint16_t) a; idx[k++] = (uint16_t) b; idx[k++] = (uint16_t) c;
			if (poly & 0x8000) break;
		}
	}
	w32(f, nVerts);
	for (i = 0; i < nVerts; i++)
	{	/* position s16 x3, uv s16 x2, normal or colour as stored */
		const BYTE *p = v + i * VTX;
		w16(f, be16(p)); w16(f, be16(p + 2)); w16(f, be16(p + 4)); w16(f, be16(p + 8)); w16(f, be16(p + 10));
		fwrite(p + 12, 1, 4, f);
	}
	w32(f, k);
	fwrite(idx, 2, k, f);
	free(idx);
	free(v);
}

static void dump_anim(FILE *f, const BYTE *an, uint32_t type, int nNodes)
{
	const BYTE	*yrots = is_block(an, 0), *index = is_block(an, 1), *orient = is_block(an, 2);
	const BYTE	*trans = is_block(an, 3), *rots = is_block(an, 4);
	int			nFrames = (int) us_count(yrots), nIndex = (int) us_count(index), n, c, i;
	short		*raw[4];

	for (i = 0; i < 4; i++) raw[i] = calloc(nFrames + 64, 2);
	turok_adpcm_cap = nFrames;
	w32(f, type);
	w32(f, nFrames);
	for (n = 0; n < nNodes; n++)
	{
		int			t = -1, r = -1;
		const BYTE	*o = us_data(orient) + n * us_size(orient), *b;

		if (n >= nIndex) die("animation has fewer nodes than the model", n);
		t = be16(us_data(index) + 4 * n);
		r = be16(us_data(index) + 4 * n + 2);
		w32(f, t != -1);				/* this node's position is animated */
		b = us_data(trans) + t * (int) us_size(trans);
		if (t != -1 && be32(b))
			adpcmDecode(raw, (BYTE *) b + 20, 3);
		for (c = 0; c < nFrames; c++)
			for (i = 0; i < 3; i++)
				wf(f, t == -1 ? bef(o + 4 * i) : be32(b) ? (float) raw[i][c] * bef(b + 16) / 32767.0f + bef(b + 4 + 4 * i)
						: bef(b + 20 + 12 * c + 4 * i));
		if (r != -1)
			adpcmDecode(raw, (BYTE *) us_data(rots) + r * us_size(rots), 4);
		for (c = 0; c < nFrames; c++)
			for (i = 0; i < 4; i++)		/* x y z t, s16 = value * 32767 */
				w16(f, r == -1 ? be16(o + 12 + 2 * i) : raw[i][c]);
	}
	for (i = 0; i < 4; i++) free(raw[i]);
}

static int dump_object(FILE *f, const BYTE *obj)
{
	const BYTE	*anims = is_block(obj, OBJ_ANIMS), *nodes, *types;
	BYTE		*info = load(is_block(obj, OBJ_INFO), is_size(obj, OBJ_INFO));
	BYTE		*geo = load(is_block(obj, OBJ_GEOMETRY), is_size(obj, OBJ_GEOMETRY));
	int			nAnims = is_size(obj, OBJ_ANIMS) ? (int) is_count(anims) : 0, nNodes, n, p, s, i;

	types = is_block(info, 1);
	nodes = is_block(geo, 1);
	nNodes = (int) is_count(nodes);
	w32(f, 0x31524341);					/* "ACR1" */
	w32(f, nNodes);
	for (n = 0; n < nNodes; n++)
	{
		const BYTE	*node = is_block(nodes, n), *child = is_block(node, 0), *part = is_block(node, 1), *parts = is_block(node, 2);

		w32(f, us_count(child));
		for (i = 0; i < (int) us_count(child); i++) w32(f, be32(us_data(child) + 4 * i));
		w32(f, us_count(part));			/* model index -> part */
		for (i = 0; i < (int) us_count(part); i++) w32(f, be32(us_data(part) + 4 * i));
		w32(f, is_count(parts));
		for (p = 0; p < (int) is_count(parts); p++)
		{
			const BYTE *pt = is_block(parts, p);
			w32(f, is_count(pt));
			for (s = 0; s < (int) is_count(pt); s++) dump_section(f, is_block(pt, s));
		}
	}
	w32(f, nAnims);
	for (i = 0; i < nAnims; i++)
	{
		BYTE *an = load(is_block(anims, i), is_size(anims, i));
		dump_anim(f, an, i < (int) us_count(types) ? be32(us_data(types) + 4 * i) : 0xffffffffu, nNodes);
		free(an);
	}
	free(info);
	free(geo);
	return nAnims;
}

int main(int argc, char **argv)
{
	const BYTE	*root, *objs, *types, *attrs, *levels;
	char		path[1024];
	FILE		*f, *tsv;
	int			o, l, i, nAttr;
	uint32_t	attrSize;

	if (argc != 3) { fprintf(stderr, "usage: %s <rom.z64> <outdir>\n", argv[0]); return 2; }
	if (!(f = fopen(argv[1], "rb"))) { perror(argv[1]); return 1; }
	fseek(f, 0, SEEK_END); s_size = (size_t) ftell(f); fseek(f, 0, SEEK_SET);
	s_rom = malloc(s_size + 64);
	if (fread(s_rom, 1, s_size, f) != s_size || be32(s_rom) != 0x80371240u) die("not a readable .z64", 0);
	fclose(f);
	root = s_rom + 0x1F00;
	if (is_count(root) != 11) die("cart root item count", (int) is_count(root));
	objs = is_block(root, ROOT_OBJECTS);
	types = load(is_block(root, ROOT_TYPES), is_size(root, ROOT_TYPES));
	attrs = load(is_block(root, ROOT_ATTRIBUTES), is_size(root, ROOT_ATTRIBUTES));
	levels = is_block(root, ROOT_LEVELS);
	attrSize = us_size(attrs);
	nAttr = (int) us_count(attrs);
	fprintf(stderr, "actor_dump: %u objects, %u types, %d attribute rows of %u bytes, %u levels\n",
			is_count(objs), us_count(types), nAttr, attrSize, is_count(levels));
	if (attrSize != 80) die("attribute row size", (int) attrSize);

	snprintf(path, sizeof path, "%s/objects.tsv", argv[2]);
	if (!(tsv = fopen(path, "w"))) { perror(path); return 1; }
	fprintf(tsv, "object\ttype\tanims\n");
	for (o = 0; o < (int) is_count(objs); o++)
	{
		int	nAnims = 0;

		if (is_size(objs, o))
		{
			snprintf(path, sizeof path, "%s/obj_%04d.bin", argv[2], o);
			if (!(f = fopen(path, "wb"))) { perror(path); return 1; }
			nAnims = dump_object(f, is_block(objs, o));
			fclose(f);
		}
		fprintf(tsv, "%d\t%d\t%d\n", o, o < (int) us_count(types) ? be16(us_data(types) + 2 * o) : -1, nAnims);
	}
	fclose(tsv);

	snprintf(path, sizeof path, "%s/instances.tsv", argv[2]);
	if (!(tsv = fopen(path, "w"))) { perror(path); return 1; }
	fprintf(tsv, "level\tobject\ttype\tattr\tmodel\ttexture\tstyle\ttypeflags\ttypeflags3\tsx\tsy\tsz\n");
	for (l = 0; l < (int) is_count(levels); l++)
	{
		const BYTE	*level = is_block(levels, l);
		BYTE		*set, *rows;

		if (!is_size(levels, l) || !is_size(level, 2)) continue;
		set = load(is_block(level, 2), is_size(level, 2));
		if (us_size(set) != 36) die("instance row size", (int) us_size(set));
		rows = us_planes(set);
		for (i = 0; i < (int) us_count(set); i++)
		{
			const BYTE	*r = rows + 36 * i, *a;
			int			v = be16(r + 4);

			fprintf(tsv, "%d\t%d\t%d\t%d", l, be16(r), be16(r + 2), v);
			if (v >= 0 && v < nAttr)
			{
				a = us_data(attrs) + 80 * v;
				fprintf(tsv, "\t%d\t%d\t%d\t%08x\t%04x", a[76], (signed char) a[77], (signed char) a[78], be32(a + 56), (uint16_t) be16(a + 64));
			}
			else
				fprintf(tsv, "\t-1\t-1\t-1\t0\t0");
			fprintf(tsv, "\t%g\t%g\t%g\n", bef(r + 24), bef(r + 28), bef(r + 32));
		}
		free(rows);
		free(set);
	}
	fclose(tsv);
	return 0;
}
