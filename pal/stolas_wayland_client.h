#ifndef STOLAS_WAYLAND_CLIENT_H
#define STOLAS_WAYLAND_CLIENT_H

/*
 * Self-contained Wayland client ABI (binary-exact with libwayland-client.so.0), private to stolas_wayland.c.
 */
#include "stolas_abi.h"

struct wl_proxy;
struct wl_display;
struct wl_registry;
struct wl_compositor;
struct wl_surface;
struct wl_seat;
struct wl_pointer;
struct wl_keyboard;
struct wl_output;
struct wl_interface;

typedef int32_t wl_fixed_t;
typedef struct wl_array     { size_t size; size_t alloc; void* data; } wl_array;
typedef struct wl_message   { const char* name; const char* signature; const struct wl_interface** types; } wl_message;
typedef struct wl_interface { const char* name; int32_t version; int32_t method_count; const wl_message* methods; int32_t event_count; const wl_message* events; } wl_interface;
typedef union wl_argument   { int32_t i; uint32_t u; wl_fixed_t f; const char* s; void* o; uint32_t n; wl_array* a; int32_t h; } wl_argument;

STOLAS_STATIC_ASSERT(sizeof(wl_message) == 24, "wl_message size");
STOLAS_STATIC_ASSERT(sizeof(wl_interface) == 40, "wl_interface size");
STOLAS_STATIC_ASSERT(sizeof(wl_array) == 24, "wl_array size");
STOLAS_STATIC_ASSERT(sizeof(wl_argument) == 8, "wl_argument size");

#define WL_MARSHAL_FLAG_DESTROY       1u
#define WL_DISPLAY_GET_REGISTRY       1u
#define WL_REGISTRY_BIND              0u
#define WL_COMPOSITOR_CREATE_SURFACE  0u
#define WL_SURFACE_DESTROY            0u
#define WL_SURFACE_ATTACH             1u
#define WL_SURFACE_DAMAGE             2u
#define WL_SURFACE_COMMIT             6u
#define WL_SURFACE_SET_BUFFER_SCALE   8u
#define WL_SEAT_GET_POINTER           0u
#define WL_SEAT_GET_KEYBOARD          1u
#define WL_SEAT_CAP_POINTER           1u
#define WL_SEAT_CAP_KEYBOARD          2u
#define WL_POINTER_SET_CURSOR         0u
#define WL_POINTER_RELEASE            1u
#define WL_KEYBOARD_RELEASE           0u
#define WP_CSHAPE_MGR_DESTROY         0u
#define WP_CSHAPE_MGR_GET_POINTER     1u
#define WP_CSHAPE_DEV_DESTROY         0u
#define WP_CSHAPE_DEV_SET_SHAPE       1u
#define ZWP_REL_MGR_DESTROY           0u
#define ZWP_REL_MGR_GET_POINTER       1u
#define ZWP_REL_PTR_DESTROY           0u
#define ZWP_CONSTRAINTS_DESTROY       0u
#define ZWP_CONSTRAINTS_LOCK_POINTER  1u
#define ZWP_LOCKED_PTR_DESTROY        0u
#define ZWP_LIFETIME_PERSISTENT       2u
#define XDG_WM_BASE_DESTROY           0u
#define XDG_WM_BASE_GET_XDG_SURFACE   2u
#define XDG_WM_BASE_PONG              3u
#define XDG_SURFACE_DESTROY           0u
#define XDG_SURFACE_GET_TOPLEVEL      1u
#define XDG_SURFACE_ACK_CONFIGURE     4u
#define XDG_TOPLEVEL_DESTROY          0u
#define XDG_TOPLEVEL_SET_TITLE        2u
#define XDG_TOPLEVEL_SET_APP_ID       3u
#define XDG_TOPLEVEL_SET_FULLSCREEN   11u
#define XDG_TOPLEVEL_UNSET_FULLSCREEN 12u
#define XDG_TOPLEVEL_STATE_FULLSCREEN 2u

typedef struct wl_display* (*PFN_wl_display_connect)(const char*);
typedef void               (*PFN_wl_display_disconnect)(struct wl_display*);
typedef int                (*PFN_wl_display_get_fd)(struct wl_display*);
typedef int                (*PFN_wl_display_roundtrip)(struct wl_display*);
typedef int                (*PFN_wl_display_dispatch_pending)(struct wl_display*);
typedef int                (*PFN_wl_display_prepare_read)(struct wl_display*);
typedef int                (*PFN_wl_display_read_events)(struct wl_display*);
typedef void               (*PFN_wl_display_cancel_read)(struct wl_display*);
typedef int                (*PFN_wl_display_flush)(struct wl_display*);
typedef int                (*PFN_wl_proxy_add_listener)(struct wl_proxy*, void (**)(void), void*);
typedef void               (*PFN_wl_proxy_destroy)(struct wl_proxy*);
typedef uint32_t           (*PFN_wl_proxy_get_version)(struct wl_proxy*);
typedef struct wl_proxy*   (*PFN_wl_proxy_marshal_array_flags)(struct wl_proxy*, uint32_t, const wl_interface*, uint32_t, uint32_t, wl_argument*);

typedef struct wl_registry_listener {
    void (*global)(void*, struct wl_registry*, uint32_t, const char*, uint32_t);
    void (*global_remove)(void*, struct wl_registry*, uint32_t);
} wl_registry_listener;

typedef struct wl_seat_listener {
    void (*capabilities)(void*, struct wl_seat*, uint32_t);
    void (*name)(void*, struct wl_seat*, const char*);
} wl_seat_listener;

typedef struct wl_pointer_listener {
    void (*enter)(void*, struct wl_pointer*, uint32_t, struct wl_surface*, wl_fixed_t, wl_fixed_t);
    void (*leave)(void*, struct wl_pointer*, uint32_t, struct wl_surface*);
    void (*motion)(void*, struct wl_pointer*, uint32_t, wl_fixed_t, wl_fixed_t);
    void (*button)(void*, struct wl_pointer*, uint32_t, uint32_t, uint32_t, uint32_t);
    void (*axis)(void*, struct wl_pointer*, uint32_t, uint32_t, wl_fixed_t);
    void (*frame)(void*, struct wl_pointer*);
    void (*axis_source)(void*, struct wl_pointer*, uint32_t);
    void (*axis_stop)(void*, struct wl_pointer*, uint32_t, uint32_t);
    void (*axis_discrete)(void*, struct wl_pointer*, uint32_t, int32_t);
    void (*axis_value120)(void*, struct wl_pointer*, uint32_t, int32_t);
    void (*axis_relative_direction)(void*, struct wl_pointer*, uint32_t, uint32_t);
    void (*warp)(void*, struct wl_pointer*, wl_fixed_t, wl_fixed_t);
} wl_pointer_listener;

typedef struct wl_keyboard_listener {
    void (*keymap)(void*, struct wl_keyboard*, uint32_t, int32_t, uint32_t);
    void (*enter)(void*, struct wl_keyboard*, uint32_t, struct wl_surface*, wl_array*);
    void (*leave)(void*, struct wl_keyboard*, uint32_t, struct wl_surface*);
    void (*key)(void*, struct wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t);
    void (*modifiers)(void*, struct wl_keyboard*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    void (*repeat_info)(void*, struct wl_keyboard*, int32_t, int32_t);
} wl_keyboard_listener;

typedef struct wl_surface_listener {
    void (*enter)(void*, struct wl_surface*, struct wl_output*);
    void (*leave)(void*, struct wl_surface*, struct wl_output*);
    void (*preferred_buffer_scale)(void*, struct wl_surface*, int32_t);
    void (*preferred_buffer_transform)(void*, struct wl_surface*, uint32_t);
} wl_surface_listener;

typedef struct wl_output_listener {
    void (*geometry)(void*, struct wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t);
    void (*mode)(void*, struct wl_output*, uint32_t, int32_t, int32_t, int32_t);
    void (*done)(void*, struct wl_output*);
    void (*scale)(void*, struct wl_output*, int32_t);
} wl_output_listener;

typedef struct xdg_wm_base_listener  { void (*ping)(void*, void*, uint32_t); } xdg_wm_base_listener;
typedef struct xdg_surface_listener  { void (*configure)(void*, void*, uint32_t); } xdg_surface_listener;
typedef struct xdg_toplevel_listener {
    void (*configure)(void*, void*, int32_t, int32_t, wl_array*);
    void (*close)(void*, void*);
} xdg_toplevel_listener;

typedef struct zwp_relative_pointer_listener {
    void (*relative_motion)(void*, void*, uint32_t, uint32_t, wl_fixed_t, wl_fixed_t, wl_fixed_t, wl_fixed_t);
} zwp_relative_pointer_listener;

struct wl_shm;
struct wl_buffer;
struct wl_cursor_theme;
typedef struct wl_cursor_image {
    uint32_t width, height, hotspot_x, hotspot_y, delay;
} wl_cursor_image;
typedef struct wl_cursor {
    uint32_t          image_count;
    wl_cursor_image** images;
    char*             name;
} wl_cursor;
typedef struct wl_cursor_theme* (*PFN_wl_cursor_theme_load)(const char*, int, struct wl_shm*);
typedef void                    (*PFN_wl_cursor_theme_destroy)(struct wl_cursor_theme*);
typedef wl_cursor*              (*PFN_wl_cursor_theme_get_cursor)(struct wl_cursor_theme*, const char*);
typedef struct wl_buffer*       (*PFN_wl_cursor_image_get_buffer)(wl_cursor_image*);

#endif /* STOLAS_WAYLAND_CLIENT_H */
