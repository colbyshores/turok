/* turok_models.h -- the optional pack of new models (new_models.pak, tools/hd_enemies/pack_models.py).
 *
 * One file of looks. A look is one skinned body for one choice of an object's parts (the human has several), at two levels of
 * detail, with a texture per colour variant. actskin.c draws it in place of the original sections it names; everything the pack
 * does not name (weapons, armour plates) stays the original's. No pack, a bad pack, a look without an entry, one still being
 * read: the original model. The pack is read by a worker thread, a whole look at a time. */
#ifndef TUROK_MODELS_H
#define TUROK_MODELS_H
#include <stddef.h>
#include <stdint.h>
#include "turok_gfx.h"

#define TMODEL_NODES  64
#define TMODEL_LODS   2          /* 0 = close, 1 = mid; beyond that the original model */
#define TMODEL_GROUPS 6          /* draws of one look: a texture each, or a share of the bones when they exceed one draw's */
#define TMODEL_SLOTS  3          /* materials of a look (body, head, metal); one without skins keeps the original's texture */
#define TMODEL_PALETTE 19        /* turok_skin.h TGFX_SKIN_BONES */

typedef struct { uint32_t nv, vtx, ni, idx; } TModelMesh;                    /* offsets from the look's first byte */
typedef struct { uint8_t slot, levels; uint16_t w, h, pad; uint32_t tex, bytes; uint8_t frame[TMODEL_NODES]; } TModelSkin;

/* A node that may draw any of its parts (a hand with any weapon): the sections of one of them that the look replaces. */
typedef struct { uint8_t node, part; uint16_t body; } TModelAlt;

/* A look as the file holds it (little-endian, like both hosts). */
typedef struct {
    uint16_t object;
    uint8_t  nnodes, nbones, nlods, nslots;
    uint16_t nskins;
    float    unit;                              /* vertex steps per model unit */
    uint8_t  part[TMODEL_NODES];                /* the part each node must draw, 0xFF = any */
    uint16_t body[TMODEL_NODES];                /* the sections of that part this look replaces, a bit each (see turokModelBody) */
    uint8_t  rep_node[4], rep_sect[4];          /* per slot: the original section whose material it takes */
    uint8_t  bone[TMODEL_NODES];                /* the node of each bone */
    uint8_t  ngroups[4];                        /* per level */
    uint8_t  slot[TMODEL_LODS][8], npal[TMODEL_LODS][8], pal[TMODEL_LODS][TMODEL_GROUPS][20];   /* per draw: its slot and bones */
    float    bind[TMODEL_NODES][3][4];          /* model space to the node's own, as rows */
    float    centre[TMODEL_NODES][3], half[TMODEL_NODES][3];     /* what each bone moves, in model units */
    TModelMesh mesh[TMODEL_LODS][TMODEL_GROUPS];
    uint32_t skins;                             /* offset of nskins TModelSkin */
    /* A boss whose limbs show damage one region at a time: skins 0 and 1 are the whole body clean and damaged, in one layout, and
     * a combination is put together from their blocks. region[] is a node's region (0 = never damaged), blocks one region a byte
     * for each 8-byte block of a skin, in its order. 0 = no such body. */
    uint32_t blocks;
    uint8_t  region[TMODEL_NODES];
    uint32_t nalts, alts;                       /* TModelAlt of the nodes whose part is 0xFF, and their offset */
} TModel;

void          turokModelsInit(void);            /* once, after the config and the ROM seam */
int           turokModelsInstalled(void);
int           turokModelsEnabled(void);         /* the player's option, with a pack to serve it */
void          turokModelsSetEnabled(int on);
int           turokModelNames(int object);      /* is there a look of this object at all */
int           turokModelFind(int object, const uint8_t *part, int nnodes);   /* a look, or -1 */
unsigned      turokModelBody(const TModel *m, int node, int part);          /* the sections of that part the look replaces */
const TModel *turokModelGet(int look);          /* NULL = being read, or unreadable */
TGfxTex       turokModelTexture(int look, int skin);     /* created under the caller's owner scope */
uint32_t      turokCrc32(const uint8_t *p, size_t n);                       /* zlib's, as every pack's tables use */
TGfxTex       turokModelDamaged(int look, unsigned regions);     /* ... the clean body with these regions (bit r) damaged */
#endif
