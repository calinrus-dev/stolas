#ifndef STOLAS_WAYLAND_H
#define STOLAS_WAYLAND_H

/*
 * Dynamic native Wayland client backend (libwayland-client.so.0 via dlopen,
 * zero compile-time Wayland or xdg-shell header dependencies).
 * Strictly <stdint.h> types only.
 */
#include "stolas_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct StolasWaylandWindow {
    void*    impl;
    void*    display;
    void*    surface;
    uint32_t width;
    uint32_t height;
    uint32_t dpi_scale;
    float    mouse_x;
    float    mouse_y;
    uint32_t key_modifiers;
} StolasWaylandWindow;

int32_t  stolas_wl_open(StolasWaylandWindow* win, uint32_t width, uint32_t height, const char* title);
int32_t  stolas_wl_fd(const StolasWaylandWindow* win);
int32_t  stolas_wl_prepare_and_poll(
    StolasWaylandWindow* win,
    int32_t               extra_fd,
    int32_t               timeout_ms,
    uint32_t*             out_extra_ready
);
uint32_t stolas_wl_drain_events(
    StolasWaylandWindow* win,
    StolasInputEvent*    out_events,
    uint32_t              max_events,
    uint32_t*             out_resized,
    uint32_t*             out_closed
);
void     stolas_wl_set_cursor(StolasWaylandWindow* win, uint32_t cursor_shape);
void     stolas_wl_close(StolasWaylandWindow* win);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_WAYLAND_H */
