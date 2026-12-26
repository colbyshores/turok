/* turok_language.h -- the language of the game's text (turok.cfg `language`, options > display).
 *
 * Text only. German is the exception: with german.pak installed it is the whole German version (turok_german.h). */
#ifndef TUROK_LANGUAGE_H
#define TUROK_LANGUAGE_H

enum { TUROK_ENGLISH, TUROK_FRENCH, TUROK_SPANISH, TUROK_ITALIAN, TUROK_GERMAN, TUROK_LANGUAGES };

#ifdef __cplusplus
extern "C" {
#endif

/* TUROK_ENGLISH = 0, so `g_cfg_language ? a : b` also picks a layout: the other languages' labels are longer. */
extern int g_cfg_language;                      /* config.c */

/* An English string of the game in the player's language: one byte a letter, the accented ones as in Latin-1, or without the
 * accents for the small font, which has none. English, and a string without a translation, comes back as it is. The result is
 * good until the next call. onscrn.c COnScreen__DrawText asks for every string it draws. */
char *turokText(const char *szText, int bAccents);

/* train.c: the lines of training message nID (0-terminated), or NULL in English. */
char **turokTrainingText(int nID);

/* The large font's glyph (16 x 16, 4 bit) for an accented letter or the apostrophe; NULL if it is neither. */
unsigned char *turokAccentGlyph(int c);

#ifdef __cplusplus
}
#endif
#endif
