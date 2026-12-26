/* turok_german.h -- the German version of the game (turok.cfg `german`, the options menu, german.pak).
 *
 * The German cart is the same game with every human but Turok a robot, no blood, six other death and injury sounds and German
 * text. Its models, texture sets and waves come from german.pak (tools/german/make_german_pack.sh) in the cart's own formats:
 * while the option is on they stand in for the US cart's blocks at the loader's seams, so nothing is resident twice and the
 * engine draws them as it draws everything else. Animations, levels and enemy attributes stay the US cart's.
 *
 * Two questions, because a level that is running keeps the blocks it was loaded with:
 *   turokGerman()       the player's option, with a pack to serve it: text, blood
 *   turokGermanLevel()  the level was started with the German blocks: models, their parts and palettes, melting, sounds
 * No pack: both are 0 and the menu has no row. The pack is read once, by a thread, when the option is first on, and kept. */
#ifndef TUROK_GERMAN_H
#define TUROK_GERMAN_H
#include <stdint.h>

#define TUROK_GERMAN_SET   0x8000u      /* a section's texture-set number from here on is a set of german.pak */
#define TUROK_GERMAN_LOOK  0x4000       /* turok_models.h: a new-model look of object N's German version is packed as object N + this */

void turokGermanInit(void);             /* once, after the config and the ROM seam */
int  turokGermanInstalled(void);
int  turokGerman(void);
void turokGermanSetEnabled(int on);
int  turokGermanLevel(void);

/* A scene is about to be built (scene.c CScene__Construct, the cart cache is empty): take the option over for it. */
void turokGermanSceneStart(void);

/* The loader's seams. Each answers with the US cart's own value unless the level is German and the pack has the block. */
void *turokGermanGeometry(void *rpGeometry, unsigned long *pSize);           /* geometry.c CGeometry__RequestBlock */
void *turokGermanTextureSet(uint32_t nSet, unsigned long *pSize);            /* romstruc.c: a set number >= TUROK_GERMAN_SET, else NULL */
int   turokGermanOwns(const void *p, uint32_t nBytes);                  /* romdata.c: is this device address inside the pack */
int   turokGermanLookObject(int nObject);                               /* actskin.c: the number to look a new model up under */
/* scene.c CScene__DoSoundEffect: the element's sample number and pitch (the cart's short float, romstruc.h SF) for this sound. */
void  turokGermanSound(int nSoundType, uint16_t *pSample, uint16_t *pPitch);
/* romstruc.c: the texture frame of a human's sections, which the German cart picks for the whole robot. */
int   turokGermanHumanTexture(int nStyle, int nHead, int nTexture);

struct TurokVoiceSample;
struct ALWaveTable_s;
const struct TurokVoiceSample *turokGermanVoice(const struct ALWaveTable_s *wave);     /* turok_voice.c; NULL = not one of ours */

/* Text (turok_german_text.c): the German for an English string of the game, or the string itself. onscrn.c COnScreen__DrawText. */
char  *turokGermanText(char *szText, int bUmlauts);
/* train.c: the German lines of training message nID (0-terminated), or NULL when the game speaks English. */
char **turokGermanTraining(int nID);

#endif
