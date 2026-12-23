#ifndef STOLAS_MACOS_H
#define STOLAS_MACOS_H

/*
 * Native macOS Cocoa (NSWindow + CAMetalLayer) windowing, Retina HiDPI,
 * cursor shape, and 0.0% idle-wait event backend (Objective-C ARC).
 * Strictly <stdint.h> public types only via stolas_abi.h.
 */
#include "stolas_abi.h"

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
} StolasMacosWindow;

int32_t  stolas_macos_open(StolasMacosWindow* out_win, uint32_t width, uint32_t height, const char* title);
uint32_t stolas_macos_drain_events(
    StolasMacosWindow* win,
    StolasInputEvent*  out_events,
    uint32_t           max_events,
    uint32_t*          out_resized,
    uint32_t*          out_closed,
    int32_t            wait_idle
);
void     stolas_macos_set_cursor(StolasMacosWindow* win, uint32_t cursor_shape);
void     stolas_macos_close(StolasMacosWindow* win);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_MACOS_H */
