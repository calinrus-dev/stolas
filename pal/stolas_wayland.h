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
    uint32_t pointer_captured;
    uint32_t fullscreen; /* Last request, or what the compositor did since */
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
/* Hides and locks the pointer and turns its motion into STOLAS_EVENT_POINTER_DELTA. mouse_x and mouse_y hold still until
 * the release. Losing the focus releases it too, and until the focus comes back this fails with STOLAS_ERR_IO, as it does
 * without a mouse. Hosts can call it every frame. A compositor without zwp_relative_pointer_manager_v1 reports no motion
 * past the edge of the window. */
int32_t  stolas_wayland_set_pointer_capture(StolasWaylandWindow* win, int32_t captured);
/* Asks the compositor. The new size arrives as STOLAS_EVENT_RESIZE. */
void     stolas_wayland_set_fullscreen(StolasWaylandWindow* win, int32_t fullscreen);
void     stolas_wl_close(StolasWaylandWindow* win);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_WAYLAND_H */
