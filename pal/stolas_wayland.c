#if defined(__linux__)

#if !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include "stolas_wayland.h"
#include "stolas_keys.h"
#include "stolas_pointer.h"
#include "stolas_wayland_client.h"
#include "stolas_xkbcommon.h"
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>

#define PAL_WL_EVENT_QUEUE_CAP 64u

typedef struct PalWlImpl {
    void*                            lib;
    void*                            lib_cursor;
    StolasWaylandWindow*            pub;
    struct wl_display*               display;
    struct wl_registry*              registry;
    struct wl_compositor*            compositor;
    struct wl_shm*                   shm;
    struct wl_surface*               surface;
    struct wl_surface*               cursor_surface;
    struct wl_cursor_theme*          cursor_theme;
    struct wl_seat*                  seat;
    struct wl_pointer*               pointer;
    struct wl_keyboard*              keyboard;
    struct wl_output*                output;
    void*                            xdg_wm_base;
    void*                            xdg_surface;
    void*                            xdg_toplevel;
    void*                            cshape_mgr;
    void*                            cshape_dev;
    void*                            rel_mgr;
    void*                            constraints;
    void*                            rel_ptr;    /* Exists while the pointer is captured, like locked_ptr */
    void*                            locked_ptr;
    int32_t                          fd;
    uint32_t                         compositor_ver;
    uint32_t                         seat_ver;
    uint32_t                         ptr_enter_serial;
    uint32_t                         ptr_entered;
    wl_fixed_t                       ptr_x;      /* Keeps moving during a capture, unlike pub->mouse_x */
    wl_fixed_t                       ptr_y;
    uint32_t                         focus_lost;
    uint32_t                         cur_cursor_shape;
    uint32_t                         cursor_applied;
    uint32_t                         logical_w;
    uint32_t                         logical_h;
    uint32_t                         pending_w;
    uint32_t                         pending_h;
    uint32_t                         windowed_w; /* Size to go back to from fullscreen, or 0 */
    uint32_t                         windowed_h;
    uint32_t                         dpi_scale;
    uint32_t                         configured;
    uint32_t                         resized;
    uint32_t                         should_close;
    uint32_t                         mods;
    uint32_t                         dead_key;
    StolasXkbcommon                  xkb;
    uint32_t                         ev_count;
    StolasInputEvent                ev_queue[PAL_WL_EVENT_QUEUE_CAP];

    PFN_wl_display_connect           fn_connect;
    PFN_wl_display_disconnect        fn_disconnect;
    PFN_wl_display_get_fd            fn_get_fd;
    PFN_wl_display_roundtrip         fn_roundtrip;
    PFN_wl_display_dispatch_pending  fn_dispatch_pending;
    PFN_wl_display_prepare_read      fn_prepare_read;
    PFN_wl_display_read_events       fn_read_events;
    PFN_wl_display_cancel_read       fn_cancel_read;
    PFN_wl_display_flush             fn_flush;
    PFN_wl_proxy_add_listener        fn_add_listener;
    PFN_wl_proxy_destroy             fn_proxy_destroy;
    PFN_wl_proxy_get_version         fn_proxy_get_version;
    PFN_wl_proxy_marshal_array_flags fn_marshal;

    const wl_interface*              iface_registry;
    const wl_interface*              iface_compositor;
    const wl_interface*              iface_surface;
    const wl_interface*              iface_seat;
    const wl_interface*              iface_pointer;
    const wl_interface*              iface_keyboard;
    const wl_interface*              iface_output;
    const wl_interface*              iface_shm;
    PFN_wl_cursor_theme_load         fn_ct_load;
    PFN_wl_cursor_theme_destroy      fn_ct_destroy;
    PFN_wl_cursor_theme_get_cursor   fn_ct_get;
    PFN_wl_cursor_image_get_buffer   fn_ct_buf;

    /* Per-instance descriptors of the protocols that libwayland-client does not include */
    const wl_interface*              types_null[6];
    const wl_interface*              types_get_xdg_surface[2];
    const wl_interface*              types_get_toplevel[1];
    const wl_interface*              types_get_cshape_dev[2];
    const wl_interface*              types_get_rel_ptr[2];
    const wl_interface*              types_lock_ptr[5];
    wl_message                       xdg_wm_base_reqs[4];
    wl_message                       xdg_wm_base_evs[1];
    wl_message                       xdg_surface_reqs[5];
    wl_message                       xdg_surface_evs[1];
    wl_message                       xdg_toplevel_reqs[14];
    wl_message                       xdg_toplevel_evs[2];
    wl_message                       cshape_mgr_reqs[3];
    wl_message                       cshape_dev_reqs[2];
    wl_message                       rel_mgr_reqs[2];
    wl_message                       rel_ptr_reqs[1];
    wl_message                       rel_ptr_evs[1];
    wl_message                       constraints_reqs[3];
    wl_message                       locked_ptr_reqs[3];
    wl_message                       locked_ptr_evs[2];
    wl_interface                     iface_xdg_wm_base;
    wl_interface                     iface_xdg_surface;
    wl_interface                     iface_xdg_toplevel;
    wl_interface                     iface_cshape_mgr;
    wl_interface                     iface_cshape_dev;
    wl_interface                     iface_rel_mgr;
    wl_interface                     iface_rel_ptr;
    wl_interface                     iface_constraints;
    wl_interface                     iface_locked_ptr;
} PalWlImpl;

#define LOAD_WL_SYM(dst, lib, name) \
    do { void* _s = dlsym((lib), (name)); memcpy(&(dst), &_s, sizeof(dst)); } while (0)

static void wl_listen(PalWlImpl* w, void* proxy, const void* listener) {
    void (**lfn)(void) = NULL;
    memcpy(&lfn, &listener, sizeof(lfn));
    w->fn_add_listener((struct wl_proxy*)proxy, lfn, w);
}

static void* wl_call(PalWlImpl* w, void* proxy, uint32_t op, const wl_interface* iface, uint32_t flags, wl_argument* args) {
    return w->fn_marshal((struct wl_proxy*)proxy, op, iface, w->fn_proxy_get_version((struct wl_proxy*)proxy), flags, args);
}

static void wl_push_ev(PalWlImpl* w, uint32_t kind, uint32_t code, float x, float y) {
    if (w->ev_count < PAL_WL_EVENT_QUEUE_CAP) {
        w->ev_queue[w->ev_count++] = (StolasInputEvent){ kind, code, x, y };
    }
}

static void wl_push_delta(PalWlImpl* w, wl_fixed_t dx, wl_fixed_t dy) {
    const float sc = (float)(w->dpi_scale > 0u ? w->dpi_scale : 1u) / 256.0f;
    w->ev_count = stolas_push_delta(w->ev_queue, w->ev_count, PAL_WL_EVENT_QUEUE_CAP, (float)dx * sc, (float)dy * sc);
}

static void wl_apply_scale_and_size(PalWlImpl* w) {
    uint32_t sc = w->dpi_scale < 1u ? 1u : (w->dpi_scale > 4u ? 4u : w->dpi_scale);
    uint32_t pw = w->logical_w * sc;
    uint32_t ph = w->logical_h * sc;
    if (pw == 0u) pw = 1u;
    if (ph == 0u) ph = 1u;
    w->pub->dpi_scale = sc;
    if (w->surface && w->compositor_ver >= 3u) {
        wl_argument a[1];
        a[0].i = (int32_t)sc;
        wl_call(w, w->surface, WL_SURFACE_SET_BUFFER_SCALE, NULL, 0u, a);
    }
    if (pw != w->pub->width || ph != w->pub->height) {
        w->pub->width  = pw;
        w->pub->height = ph;
        if (w->configured) {
            w->resized = 1u;
            wl_push_ev(w, STOLAS_EVENT_RESIZE, 0u, (float)pw, (float)ph);
        }
    }
}

/* =========================================================================
 * Protocol Callbacks
 * ========================================================================= */
static void on_xdg_ping(void* d, void* wm, uint32_t serial) {
    wl_argument a[1]; a[0].u = serial;
    wl_call((PalWlImpl*)d, wm, XDG_WM_BASE_PONG, NULL, 0u, a);
}
static void on_xdg_surf_cfg(void* d, void* xs, uint32_t serial) {
    PalWlImpl* w = (PalWlImpl*)d;
    wl_argument a[1]; a[0].u = serial;
    wl_call(w, xs, XDG_SURFACE_ACK_CONFIGURE, NULL, 0u, a);
    if (w->pending_w > 0u && w->pending_h > 0u) { w->logical_w = w->pending_w; w->logical_h = w->pending_h; }
    w->configured = 1u;
    wl_apply_scale_and_size(w);
}
static void on_xdg_top_cfg(void* d, void* top, int32_t width, int32_t height, wl_array* states) {
    (void)top;
    PalWlImpl* w = (PalWlImpl*)d;
    uint32_t full = 0u;
    for (size_t i = 0u; i < states->size / sizeof(uint32_t); ++i) {
        if (((const uint32_t*)states->data)[i] == XDG_TOPLEVEL_STATE_FULLSCREEN) full = 1u;
    }
    if (full && w->windowed_w == 0u) { w->windowed_w = w->logical_w; w->windowed_h = w->logical_h; }
    if (width > 0 && height > 0) { w->pending_w = (uint32_t)width; w->pending_h = (uint32_t)height; }
    else if (!full && w->windowed_w > 0u) { w->pending_w = w->windowed_w; w->pending_h = w->windowed_h; } /* 0x0 leaves it to us */
    if (!full) w->windowed_w = 0u;
    w->pub->fullscreen = full;
}
static void on_xdg_top_close(void* d, void* top) { (void)top; ((PalWlImpl*)d)->should_close = 1u; }

static void on_surf_enter(void* d, struct wl_surface* s, struct wl_output* o) { (void)d; (void)s; (void)o; }
static void on_surf_leave(void* d, struct wl_surface* s, struct wl_output* o) { (void)d; (void)s; (void)o; }
static void on_surf_scale(void* d, struct wl_surface* s, int32_t factor) {
    (void)s;
    PalWlImpl* w = (PalWlImpl*)d;
    if (factor >= 1 && factor <= 4) { w->dpi_scale = (uint32_t)factor; wl_apply_scale_and_size(w); }
}
static void on_surf_tf(void* d, struct wl_surface* s, uint32_t tf) { (void)d; (void)s; (void)tf; }

static void on_out_geom(void* d, struct wl_output* o, int32_t a, int32_t b, int32_t c, int32_t e,
                        int32_t f, const char* g, const char* h, int32_t i) {
    (void)d; (void)o; (void)a; (void)b; (void)c; (void)e; (void)f; (void)g; (void)h; (void)i;
}
static void on_out_mode(void* d, struct wl_output* o, uint32_t f, int32_t x, int32_t y, int32_t r) { (void)d; (void)o; (void)f; (void)x; (void)y; (void)r; }
static void on_out_done(void* d, struct wl_output* o) { (void)d; (void)o; }
static void on_out_scale(void* d, struct wl_output* o, int32_t factor) {
    (void)o;
    PalWlImpl* w = (PalWlImpl*)d;
    if (w->compositor_ver < 6u && factor >= 1 && factor <= 4) { w->dpi_scale = (uint32_t)factor; wl_apply_scale_and_size(w); }
}

static void wl_update_ptr_xy(PalWlImpl* w, wl_fixed_t sx, wl_fixed_t sy) {
    if (w->pub->pointer_captured) {
        /* Without the relative pointer protocol motion ends at the edge of the window */
        if (!w->rel_ptr) wl_push_delta(w, sx - w->ptr_x, sy - w->ptr_y);
    } else {
        const float sc = (float)(w->dpi_scale > 0u ? w->dpi_scale : 1u);
        w->pub->mouse_x = ((float)sx / 256.0f) * sc;
        w->pub->mouse_y = ((float)sy / 256.0f) * sc;
        wl_push_ev(w, STOLAS_EVENT_POINTER_MOV, 0u, w->pub->mouse_x, w->pub->mouse_y);
    }
    w->ptr_x = sx;
    w->ptr_y = sy;
}
static void on_rel_motion(void* d, void* rp, uint32_t hi, uint32_t lo, wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t raw_dx, wl_fixed_t raw_dy) {
    (void)rp; (void)hi; (void)lo; (void)raw_dx; (void)raw_dy;
    wl_push_delta((PalWlImpl*)d, dx, dy);
}
static void wl_apply_cursor_now(PalWlImpl* w, uint32_t shape) {
    if (!w || !w->pointer || !w->ptr_entered) return;
    if (w->pub->pointer_captured) {
        wl_argument ah[4]; ah[0].u = w->ptr_enter_serial; ah[1].o = NULL; ah[2].i = 0; ah[3].i = 0;
        wl_call(w, w->pointer, WL_POINTER_SET_CURSOR, NULL, 0u, ah);
        w->fn_flush(w->display);
        w->cursor_applied = 1u;
        return;
    }
    static const uint32_t wp_shapes[8] = { 1u, 4u, 9u, 26u, 27u, 16u, 17u, 8u };
    static const char* const xcur_names[8] = {
        "default", "pointer", "xterm", "ew-resize", "ns-resize", "grab", "grabbing", "crosshair"
    };
    const uint32_t s = shape < 8u ? shape : 0u;
    if (w->cshape_dev) {
        wl_argument a[2];
        a[0].u = w->ptr_enter_serial;
        a[1].u = wp_shapes[s];
        wl_call(w, w->cshape_dev, WP_CSHAPE_DEV_SET_SHAPE, NULL, 0u, a);
        w->fn_flush(w->display);
        w->cur_cursor_shape = s;
        w->cursor_applied   = 1u;
        return;
    }
    if (w->cursor_theme && w->cursor_surface && w->fn_ct_get && w->fn_ct_buf) {
        wl_cursor* cur = w->fn_ct_get(w->cursor_theme, xcur_names[s]);
        if (!cur) cur = w->fn_ct_get(w->cursor_theme, "left_ptr");
        if (cur && cur->image_count > 0u && cur->images[0]) {
            wl_cursor_image* img = cur->images[0];
            struct wl_buffer* buf = w->fn_ct_buf(img);
            if (buf) {
                wl_argument aa[3]; aa[0].o = buf; aa[1].i = 0; aa[2].i = 0;
                wl_call(w, w->cursor_surface, WL_SURFACE_ATTACH, NULL, 0u, aa);
                wl_argument ad[4]; ad[0].i = 0; ad[1].i = 0; ad[2].i = (int32_t)img->width; ad[3].i = (int32_t)img->height;
                wl_call(w, w->cursor_surface, WL_SURFACE_DAMAGE, NULL, 0u, ad);
                wl_call(w, w->cursor_surface, WL_SURFACE_COMMIT, NULL, 0u, NULL);
                wl_argument ap[4];
                ap[0].u = w->ptr_enter_serial;
                ap[1].o = w->cursor_surface;
                ap[2].i = (int32_t)img->hotspot_x;
                ap[3].i = (int32_t)img->hotspot_y;
                wl_call(w, w->pointer, WL_POINTER_SET_CURSOR, NULL, 0u, ap);
                w->fn_flush(w->display);
                w->cur_cursor_shape = s;
                w->cursor_applied   = 1u;
            }
        }
    }
}

static void wl_release_capture(PalWlImpl* w) {
    w->pub->pointer_captured = 0u;
    if (w->locked_ptr) wl_call(w, w->locked_ptr, ZWP_LOCKED_PTR_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->rel_ptr)    wl_call(w, w->rel_ptr, ZWP_REL_PTR_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    w->locked_ptr = NULL;
    w->rel_ptr    = NULL;
    wl_apply_cursor_now(w, w->cur_cursor_shape);
}

static void on_ptr_enter(void* d, struct wl_pointer* p, uint32_t s, struct wl_surface* sf, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)sf;
    PalWlImpl* w = (PalWlImpl*)d;
    w->ptr_enter_serial = s;
    w->ptr_entered      = 1u;
    w->ptr_x            = x; /* The distance since it left is not captured motion */
    w->ptr_y            = y;
    w->cursor_applied   = 0u;
    wl_apply_cursor_now(w, w->cur_cursor_shape);
    wl_update_ptr_xy(w, x, y);
}
static void on_ptr_leave(void* d, struct wl_pointer* p, uint32_t s, struct wl_surface* sf) {
    (void)p; (void)s; (void)sf;
    ((PalWlImpl*)d)->ptr_entered = 0u;
}
static void on_ptr_motion(void* d, struct wl_pointer* p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)t; wl_update_ptr_xy((PalWlImpl*)d, x, y);
}
static void on_ptr_button(void* d, struct wl_pointer* p, uint32_t s, uint32_t t, uint32_t button, uint32_t state) {
    (void)p; (void)s; (void)t;
    PalWlImpl* w = (PalWlImpl*)d;
    uint32_t btn = (button == 0x110u) ? STOLAS_MOUSE_LEFT :
                   ((button == 0x112u) ? STOLAS_MOUSE_MIDDLE : ((button == 0x111u) ? STOLAS_MOUSE_RIGHT : 0u));
    if (btn != 0u) {
        wl_push_ev(w, STOLAS_EVENT_POINTER_BTN, state ? btn : (btn | STOLAS_MOUSE_RELEASE_BIT), w->pub->mouse_x, w->pub->mouse_y);
    }
}
static void on_ptr_axis(void* d, struct wl_pointer* p, uint32_t t, uint32_t axis, wl_fixed_t val) {
    (void)p; (void)t;
    PalWlImpl* w = (PalWlImpl*)d;
    const float steps = ((float)val / 256.0f) * 0.1f;
    if (axis == 0u) wl_push_ev(w, STOLAS_EVENT_POINTER_SCROLL, 0u, 0.0f, -steps);
    else if (axis == 1u) wl_push_ev(w, STOLAS_EVENT_POINTER_SCROLL, 0u, steps, 0.0f);
}
static void on_ptr_frame(void* d, struct wl_pointer* p) { (void)d; (void)p; }
static void on_ptr_u32(void* d, struct wl_pointer* p, uint32_t a) { (void)d; (void)p; (void)a; }
static void on_ptr_uu(void* d, struct wl_pointer* p, uint32_t a, uint32_t b) { (void)d; (void)p; (void)a; (void)b; }
static void on_ptr_ui(void* d, struct wl_pointer* p, uint32_t a, int32_t b) { (void)d; (void)p; (void)a; (void)b; }
static void on_ptr_warp(void* d, struct wl_pointer* p, wl_fixed_t x, wl_fixed_t y) { (void)d; (void)p; (void)x; (void)y; }

static void on_kbd_keymap(void* d, struct wl_keyboard* k, uint32_t f, int32_t fd, uint32_t sz) {
    (void)k; xkbcommon_set_keymap(&((PalWlImpl*)d)->xkb, f, fd, sz);
}
static void on_kbd_enter(void* d, struct wl_keyboard* k, uint32_t s, struct wl_surface* sf, wl_array* keys) {
    (void)k; (void)s; (void)sf; (void)keys;
    ((PalWlImpl*)d)->focus_lost = 0u;
}
static void on_kbd_leave(void* d, struct wl_keyboard* k, uint32_t s, struct wl_surface* sf) {
    (void)k; (void)s; (void)sf;
    PalWlImpl* w = (PalWlImpl*)d; w->mods = 0u; w->pub->key_modifiers = 0u; w->focus_lost = 1u; w->dead_key = 0u;
    if (w->pub->pointer_captured) wl_release_capture(w);
    wl_push_ev(w, STOLAS_EVENT_FOCUS_LOST, 0u, w->pub->mouse_x, w->pub->mouse_y);
}
static void on_kbd_key(void* d, struct wl_keyboard* k, uint32_t s, uint32_t t, uint32_t key, uint32_t state) {
    (void)k; (void)s; (void)t;
    PalWlImpl* w = (PalWlImpl*)d;
    const uint32_t mb = stolas_evdev_mod_bit(key);
    if (mb != 0u) {
        if (state != 0u) w->mods |= mb; else w->mods &= ~mb;
        w->pub->key_modifiers = w->mods;
    }
    const uint32_t mk = stolas_evdev_to_key(key);
    if (mk != STOLAS_KEY_NONE) {
        wl_push_ev(w, state ? STOLAS_EVENT_KEY : STOLAS_EVENT_KEY_UP, mk, w->pub->mouse_x, w->pub->mouse_y);
    }
    if (state != 0u) {
        const uint32_t sym = w->xkb.state ? w->xkb.state_key_get_one_sym(w->xkb.state, key + 8u)
                                          : stolas_evdev_to_ascii(key, w->mods & STOLAS_MOD_SHIFT); /* US legends */
        uint32_t text[2];
        const uint32_t n = stolas_keysym_to_text(sym, w->mods, &w->dead_key, text);
        for (uint32_t i = 0u; i < n; ++i) wl_push_ev(w, STOLAS_EVENT_TEXT_CHAR, text[i], w->pub->mouse_x, w->pub->mouse_y);
    }
}
static void on_kbd_mods(void* d, struct wl_keyboard* k, uint32_t s, uint32_t dep, uint32_t lat, uint32_t loc, uint32_t grp) {
    (void)k; (void)s;
    PalWlImpl* w = (PalWlImpl*)d;
    if (w->xkb.state) w->xkb.state_update_mask(w->xkb.state, dep, lat, loc, 0u, 0u, grp);
    uint32_t m = 0u;
    if (dep & 0x01u) m |= STOLAS_MOD_SHIFT;
    if (dep & 0x04u) m |= STOLAS_MOD_CTRL;
    if (dep & 0x08u) m |= STOLAS_MOD_ALT;
    w->mods = m; w->pub->key_modifiers = m;
}
static void on_kbd_repeat(void* d, struct wl_keyboard* k, int32_t r, int32_t dl) { (void)d; (void)k; (void)r; (void)dl; }

static const wl_pointer_listener   g_ptr_listener  = { on_ptr_enter, on_ptr_leave, on_ptr_motion, on_ptr_button, on_ptr_axis, on_ptr_frame, on_ptr_u32, on_ptr_uu, on_ptr_ui, on_ptr_ui, on_ptr_uu, on_ptr_warp };
static const wl_keyboard_listener  g_kbd_listener  = { on_kbd_keymap, on_kbd_enter, on_kbd_leave, on_kbd_key, on_kbd_mods, on_kbd_repeat };
static const wl_surface_listener   g_surf_listener = { on_surf_enter, on_surf_leave, on_surf_scale, on_surf_tf };
static const wl_output_listener    g_out_listener  = { on_out_geom, on_out_mode, on_out_done, on_out_scale };
static const xdg_wm_base_listener  g_xdg_wm_l      = { on_xdg_ping };
static const xdg_surface_listener  g_xdg_surf_l    = { on_xdg_surf_cfg };
static const xdg_toplevel_listener g_xdg_top_l     = { on_xdg_top_cfg, on_xdg_top_close };
static const zwp_relative_pointer_listener g_rel_ptr_l = { on_rel_motion };

static void on_seat_caps(void* d, struct wl_seat* seat, uint32_t caps) {
    PalWlImpl* w = (PalWlImpl*)d;
    wl_argument a[1]; a[0].o = NULL;
    if ((caps & WL_SEAT_CAP_POINTER) && !w->pointer) {
        w->pointer = (struct wl_pointer*)wl_call(w, seat, WL_SEAT_GET_POINTER, w->iface_pointer, 0u, a);
        if (w->pointer) {
            wl_listen(w, w->pointer, &g_ptr_listener);
            if (w->cshape_mgr && !w->cshape_dev) {
                wl_argument ac[2]; ac[0].o = NULL; ac[1].o = w->pointer;
                w->cshape_dev = wl_call(w, w->cshape_mgr, WP_CSHAPE_MGR_GET_POINTER, &w->iface_cshape_dev, 0u, ac);
            }
        }
    } else if (!(caps & WL_SEAT_CAP_POINTER) && w->pointer) {
        if (w->pub->pointer_captured) wl_release_capture(w);
        if (w->cshape_dev) {
            wl_call(w, w->cshape_dev, WP_CSHAPE_DEV_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
            w->cshape_dev = NULL;
        }
        if (w->seat_ver >= 3u) wl_call(w, w->pointer, WL_POINTER_RELEASE, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
        else w->fn_proxy_destroy((struct wl_proxy*)w->pointer);
        w->pointer = NULL;
    }
    if ((caps & WL_SEAT_CAP_KEYBOARD) && !w->keyboard) {
        w->keyboard = (struct wl_keyboard*)wl_call(w, seat, WL_SEAT_GET_KEYBOARD, w->iface_keyboard, 0u, a);
        if (w->keyboard) wl_listen(w, w->keyboard, &g_kbd_listener);
    } else if (!(caps & WL_SEAT_CAP_KEYBOARD) && w->keyboard) {
        if (w->seat_ver >= 3u) wl_call(w, w->keyboard, WL_KEYBOARD_RELEASE, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
        else w->fn_proxy_destroy((struct wl_proxy*)w->keyboard);
        w->keyboard = NULL;
    }
}
static void on_seat_name(void* d, struct wl_seat* s, const char* name) { (void)d; (void)s; (void)name; }
static const wl_seat_listener g_seat_listener = { on_seat_caps, on_seat_name };

static void* wl_bind_global(PalWlImpl* w, struct wl_registry* reg, uint32_t name, const wl_interface* iface, uint32_t ver) {
    wl_argument a[4];
    a[0].u = name; a[1].s = iface->name; a[2].u = ver; a[3].o = NULL;
    return w->fn_marshal((struct wl_proxy*)reg, WL_REGISTRY_BIND, iface, ver, 0u, a);
}

static void on_reg_global(void* d, struct wl_registry* reg, uint32_t name, const char* iface, uint32_t ver) {
    PalWlImpl* w = (PalWlImpl*)d;
    if (strcmp(iface, "wl_compositor") == 0 && !w->compositor) {
        w->compositor_ver = ver < 6u ? ver : 6u;
        w->compositor = (struct wl_compositor*)wl_bind_global(w, reg, name, w->iface_compositor, w->compositor_ver);
    } else if (strcmp(iface, "xdg_wm_base") == 0 && !w->xdg_wm_base) {
        w->xdg_wm_base = wl_bind_global(w, reg, name, &w->iface_xdg_wm_base, ver < 2u ? ver : 2u);
        if (w->xdg_wm_base) wl_listen(w, w->xdg_wm_base, &g_xdg_wm_l);
    } else if (strcmp(iface, "wl_seat") == 0 && !w->seat) {
        w->seat_ver = ver < 5u ? ver : 5u;
        w->seat = (struct wl_seat*)wl_bind_global(w, reg, name, w->iface_seat, w->seat_ver);
        if (w->seat) wl_listen(w, w->seat, &g_seat_listener);
    } else if (strcmp(iface, "wl_output") == 0 && !w->output) {
        w->output = (struct wl_output*)wl_bind_global(w, reg, name, w->iface_output, ver < 2u ? ver : 2u);
        if (w->output) wl_listen(w, w->output, &g_out_listener);
    } else if (strcmp(iface, "wl_shm") == 0 && !w->shm && w->iface_shm) {
        w->shm = (struct wl_shm*)wl_bind_global(w, reg, name, w->iface_shm, 1u);
    } else if (strcmp(iface, "wp_cursor_shape_manager_v1") == 0 && !w->cshape_mgr) {
        w->cshape_mgr = wl_bind_global(w, reg, name, &w->iface_cshape_mgr, 1u);
    } else if (strcmp(iface, "zwp_relative_pointer_manager_v1") == 0 && !w->rel_mgr) {
        w->rel_mgr = wl_bind_global(w, reg, name, &w->iface_rel_mgr, 1u);
    } else if (strcmp(iface, "zwp_pointer_constraints_v1") == 0 && !w->constraints) {
        w->constraints = wl_bind_global(w, reg, name, &w->iface_constraints, 1u);
    }
}
static void on_reg_remove(void* d, struct wl_registry* r, uint32_t n) { (void)d; (void)r; (void)n; }
static const wl_registry_listener g_reg_listener = { on_reg_global, on_reg_remove };

static void init_xdg_interfaces(PalWlImpl* w) {
    w->types_get_xdg_surface[0] = &w->iface_xdg_surface;
    w->types_get_xdg_surface[1] = w->iface_surface;
    w->types_get_toplevel[0]    = &w->iface_xdg_toplevel;
    w->types_get_cshape_dev[0]  = &w->iface_cshape_dev;
    w->types_get_cshape_dev[1]  = w->iface_pointer;
    w->types_get_rel_ptr[0]     = &w->iface_rel_ptr;
    w->types_get_rel_ptr[1]     = w->iface_pointer;
    w->types_lock_ptr[0]        = &w->iface_locked_ptr;
    w->types_lock_ptr[1]        = w->iface_surface;
    w->types_lock_ptr[2]        = w->iface_pointer;

    w->rel_mgr_reqs[0]     = (wl_message){ "destroy",                  "",       w->types_null };
    w->rel_mgr_reqs[1]     = (wl_message){ "get_relative_pointer",     "no",     w->types_get_rel_ptr };
    w->rel_ptr_reqs[0]     = (wl_message){ "destroy",                  "",       w->types_null };
    w->rel_ptr_evs[0]      = (wl_message){ "relative_motion",          "uuffff", w->types_null };
    w->constraints_reqs[0] = (wl_message){ "destroy",                  "",       w->types_null };
    w->constraints_reqs[1] = (wl_message){ "lock_pointer",             "noo?ou", w->types_lock_ptr };
    w->constraints_reqs[2] = (wl_message){ "confine_pointer",          "noo?ou", w->types_null };
    w->locked_ptr_reqs[0]  = (wl_message){ "destroy",                  "",       w->types_null };
    w->locked_ptr_reqs[1]  = (wl_message){ "set_cursor_position_hint", "ff",     w->types_null };
    w->locked_ptr_reqs[2]  = (wl_message){ "set_region",               "?o",     w->types_null };
    w->locked_ptr_evs[0]   = (wl_message){ "locked",                   "",       w->types_null };
    w->locked_ptr_evs[1]   = (wl_message){ "unlocked",                 "",       w->types_null };
    w->iface_rel_mgr       = (wl_interface){ "zwp_relative_pointer_manager_v1", 1, 2, w->rel_mgr_reqs, 0, NULL };
    w->iface_rel_ptr       = (wl_interface){ "zwp_relative_pointer_v1", 1, 1, w->rel_ptr_reqs, 1, w->rel_ptr_evs };
    w->iface_constraints   = (wl_interface){ "zwp_pointer_constraints_v1", 1, 3, w->constraints_reqs, 0, NULL };
    w->iface_locked_ptr    = (wl_interface){ "zwp_locked_pointer_v1", 1, 3, w->locked_ptr_reqs, 2, w->locked_ptr_evs };

    w->cshape_mgr_reqs[0] = (wl_message){ "destroy",           "",   w->types_null };
    w->cshape_mgr_reqs[1] = (wl_message){ "get_pointer",       "no", w->types_get_cshape_dev };
    w->cshape_mgr_reqs[2] = (wl_message){ "get_tablet_tool_v2","no", w->types_null };
    w->cshape_dev_reqs[0] = (wl_message){ "destroy",           "",   w->types_null };
    w->cshape_dev_reqs[1] = (wl_message){ "set_shape",         "uu", w->types_null };
    w->iface_cshape_mgr   = (wl_interface){ "wp_cursor_shape_manager_v1", 1, 3, w->cshape_mgr_reqs, 0, NULL };
    w->iface_cshape_dev   = (wl_interface){ "wp_cursor_shape_device_v1",  1, 2, w->cshape_dev_reqs, 0, NULL };

    w->xdg_wm_base_reqs[0] = (wl_message){ "destroy",           "",   w->types_null };
    w->xdg_wm_base_reqs[1] = (wl_message){ "create_positioner", "n",  w->types_null };
    w->xdg_wm_base_reqs[2] = (wl_message){ "get_xdg_surface",   "no", w->types_get_xdg_surface };
    w->xdg_wm_base_reqs[3] = (wl_message){ "pong",              "u",  w->types_null };
    w->xdg_wm_base_evs[0]  = (wl_message){ "ping",              "u",  w->types_null };
    w->iface_xdg_wm_base   = (wl_interface){ "xdg_wm_base", 2, 4, w->xdg_wm_base_reqs, 1, w->xdg_wm_base_evs };

    w->xdg_surface_reqs[0] = (wl_message){ "destroy",             "",     w->types_null };
    w->xdg_surface_reqs[1] = (wl_message){ "get_toplevel",        "n",    w->types_get_toplevel };
    w->xdg_surface_reqs[2] = (wl_message){ "get_popup",           "n?oo", w->types_null };
    w->xdg_surface_reqs[3] = (wl_message){ "set_window_geometry", "iiii", w->types_null };
    w->xdg_surface_reqs[4] = (wl_message){ "ack_configure",       "u",    w->types_null };
    w->xdg_surface_evs[0]  = (wl_message){ "configure",           "u",    w->types_null };
    w->iface_xdg_surface   = (wl_interface){ "xdg_surface", 2, 5, w->xdg_surface_reqs, 1, w->xdg_surface_evs };

    w->xdg_toplevel_reqs[0]  = (wl_message){ "destroy",          "",    w->types_null };
    w->xdg_toplevel_reqs[1]  = (wl_message){ "set_parent",       "?o",  w->types_null };
    w->xdg_toplevel_reqs[2]  = (wl_message){ "set_title",        "s",   w->types_null };
    w->xdg_toplevel_reqs[3]  = (wl_message){ "set_app_id",       "s",   w->types_null };
    w->xdg_toplevel_reqs[4]  = (wl_message){ "show_window_menu", "ouii",w->types_null };
    w->xdg_toplevel_reqs[5]  = (wl_message){ "move",             "ou",  w->types_null };
    w->xdg_toplevel_reqs[6]  = (wl_message){ "resize",           "ouu", w->types_null };
    w->xdg_toplevel_reqs[7]  = (wl_message){ "set_max_size",     "ii",  w->types_null };
    w->xdg_toplevel_reqs[8]  = (wl_message){ "set_min_size",     "ii",  w->types_null };
    w->xdg_toplevel_reqs[9]  = (wl_message){ "set_maximized",    "",    w->types_null };
    w->xdg_toplevel_reqs[10] = (wl_message){ "unset_maximized",  "",    w->types_null };
    w->xdg_toplevel_reqs[11] = (wl_message){ "set_fullscreen",   "?o",  w->types_null };
    w->xdg_toplevel_reqs[12] = (wl_message){ "unset_fullscreen", "",    w->types_null };
    w->xdg_toplevel_reqs[13] = (wl_message){ "set_minimized",    "",    w->types_null };
    w->xdg_toplevel_evs[0]   = (wl_message){ "configure",        "iia", w->types_null };
    w->xdg_toplevel_evs[1]   = (wl_message){ "close",            "",    w->types_null };
    w->iface_xdg_toplevel    = (wl_interface){ "xdg_toplevel", 2, 14, w->xdg_toplevel_reqs, 2, w->xdg_toplevel_evs };
}

/* =========================================================================
 * Public API
 * ========================================================================= */
int32_t stolas_wl_open(StolasWaylandWindow* win, uint32_t width, uint32_t height, const char* title) {
    if (!win || width == 0u || height == 0u) return -1;
    memset(win, 0, sizeof(*win));

    void* lib = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return -1;

    PalWlImpl* w = (PalWlImpl*)calloc(1u, sizeof(PalWlImpl));
    if (!w) { dlclose(lib); return -2; }
    w->lib = lib; w->pub = win; w->fd = -1; w->logical_w = width; w->logical_h = height; w->dpi_scale = 1u;

    LOAD_WL_SYM(w->fn_connect,          lib, "wl_display_connect");
    LOAD_WL_SYM(w->fn_disconnect,       lib, "wl_display_disconnect");
    LOAD_WL_SYM(w->fn_get_fd,           lib, "wl_display_get_fd");
    LOAD_WL_SYM(w->fn_roundtrip,        lib, "wl_display_roundtrip");
    LOAD_WL_SYM(w->fn_dispatch_pending, lib, "wl_display_dispatch_pending");
    LOAD_WL_SYM(w->fn_prepare_read,     lib, "wl_display_prepare_read");
    LOAD_WL_SYM(w->fn_read_events,      lib, "wl_display_read_events");
    LOAD_WL_SYM(w->fn_cancel_read,      lib, "wl_display_cancel_read");
    LOAD_WL_SYM(w->fn_flush,            lib, "wl_display_flush");
    LOAD_WL_SYM(w->fn_add_listener,     lib, "wl_proxy_add_listener");
    LOAD_WL_SYM(w->fn_proxy_destroy,    lib, "wl_proxy_destroy");
    LOAD_WL_SYM(w->fn_proxy_get_version,lib, "wl_proxy_get_version");
    LOAD_WL_SYM(w->fn_marshal,          lib, "wl_proxy_marshal_array_flags");

    w->iface_registry   = (const wl_interface*)dlsym(lib, "wl_registry_interface");
    w->iface_compositor = (const wl_interface*)dlsym(lib, "wl_compositor_interface");
    w->iface_surface    = (const wl_interface*)dlsym(lib, "wl_surface_interface");
    w->iface_seat       = (const wl_interface*)dlsym(lib, "wl_seat_interface");
    w->iface_pointer    = (const wl_interface*)dlsym(lib, "wl_pointer_interface");
    w->iface_keyboard   = (const wl_interface*)dlsym(lib, "wl_keyboard_interface");
    w->iface_output     = (const wl_interface*)dlsym(lib, "wl_output_interface");
    w->iface_shm        = (const wl_interface*)dlsym(lib, "wl_shm_interface");
    w->lib_cursor       = dlopen("libwayland-cursor.so.0", RTLD_NOW | RTLD_LOCAL);
    if (w->lib_cursor) {
        LOAD_WL_SYM(w->fn_ct_load,    w->lib_cursor, "wl_cursor_theme_load");
        LOAD_WL_SYM(w->fn_ct_destroy, w->lib_cursor, "wl_cursor_theme_destroy");
        LOAD_WL_SYM(w->fn_ct_get,     w->lib_cursor, "wl_cursor_theme_get_cursor");
        LOAD_WL_SYM(w->fn_ct_buf,     w->lib_cursor, "wl_cursor_image_get_buffer");
    }
    xkbcommon_open(&w->xkb);

    win->impl = w; win->width = width; win->height = height; win->dpi_scale = 1u;
    if (!w->fn_connect || !w->fn_disconnect || !w->fn_get_fd || !w->fn_roundtrip ||
        !w->fn_dispatch_pending || !w->fn_prepare_read || !w->fn_read_events ||
        !w->fn_cancel_read || !w->fn_flush || !w->fn_add_listener ||
        !w->fn_proxy_destroy || !w->fn_proxy_get_version || !w->fn_marshal ||
        !w->iface_registry || !w->iface_compositor || !w->iface_surface ||
        !w->iface_seat || !w->iface_pointer || !w->iface_keyboard || !w->iface_output) {
        stolas_wl_close(win); return -3;
    }

    init_xdg_interfaces(w);
    w->display = w->fn_connect(NULL);
    if (!w->display) { stolas_wl_close(win); return -4; }
    w->fd = (int32_t)w->fn_get_fd(w->display);

    wl_argument a1[1]; a1[0].o = NULL;
    w->registry = (struct wl_registry*)wl_call(w, w->display, WL_DISPLAY_GET_REGISTRY, w->iface_registry, 0u, a1);
    if (!w->registry) { stolas_wl_close(win); return -5; }
    wl_listen(w, w->registry, &g_reg_listener);

    if (w->fn_roundtrip(w->display) < 0 || !w->compositor || !w->xdg_wm_base) { stolas_wl_close(win); return -6; }

    w->surface = (struct wl_surface*)wl_call(w, w->compositor, WL_COMPOSITOR_CREATE_SURFACE, w->iface_surface, 0u, a1);
    if (!w->surface) { stolas_wl_close(win); return -7; }
    wl_listen(w, w->surface, &g_surf_listener);

    wl_argument a2[2]; a2[0].o = NULL; a2[1].o = w->surface;
    w->xdg_surface = wl_call(w, w->xdg_wm_base, XDG_WM_BASE_GET_XDG_SURFACE, &w->iface_xdg_surface, 0u, a2);
    if (!w->xdg_surface) { stolas_wl_close(win); return -8; }
    wl_listen(w, w->xdg_surface, &g_xdg_surf_l);

    w->xdg_toplevel = wl_call(w, w->xdg_surface, XDG_SURFACE_GET_TOPLEVEL, &w->iface_xdg_toplevel, 0u, a1);
    if (!w->xdg_toplevel) { stolas_wl_close(win); return -9; }
    wl_listen(w, w->xdg_toplevel, &g_xdg_top_l);

    wl_argument astr[1];
    astr[0].s = title ? title : "Stolas Window";
    wl_call(w, w->xdg_toplevel, XDG_TOPLEVEL_SET_TITLE, NULL, 0u, astr);
    astr[0].s = "stolas";
    wl_call(w, w->xdg_toplevel, XDG_TOPLEVEL_SET_APP_ID, NULL, 0u, astr);
    wl_call(w, w->surface, WL_SURFACE_COMMIT, NULL, 0u, NULL);

    if (w->fn_roundtrip(w->display) < 0) { stolas_wl_close(win); return -10; }
    if (w->cshape_mgr && w->pointer && !w->cshape_dev) {
        wl_argument ac[2]; ac[0].o = NULL; ac[1].o = w->pointer;
        w->cshape_dev = wl_call(w, w->cshape_mgr, WP_CSHAPE_MGR_GET_POINTER, &w->iface_cshape_dev, 0u, ac);
    }
    if (!w->cshape_dev && w->shm && w->fn_ct_load) {
        w->cursor_theme   = w->fn_ct_load(NULL, 24, w->shm);
        w->cursor_surface = (struct wl_surface*)wl_call(w, w->compositor, WL_COMPOSITOR_CREATE_SURFACE, w->iface_surface, 0u, a1);
    }

    w->resized = 0u; w->ev_count = 0u;
    win->display = w->display;
    win->surface = w->surface;
    return 0;
}

int32_t stolas_wl_fd(const StolasWaylandWindow* win) {
    return (win && win->impl) ? ((const PalWlImpl*)win->impl)->fd : -1;
}

int32_t stolas_wl_prepare_and_poll(
    StolasWaylandWindow* win, int32_t extra_fd, int32_t timeout_ms, uint32_t* out_extra_ready
) {
    if (out_extra_ready) *out_extra_ready = 0u;
    if (!win || !win->impl) return -1;
    PalWlImpl* w = (PalWlImpl*)win->impl;

    while (w->fn_prepare_read(w->display) != 0) {
        if (w->fn_dispatch_pending(w->display) < 0) return -1;
    }
    if (w->fn_flush(w->display) < 0 && errno != EAGAIN) {
        w->fn_cancel_read(w->display);
        return -1;
    }
    if (timeout_ms != 0 && (w->ev_count > 0u || w->resized != 0u || w->should_close != 0u)) {
        w->fn_cancel_read(w->display);
        return 1;
    }

    struct pollfd pfds[2];
    nfds_t nfds = 1;
    pfds[0].fd = (int)w->fd; pfds[0].events = POLLIN; pfds[0].revents = 0;
    if (extra_fd >= 0) {
        pfds[1].fd = (int)extra_fd; pfds[1].events = POLLIN; pfds[1].revents = 0;
        nfds = 2;
    }

    int prc = poll(pfds, nfds, (int)timeout_ms);
    if (prc < 0) {
        w->fn_cancel_read(w->display);
        return (errno == EINTR) ? 0 : -1;
    }
    if (prc > 0 && (pfds[0].revents & (POLLERR | POLLHUP))) {
        w->fn_cancel_read(w->display);
        w->should_close = 1u;
        return -1;
    }
    if (prc > 0 && (pfds[0].revents & POLLIN)) {
        if (w->fn_read_events(w->display) < 0) return -1;
        if (w->fn_dispatch_pending(w->display) < 0) return -1;
    } else {
        w->fn_cancel_read(w->display);
    }
    if (out_extra_ready && prc > 0 && extra_fd >= 0 && (pfds[1].revents & POLLIN)) {
        *out_extra_ready = 1u;
    }
    return (int32_t)prc;
}

uint32_t stolas_wl_drain_events(
    StolasWaylandWindow* win, StolasInputEvent* out_events, uint32_t max_events,
    uint32_t* out_resized, uint32_t* out_closed
) {
    if (out_resized) *out_resized = 0u;
    if (out_closed)  *out_closed  = 0u;
    if (!win || !win->impl) return 0u;
    PalWlImpl* w = (PalWlImpl*)win->impl;

    (void)stolas_wl_prepare_and_poll(win, -1, 0, NULL);

    uint32_t count = w->ev_count > max_events ? max_events : w->ev_count;
    if (out_events && count > 0u) memcpy(out_events, w->ev_queue, (size_t)count * sizeof(StolasInputEvent));
    w->ev_count = 0u;
    if (out_resized) *out_resized = w->resized;
    w->resized = 0u;
    if (out_closed)  *out_closed  = w->should_close;
    return count;
}

void stolas_wl_set_cursor(StolasWaylandWindow* win, uint32_t cursor_shape) {
    if (!win || !win->impl) return;
    PalWlImpl* w = (PalWlImpl*)win->impl;
    const uint32_t s = cursor_shape < 8u ? cursor_shape : 0u;
    if (s == w->cur_cursor_shape && w->cursor_applied) return;
    w->cur_cursor_shape = s;
    wl_apply_cursor_now(w, s);
}

int32_t stolas_wayland_set_pointer_capture(StolasWaylandWindow* win, int32_t captured) {
    if (!win || !win->impl) return STOLAS_ERR_INVALID;
    if ((captured != 0) == (win->pointer_captured != 0u)) return STOLAS_OK;
    PalWlImpl* w = (PalWlImpl*)win->impl;
    if (!captured) {
        wl_release_capture(w);
        return STOLAS_OK;
    }
    if (!w->pointer || w->focus_lost) return STOLAS_ERR_IO;

    win->pointer_captured = 1u;
    if (w->rel_mgr) {
        wl_argument ar[2]; ar[0].o = NULL; ar[1].o = w->pointer;
        w->rel_ptr = wl_call(w, w->rel_mgr, ZWP_REL_MGR_GET_POINTER, &w->iface_rel_ptr, 0u, ar);
        if (w->rel_ptr) wl_listen(w, w->rel_ptr, &g_rel_ptr_l);
    }
    if (w->rel_ptr && w->constraints) { /* A locked pointer only reports relative motion */
        wl_argument al[5]; al[0].o = NULL; al[1].o = w->surface; al[2].o = w->pointer; al[3].o = NULL; al[4].u = ZWP_LIFETIME_PERSISTENT;
        w->locked_ptr = wl_call(w, w->constraints, ZWP_CONSTRAINTS_LOCK_POINTER, &w->iface_locked_ptr, 0u, al);
    }
    wl_apply_cursor_now(w, w->cur_cursor_shape);
    return STOLAS_OK;
}

void stolas_wayland_set_fullscreen(StolasWaylandWindow* win, int32_t fullscreen) {
    if (!win || !win->impl || (fullscreen != 0) == (win->fullscreen != 0u)) return;
    PalWlImpl* w = (PalWlImpl*)win->impl;
    win->fullscreen = fullscreen ? 1u : 0u;
    wl_argument a[1]; a[0].o = NULL; /* On the output that the compositor chooses */
    wl_call(w, w->xdg_toplevel, fullscreen ? XDG_TOPLEVEL_SET_FULLSCREEN : XDG_TOPLEVEL_UNSET_FULLSCREEN, NULL, 0u, a);
}

void stolas_wl_close(StolasWaylandWindow* win) {
    if (!win || !win->impl) return;
    PalWlImpl* w = (PalWlImpl*)win->impl;
    if (win->pointer_captured) wl_release_capture(w);
    if (w->constraints)  wl_call(w, w->constraints, ZWP_CONSTRAINTS_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->rel_mgr)      wl_call(w, w->rel_mgr, ZWP_REL_MGR_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->cshape_dev)   wl_call(w, w->cshape_dev, WP_CSHAPE_DEV_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->cshape_mgr)   wl_call(w, w->cshape_mgr, WP_CSHAPE_MGR_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->cursor_theme && w->fn_ct_destroy) w->fn_ct_destroy(w->cursor_theme);
    if (w->cursor_surface) wl_call(w, w->cursor_surface, WL_SURFACE_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->xdg_toplevel) wl_call(w, w->xdg_toplevel, XDG_TOPLEVEL_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->xdg_surface)  wl_call(w, w->xdg_surface,  XDG_SURFACE_DESTROY,  NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->xdg_wm_base)  wl_call(w, w->xdg_wm_base,  XDG_WM_BASE_DESTROY,  NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->pointer) {
        if (w->seat_ver >= 3u) wl_call(w, w->pointer, WL_POINTER_RELEASE, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
        else w->fn_proxy_destroy((struct wl_proxy*)w->pointer);
    }
    if (w->keyboard) {
        if (w->seat_ver >= 3u) wl_call(w, w->keyboard, WL_KEYBOARD_RELEASE, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
        else w->fn_proxy_destroy((struct wl_proxy*)w->keyboard);
    }
    if (w->surface)    wl_call(w, w->surface, WL_SURFACE_DESTROY, NULL, WL_MARSHAL_FLAG_DESTROY, NULL);
    if (w->seat)       w->fn_proxy_destroy((struct wl_proxy*)w->seat);
    if (w->output)     w->fn_proxy_destroy((struct wl_proxy*)w->output);
    if (w->compositor) w->fn_proxy_destroy((struct wl_proxy*)w->compositor);
    if (w->shm)        w->fn_proxy_destroy((struct wl_proxy*)w->shm);
    if (w->registry)   w->fn_proxy_destroy((struct wl_proxy*)w->registry);
    if (w->display && w->fn_disconnect) w->fn_disconnect(w->display);
    xkbcommon_close(&w->xkb);
    if (w->lib_cursor) dlclose(w->lib_cursor);
    if (w->lib) dlclose(w->lib);
    free(w);
    memset(win, 0, sizeof(*win));
}

#else

typedef int stolas_wayland_nonempty_tu;

#endif /* __linux__ */
