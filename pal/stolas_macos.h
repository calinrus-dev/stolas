#ifndef STOLAS_MACOS_H
#define STOLAS_MACOS_H

/*
 * Native macOS Cocoa (NSWindow + CAMetalLayer) windowing, Retina HiDPI,
 * cursor shape, and 0.0% idle-wait event backend (Objective-C ARC).
 * Strictly <stdint.h> public types only via stolas_abi.h.
 */
#include "stolas_abi.h"
#include "stolas_keys.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct StolasMacosWindow {
    void*    ns_window;
    void*    ns_delegate;
    void*    metal_layer;
    uint32_t width;
    uint32_t height;
    float    dpi_scale;
    float    mouse_x;
    float    mouse_y;
    uint32_t key_modifiers;
    uint32_t cursor_shape;
    uint32_t resized;
    uint32_t closed;
    uint32_t focus_lost;
    uint32_t pointer_captured;
    uint32_t skip_delta;
    uint32_t fullscreen;      /* Once the animation ends */
    uint32_t fullscreen_busy; /* While it runs */
} StolasMacosWindow;

/* ASCII or Latin-1 text for one UTF-16 unit of a key press, or 0. Option composes characters on European
 * layouts; Control and Command, both STOLAS_MOD_CTRL, only start shortcuts. */
static inline uint32_t stolas_macos_text_char(uint32_t unit, uint32_t mods) {
    return ((mods & STOLAS_MOD_CTRL) == 0u && stolas_is_text(unit)) ? unit : 0u;
}

int32_t  stolas_macos_open(StolasMacosWindow* out_win, uint32_t width, uint32_t height, const char* title);
/* out_closed reports each close request once. The window stays open until stolas_macos_close. */
uint32_t stolas_macos_drain_events(
    StolasMacosWindow* win,
    StolasInputEvent*  out_events,
    uint32_t           max_events,
    uint32_t*          out_resized,
    uint32_t*          out_closed,
    int32_t            wait_idle
);
void     stolas_macos_set_cursor(StolasMacosWindow* win, uint32_t cursor_shape);
/* Hides and stops the pointer and turns its motion into STOLAS_EVENT_POINTER_DELTA. Resigning key and closing the window
 * release it too. Fails with STOLAS_ERR_IO unless the window is key. Hosts can call it every frame. */
int32_t  stolas_macos_set_pointer_capture(StolasMacosWindow* win, int32_t captured);
/* Does nothing while the animation of an earlier change runs. */
void     stolas_macos_set_fullscreen(StolasMacosWindow* win, int32_t fullscreen);
void     stolas_macos_close(StolasMacosWindow* win);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_MACOS_H */
