/* cart_blocks: write the unpacked cart blocks tools/german/make_german_pack.py works from. The RNC decoder is the engine's
 * own source (src/PR/tengine/unpack.c), so this is a -m32 host tool like tools/hd/texset_dump.c. Its output is ROM data: it
 * stays out of git.
 *
 * usage: cart_blocks <baserom.us.v12.z64> <outdir>     (built and run by make_german_pack.sh)
 *   geo_NNNN.bin  the geometry block of an object of the list below
 *   tex_NNNN.bin  every texture set
 *   sounds.bin    the sound effect definitions
 *   objects.bin, attributes.bin, texindex.bin   the root's object index, its attribute rows and its texture-set index */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef unsigned char BYTE;
typedef unsigned short WORD;
extern WORD UnpackRNC(void *FilePtr, BYTE *OutputBuffer);

enum { OBJECTS = 0, ATTRIBUTES = 1, TEXTURE_SETS = 3, SOUND_EFFECTS = 5, GEOMETRY = 1 };      /* cartdir.h */
static const int s_objects[] = { 476, 479, 492 };

static const char	*s_dir;
static const BYTE	*s_end;

static uint32_t be32(const BYTE *p) { return ((uint32_t) p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static uint32_t is_offset(const BYTE *s, int i) { return be32(s + 4 + 4 * i) & 0x3fffffffu; }    /* less the version bits */
static const BYTE *is_block(const BYTE *s, int i) { return s + is_offset(s, i); }
static uint32_t is_size(const BYTE *s, int i) { return is_offset(s, i + 1) - is_offset(s, i); }

static void die(const char *what) { fprintf(stderr, "cart_blocks: %s\n", what); exit(1); }

static void put(const char *name, const BYTE *src, uint32_t len)
{
	char	path[1024];
	BYTE	*out = NULL;
	FILE	*f;

	if (src + len > s_end) die("block outside the ROM");
	if (len > 18 && !memcmp(src, "RNC", 3))
	{
		out = calloc(1, be32(src + 4) + 64);
		if (!out || UnpackRNC((void *) src, out) != 0) die("a block does not unpack");
		len = be32(src + 4);
		src = out;
	}
	snprintf(path, sizeof path, "%s/%s", s_dir, name);
	f = fopen(path, "wb");
	if (!f || fwrite(src, 1, len, f) != len || fclose(f)) { perror(path); exit(1); }
	free(out);
}

int main(int argc, char **argv)
{
	const BYTE	*root, *objs, *tex;
	BYTE		*rom;
	char		name[32];
	FILE		*f;
	long		size;
	unsigned	i;

	if (argc != 3) { fprintf(stderr, "usage: %s <rom.z64> <outdir>\n", argv[0]); return 2; }
	if (!(f = fopen(argv[1], "rb"))) { perror(argv[1]); return 1; }
	fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
	rom = calloc(1, (size_t) size + 64);
	if (!rom || fread(rom, 1, (size_t) size, f) != (size_t) size || size != 0x800000 || be32(rom) != 0x80371240u)
		die("not a readable 8 MB .z64");
	fclose(f);
	s_dir = argv[2];
	s_end = rom + size;
	root = rom + 0x1F00;
	if (be32(root) != 11) die("not the retail US v1.2 cart");
	objs = is_block(root, OBJECTS);
	tex = is_block(root, TEXTURE_SETS);
	for (i = 0; i < sizeof s_objects / sizeof *s_objects; i++)
	{
		const BYTE *obj = is_block(objs, s_objects[i]);
		snprintf(name, sizeof name, "geo_%04d.bin", s_objects[i]);
		put(name, is_block(obj, GEOMETRY), is_size(obj, GEOMETRY));
	}
	for (i = 0; i < be32(tex); i++)
		if (is_size(tex, (int) i))
		{
			snprintf(name, sizeof name, "tex_%04u.bin", i);
			put(name, is_block(tex, (int) i), is_size(tex, (int) i));
		}
	put("texindex.bin", tex, 8 + 4 * be32(tex));
	put("objects.bin", objs, 8 + 4 * be32(objs));
	put("sounds.bin", is_block(root, SOUND_EFFECTS), is_size(root, SOUND_EFFECTS));
	put("attributes.bin", is_block(root, ATTRIBUTES), is_size(root, ATTRIBUTES));
	return 0;
}
