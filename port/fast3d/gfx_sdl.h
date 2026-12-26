#ifndef GFX_SDL_H
#define GFX_SDL_H

#include "gfx_window_manager_api.h"

#ifdef __cplusplus
extern "C" {
#endif
extern struct GfxWindowManagerAPI gfx_sdl;
int gfx_sdl_save_png(const char *path, int w, int h);   /* the picture on the screen, after its swap */
#ifdef __cplusplus
}
#endif

#endif
