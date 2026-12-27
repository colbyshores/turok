/* png_write.h -- write an RGBA8 picture as a PNG (png_write.c; PC only, the frame captures). */
#ifndef PNG_WRITE_H
#define PNG_WRITE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* `rgba` as glReadPixels gives it: rows bottom-up, no padding. 0 = written. */
int png_write(const char *path, const uint8_t *rgba, int w, int h);

#ifdef __cplusplus
}
#endif

#endif
