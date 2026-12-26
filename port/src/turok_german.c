/* turok_german.c -- german.pak and the seams that put it in the place of the US cart's blocks (port/include/turok_german.h).
 *
 * The pack is one image in memory whose blocks are in the cart's own formats. The cart image is in memory too and a device
 * address is a pointer (romdata.c), so a block of the pack is asked for by its address like any other: the cart cache copies,
 * decodes and evicts it, and the US block it stands for is never asked for.
 *
 * FILE (little-endian): PackHdr, `nobjects` PackObj, `nsets` PackBlock, `nsounds` PackSound, then the blocks. */
#include "turok_german.h"
#include "turok_voice.h"
#include "turok_voicepack.h"
#include "turok_audiodiag.h"
#include "turok_dev.h"          /* the boot log, compiled out of a release */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <PR/ultratypes.h>
#include <PR/libaudio.h>
#if defined(PLATFORM_3DS)
extern void *linearAlloc(size_t size);          /* the DSP plays the voices from it */
extern int   DSP_FlushDataCache(const void *p, uint32_t n);
/* libctru's thread calls, declared here because <3ds.h> and <PR/ultratypes.h> both define u8..u64. */
extern void *threadCreate(void (*entry)(void *), void *arg, size_t stack, int prio, int core, _Bool detached);
extern int   threadJoin(void *thread, uint64_t timeout_ns);
extern void  threadFree(void *thread);
extern int   svcGetThreadPriority(int *out, uint32_t handle);
#define CUR_THREAD_HANDLE 0xFFFF8000u
#else
#include <pthread.h>
#include <sys/mman.h>
#endif

extern int g_cfg_german;                        /* config.c: 0 US, 1 German */
extern int turokFindDataFile(const char *name, char *path, size_t n);
extern uint32_t turokCrc32(const uint8_t *p, size_t n);
extern uint8_t _staticSegmentRomStart[];        /* the cart image */
extern void audioSynthLock(void), audioSynthUnlock(void);

#define PACK_VERSION 1u
#define PACK_MAX     (1u << 20)
#define PACK_OBJECTS 8
#define PACK_SETS    256
#define PACK_SOUNDS  8
#define PACK_WAVES   16

typedef struct {
    char     magic[8];
    uint32_t version, cart, file_size, crc, pad;        /* cart: CRC-32 of its texture-set index; crc: of all that follows */
    uint32_t nobjects, nsets, nsounds, voice_off, voice_size;
} PackHdr;
typedef struct { uint32_t object, off, size; } PackObj;
typedef struct { uint32_t off, size; } PackBlock;
typedef struct { int32_t type, sample, pitch; } PackSound;
_Static_assert(sizeof(PackHdr) == 48, "the pack's layout");

static char             s_path[512];                    /* empty: no pack for this cart */
static uint32_t         s_size;
static uint8_t         *s_pack;                         /* the reader's until s_ready, constant from then on */
static const PackHdr   *s_hdr;
static const PackObj   *s_obj;
static const PackBlock *s_set;
static const PackSound *s_snd;
static uintptr_t        s_usGeometry[PACK_OBJECTS];     /* the device address of the US block of s_obj[i] */
static int              s_reading, s_ready;             /* the main thread's */
static volatile int     s_readOk;                       /* the reader's, looked at after the join */
static int              s_level;
static TurokVoicePack   s_voices;
static ALSound          s_sound[PACK_WAVES], *s_usSound[PACK_WAVES];
static ALWaveTable      s_wave[PACK_WAVES];
static ALEnvelope       s_env[PACK_WAVES];
static int              s_soundsIn;                     /* the bank's array holds s_sound */

static void german_log(const char *s)
{
#if defined(PLATFORM_3DS)
    plat3dsBootLog(s);
#else
    fprintf(stderr, "%s\n", s);
#endif
}

static uint32_t be32(const uint8_t *p) { return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3]; }

/* A block of an indexed set (cart.h); the top two bits of an offset are a block version. */
static const uint8_t *cart_block(const uint8_t *set, uint32_t i) { return set + (be32(set + 4 + 4 * i) & 0x3FFFFFFFu); }

/* ---- the pack ---- */

static int in_file(uint32_t off, uint32_t size) { return off <= s_size && size <= s_size - off && !(off & 15); }

/* Everything the seams follow is inside the image: checked once, here. The blocks' own insides are the cart formats, which the
 * CRC vouches for as the ROM's do. */
static int pack_ok(uint8_t *b)
{
    const PackHdr *h = (const PackHdr *) b;
    uint32_t i;
    const uint32_t tables = sizeof *h + h->nobjects * sizeof *s_obj + h->nsets * sizeof *s_set + h->nsounds * sizeof *s_snd;
    if (turokCrc32(b + 28, s_size - 28) != h->crc || h->nobjects > PACK_OBJECTS || h->nsets > PACK_SETS || h->nsounds > PACK_SOUNDS
        || tables > s_size || !in_file(h->voice_off, h->voice_size)) return 0;
    s_obj = (const PackObj *) (h + 1);
    s_set = (const PackBlock *) (s_obj + h->nobjects);
    s_snd = (const PackSound *) (s_set + h->nsets);
    for (i = 0; i < h->nobjects; i++) if (!in_file(s_obj[i].off, s_obj[i].size)) return 0;
    for (i = 0; i < h->nsets; i++) if (!in_file(s_set[i].off, s_set[i].size)) return 0;
    return turokVoicePackOpen(&s_voices, b + h->voice_off, h->voice_size) == 0 && s_voices.count <= PACK_WAVES;
}

/* No float arithmetic runs here, so the thread's FPSCR mode does not matter (CLAUDE.md 9c R1). */
static void reader(void *arg)
{
    FILE *f = fopen(s_path, "rb");
    (void) arg;
    s_readOk = f && fread(s_pack, 1, s_size, f) == s_size && pack_ok(s_pack);
    if (f) fclose(f);
}

#if defined(PLATFORM_3DS)
static uint8_t *pack_alloc(uint32_t n) { return (uint8_t *) linearAlloc(n); }
static void *s_thread;
static int  start_reader(void)
{   /* below the main thread, as the other packs' readers are */
    int prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    return (s_thread = threadCreate(reader, NULL, 16 * 1024, prio + 1 < 0x3F ? prio + 1 : 0x3F, -2, 0)) != NULL;
}
static void join_reader(void) { threadJoin(s_thread, UINT64_MAX); threadFree(s_thread); }
#else
/* A device address lies below 1 GB: the cache keeps a block's version in the top two bits (cart.h). */
static uint8_t *pack_alloc(uint32_t n)
{
    uint8_t *p = (uint8_t *) mmap((void *) 0x20000000, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED || (uintptr_t) p + n > 0x40000000u ? NULL : p;
}
static pthread_t s_thread;
static void *reader_main(void *arg) { reader(arg); return NULL; }
static int  start_reader(void) { return pthread_create(&s_thread, NULL, reader_main, NULL) == 0; }
static void join_reader(void) { pthread_join(s_thread, NULL); }
#endif

static void begin_read(void)
{
    if (s_reading || s_ready || !s_path[0]) return;
    if (!s_pack)
        s_pack = pack_alloc(s_size);
    if (s_pack && start_reader()) s_reading = 1;
    else { s_path[0] = 0; german_log("[german] no memory for german.pak"); }
}

/* Main thread: the pack is in memory. Waits for the reader, which the menu or the boot started long before a level loads. */
static int pack_ready(void)
{
    const uint8_t *objects = cart_block(_staticSegmentRomStart, 0);     /* CART_ROOT_isGraphicObjects */
    uint32_t i;
    char line[160];
    if (s_ready) return 1;
    begin_read();
    if (!s_reading) return 0;
    join_reader();
    s_reading = 0;
    if (!s_readOk) {
        german_log("[german] german.pak is damaged - the US version");
        s_path[0] = 0;
        return 0;
    }
    s_hdr = (const PackHdr *) s_pack;
    for (i = 0; i < s_hdr->nobjects; i++)
        s_usGeometry[i] = (uintptr_t) cart_block(cart_block(objects, s_obj[i].object), 1);      /* CART_GRAPHOBJ_isGeometry */
    s_ready = 1;
    snprintf(line, sizeof line, "[german] %s: %u objects, %u texture sets, %u waves, %u KB", s_path, (unsigned) s_hdr->nobjects,
             (unsigned) s_hdr->nsets, (unsigned) s_voices.count, (unsigned) (s_size >> 10));
    german_log(line);
    return 1;
}

void turokGermanInit(void)
{
    const uint8_t *sets = cart_block(_staticSegmentRomStart, 3);        /* CART_ROOT_isTextureSets */
    PackHdr h;
    FILE *f;
    if (!turokFindDataFile("german.pak", s_path, sizeof s_path) || !(f = fopen(s_path, "rb"))) { s_path[0] = 0; return; }
    if (fread(&h, 1, sizeof h, f) != sizeof h || memcmp(h.magic, "TRKGERM1", 8) || h.version != PACK_VERSION
        || h.file_size <= sizeof h || h.file_size > PACK_MAX || fseek(f, 0, SEEK_END) || (uint32_t) ftell(f) != h.file_size
        || be32(sets) > 4096 || turokCrc32(sets, 8 + 4 * be32(sets)) != h.cart) {
        german_log("[german] german.pak is not for this game or cart - the US version");
        s_path[0] = 0;
    }
    fclose(f);
    s_size = h.file_size;
    if (g_cfg_german) begin_read();
}

int  turokGermanInstalled(void) { return s_path[0] != 0; }
int  turokGerman(void) { return g_cfg_german && s_path[0]; }
int  turokGermanLevel(void) { return s_level; }
void turokGermanSetEnabled(int on)
{
    g_cfg_german = on ? 1 : 0;
    if (on) begin_read();                       /* the level that will use it is some time away */
}

/* ---- models and textures ---- */

void *turokGermanGeometry(void *rp, unsigned long *pSize)
{
    uint32_t i;
    if (s_level)
        for (i = 0; i < s_hdr->nobjects; i++)
            if (s_usGeometry[i] == (uintptr_t) rp) { *pSize = s_obj[i].size; return s_pack + s_obj[i].off; }
    return rp;
}

void *turokGermanTextureSet(uint32_t nSet, unsigned long *pSize)
{
    if (nSet < TUROK_GERMAN_SET || !s_ready || nSet - TUROK_GERMAN_SET >= s_hdr->nsets) return NULL;
    *pSize = s_set[nSet - TUROK_GERMAN_SET].size;
    return s_pack + s_set[nSet - TUROK_GERMAN_SET].off;
}

int turokGermanOwns(const void *p, uint32_t n)
{
    return s_ready && (const uint8_t *) p >= s_pack && (uint32_t) ((const uint8_t *) p - s_pack) <= s_size
        && n <= s_size - (uint32_t) ((const uint8_t *) p - s_pack);
}

int turokGermanLookObject(int nObject)
{
    uint32_t i;
    if (s_level)
        for (i = 0; i < s_hdr->nobjects; i++) if ((int) s_obj[i].object == nObject) return nObject + TUROK_GERMAN_LOOK;
    return nObject;
}

/* The German cart draws every section of a human with one texture frame: the foot soldiers' random head number, the others'
 * attribute (romstruc.c's own rule under GERMAN). The attribute rows here are the US cart's, where a human's is -1 because its
 * parts have a frame each, and -1 would run the robots' two colours as an animation. So of the pairs that share a robot, the
 * one that has the second look in the US game (the second cyborg, the demon lord) takes the second colour. */
int turokGermanHumanTexture(int nStyle, int nHead, int nTexture)
{
    if (nStyle < 9) return nHead;
    if (nTexture >= 0) return nTexture;
    return nStyle == 26 || nStyle == 29;
}

/* ---- sounds ---- */

/* Build the sounds of the German waves, each a copy of the bank's own sound with another wave: once, before any plays. */
static int build_sounds(ALInstrument *inst)
{
    uint32_t i;
    int16_t *pcm = NULL;
    if (s_usSound[0]) return 1;
    for (i = 0; i < s_voices.count; i++)
        if ((int) (s_voices.index[i].tblOffset >> 16) >= inst->soundCount) return 0;
    if (!turokVoiceActive()) {                  /* the software mixer plays PCM */
        uint32_t n = 0;
        for (i = 0; i < s_voices.count; i++) n += s_voices.index[i].nsamples;
        if (!(pcm = (int16_t *) malloc(n * sizeof *pcm))) return 0;
    }
    for (i = 0; i < s_voices.count; i++) {
        TurokVoiceSample *v = (TurokVoiceSample *) &s_voices.index[i];
        ALSound *us = inst->soundArray[v->tblOffset >> 16];
        s_env[i] = *us->envelope;
        s_env[i].decayTime = (s32) ((uint64_t) v->nsamples * 1000000u / 22050u);   /* the bank's: the wave's length at pitch 1 */
        s_wave[i].type = AL_RAW16_WAVE;
        s_wave[i].flags = 1;                    /* relocated */
        s_wave[i].len = (s32) (v->nsamples * 2);
        s_wave[i].base = (u8 *) pcm;
        if (pcm) {
            int16_t h1 = 0, h2 = 0;
            turokVoiceDecode(s_voices.image + v->dataOffset, v->nsamples, v->coefs, pcm, &h1, &h2);
            pcm += v->nsamples;
        } else
            turokVoiceAdopt(v, s_voices.image);
        s_sound[i] = *us;
        s_sound[i].envelope = &s_env[i];
        s_sound[i].wavetable = &s_wave[i];
        s_usSound[i] = us;
    }
#if defined(PLATFORM_3DS)
    if (turokVoiceActive()) DSP_FlushDataCache(s_voices.image, s_voices.size);
#endif
    return 1;
}

/* The bank's array names a sound by its sample number, for every way the game starts one. A sound that is playing keeps the
 * wave it started with: both sets stay in memory. */
static void set_sounds(int german)
{
    ALBankFile *bank = (ALBankFile *) turokAudioBankFile(TUROK_BANK_SFX);
    ALInstrument *inst = bank ? bank->bankArray[0]->instArray[0] : NULL;
    uint32_t i;
    if (german == s_soundsIn || !inst) return;
    audioSynthLock();
    if (!german || build_sounds(inst)) {
        for (i = 0; i < s_voices.count; i++)
            inst->soundArray[s_voices.index[i].tblOffset >> 16] = german ? &s_sound[i] : s_usSound[i];
        s_soundsIn = german;
    }
    audioSynthUnlock();
}

const struct TurokVoiceSample *turokGermanVoice(const struct ALWaveTable_s *wave)
{
    return wave >= s_wave && wave < s_wave + PACK_WAVES ? &s_voices.index[wave - s_wave] : NULL;
}

void turokGermanSound(int nSoundType, uint16_t *pSample, uint16_t *pPitch)
{
    uint32_t i;
    if (s_level)
        for (i = 0; i < s_hdr->nsounds; i++)
            if (s_snd[i].type == nSoundType) { *pSample = (uint16_t) s_snd[i].sample; *pPitch = (uint16_t) s_snd[i].pitch; }
}

void turokGermanSceneStart(void)
{
    s_level = turokGerman() && pack_ready();
    set_sounds(s_level);
}
