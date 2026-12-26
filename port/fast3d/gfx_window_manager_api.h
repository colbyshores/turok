#ifndef GFX_WINDOW_MANAGER_API_H
#define GFX_WINDOW_MANAGER_API_H

#include <stdint.h>

// The window half of a backend (gfx_sdl2.cpp, gfx_egl.cpp, gfx_3ds.c); tgfx_frame.c is its only caller.
struct GfxWindowManagerAPI {
    void (*init)(uint32_t width, uint32_t height);      // the size is EGL's picture; the others have their own
    void (*handle_events)(void);                        // top of every frame: input, window changes, quit
    void (*get_dimensions)(uint32_t *width, uint32_t *height);
    void (*start_frame)(void);                          // the first draw of a frame is about to happen
    void (*swap_buffers)(void);
    // The GL framebuffer object that is the screen: 0 for a window, EGL's own object without one. NULL on the
    // 3DS, which never scales an internal resolution onto the screen.
    uint32_t (*get_screen_framebuffer)(void);
};

#endif
