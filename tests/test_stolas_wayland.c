/*
 * Pointer capture, fullscreen and text of the Wayland backend without a compositor. The functions below stand in for
 * libwayland-client and record the requests, and the tests call the listeners with what a compositor sends.
 */
#include "stolas_wayland.c"

#include <stdio.h>

typedef struct Proxy {
    const char* iface;
    const void* listener;
} Proxy;

static Proxy       g_proxies[32];
static uint32_t    g_proxy_count;
static char        g_requests[256]; /* "interface.opcode " for each one since the last check */
static wl_argument g_args[5];       /* Of the last lock_pointer or set_cursor */

static void* make_proxy(const char* iface) {
    Proxy* made = &g_proxies[g_proxy_count++];
    *made = (Proxy){ iface, NULL };
    return made;
}

static struct wl_proxy* fake_marshal(
    struct wl_proxy* proxy, uint32_t op, const wl_interface* iface, uint32_t version, uint32_t flags, wl_argument* args
) {
    const char* name = ((const Proxy*)proxy)->iface;
    const size_t used = strlen(g_requests);
    (void)version; (void)flags;
    (void)snprintf(g_requests + used, sizeof(g_requests) - used, "%s.%u ", name, op);
    if (strcmp(name, "zwp_pointer_constraints_v1") == 0 && op == 1u) memcpy(g_args, args, 5u * sizeof(wl_argument));
    if (strcmp(name, "wl_pointer") == 0 && op == 0u) memcpy(g_args, args, 4u * sizeof(wl_argument));
    return iface ? (struct wl_proxy*)make_proxy(iface->name) : NULL;
}

static int fake_add_listener(struct wl_proxy* proxy, void (**listener)(void), void* data) {
    (void)data;
    memcpy(&((Proxy*)proxy)->listener, &listener, sizeof(listener));
    return 0;
}

static uint32_t fake_version(struct wl_proxy* proxy) { (void)proxy; return 1u; }
static void     fake_destroy(struct wl_proxy* proxy) { (void)proxy; }
static int      fake_display_op(struct wl_display* display) { (void)display; return 0; }
static void     fake_cancel_read(struct wl_display* display) { (void)display; }

static int requested(const char* want) {
    const int same = strcmp(g_requests, want) == 0;
    if (!same) fprintf(stderr, "requests: %s\nexpected: %s\n", g_requests, want);
    g_requests[0] = '\0';
    return same;
}

static uint32_t drain(StolasWaylandWindow* win, StolasInputEvent* got) {
    return stolas_wl_drain_events(win, got, 8u, NULL, NULL);
}

/* A focused window of 640x360 at scale 2, with the pointer at (100, 50) in it. */
static PalWlImpl* open_window(StolasWaylandWindow* win, int has_relative, int has_constraints) {
    static const wl_interface surface  = { "wl_surface",  6, 0, NULL, 0, NULL };
    static const wl_interface pointer  = { "wl_pointer",  5, 0, NULL, 0, NULL };
    static const wl_interface keyboard = { "wl_keyboard", 5, 0, NULL, 0, NULL };
    StolasInputEvent got[8];
    PalWlImpl* w = (PalWlImpl*)calloc(1u, sizeof(PalWlImpl));
    if (!w) abort();
    *win = (StolasWaylandWindow){ .impl = w, .width = 1280u, .height = 720u, .dpi_scale = 2u };
    g_proxy_count = 0u;

    w->pub = win; w->fd = -1; w->logical_w = 640u; w->logical_h = 360u; w->dpi_scale = 2u; w->configured = 1u; w->seat_ver = 5u;
    w->fn_marshal = fake_marshal; w->fn_add_listener = fake_add_listener; w->fn_proxy_get_version = fake_version;
    w->fn_proxy_destroy = fake_destroy; w->fn_flush = fake_display_op; w->fn_prepare_read = fake_display_op;
    w->fn_dispatch_pending = fake_display_op; w->fn_cancel_read = fake_cancel_read;
    w->iface_surface = &surface; w->iface_pointer = &pointer; w->iface_keyboard = &keyboard;
    init_xdg_interfaces(w);
    w->registry     = (struct wl_registry*)make_proxy("wl_registry");
    w->surface      = (struct wl_surface*)make_proxy("wl_surface");
    w->seat         = (struct wl_seat*)make_proxy("wl_seat");
    w->xdg_surface  = make_proxy("xdg_surface");
    w->xdg_toplevel = make_proxy("xdg_toplevel");
    on_reg_global(w, w->registry, 1u, "wp_cursor_shape_manager_v1", 1u);
    if (has_relative)    on_reg_global(w, w->registry, 2u, "zwp_relative_pointer_manager_v1", 1u);
    if (has_constraints) on_reg_global(w, w->registry, 3u, "zwp_pointer_constraints_v1", 1u);
    on_seat_caps(w, w->seat, WL_SEAT_CAP_POINTER | WL_SEAT_CAP_KEYBOARD);
    on_ptr_enter(w, w->pointer, 7u, w->surface, 100 * 256, 50 * 256);
    (void)drain(win, got);
    g_requests[0] = '\0';
    return w;
}

/* Every test returns the number of the first check that fails. */
static int test_locked_pointer(void) {
    StolasWaylandWindow win;
    StolasInputEvent got[8];
    PalWlImpl* w = open_window(&win, 1, 1);
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_OK || !win.pointer_captured) return 1;
    if (!requested("zwp_relative_pointer_manager_v1.1 zwp_pointer_constraints_v1.1 wl_pointer.0 ")) return 2;
    if (g_args[0].u != 7u || g_args[1].o != NULL) return 3; /* set_cursor without a surface */
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_OK || !requested("")) return 4;

    const zwp_relative_pointer_listener* rel = (const zwp_relative_pointer_listener*)((const Proxy*)w->rel_ptr)->listener;
    rel->relative_motion(w, w->rel_ptr, 0u, 0u, 1000 * 256, -128, 0, 0);
    rel->relative_motion(w, w->rel_ptr, 0u, 0u, 64, 0, 0, 0);
    on_ptr_motion(w, w->pointer, 0u, 0, 0); /* A compositor that did not lock it sends both */
    on_ptr_button(w, w->pointer, 0u, 0u, 0x110u, 1u);
    if (drain(&win, got) != 2u) return 5;
    if (got[0].kind != STOLAS_EVENT_POINTER_DELTA || got[0].x != 2000.5f || got[0].y != -1.0f) return 6;
    if (got[1].kind != STOLAS_EVENT_POINTER_BTN || got[1].x != 200.0f || got[1].y != 100.0f) return 7;

    stolas_wl_set_cursor(&win, STOLAS_CURSOR_CROSSHAIR);
    if (!requested("wl_pointer.0 ") || g_args[1].o != NULL) return 8; /* It stays hidden */
    on_kbd_leave(w, w->keyboard, 0u, w->surface);
    if (win.pointer_captured || drain(&win, got) != 1u || got[0].kind != STOLAS_EVENT_FOCUS_LOST) return 9;
    if (!requested("zwp_locked_pointer_v1.0 zwp_relative_pointer_v1.0 wp_cursor_shape_device_v1.1 ")) return 10;
    if (w->cur_cursor_shape != STOLAS_CURSOR_CROSSHAIR) return 11;
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_ERR_IO || !requested("")) return 12;
    on_kbd_enter(w, w->keyboard, 0u, w->surface, NULL);
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_OK) return 13;
    if (g_args[0].u != 7u) return 14;

    on_seat_caps(w, w->seat, WL_SEAT_CAP_KEYBOARD); /* The mouse is gone */
    if (win.pointer_captured || w->rel_ptr || w->locked_ptr) return 15;
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_ERR_IO) return 16;
    on_seat_caps(w, w->seat, WL_SEAT_CAP_POINTER | WL_SEAT_CAP_KEYBOARD);
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_OK) return 17;
    stolas_wl_close(&win);
    return 0;
}

static int test_lock_arguments(void) {
    StolasWaylandWindow win;
    PalWlImpl* w = open_window(&win, 1, 1);
    on_ptr_leave(w, w->pointer, 8u, w->surface); /* No set_cursor until the pointer comes back */
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_OK) return 1;
    if (!requested("zwp_relative_pointer_manager_v1.1 zwp_pointer_constraints_v1.1 ")) return 2;
    if (g_args[1].o != w->surface || g_args[2].o != w->pointer || g_args[3].o != NULL) return 3;
    if (g_args[4].u != ZWP_LIFETIME_PERSISTENT) return 4;
    on_ptr_enter(w, w->pointer, 9u, w->surface, 0, 0);
    if (!requested("wl_pointer.0 ") || g_args[0].u != 9u || g_args[1].o != NULL) return 5;
    stolas_wl_set_cursor(&win, STOLAS_CURSOR_DEFAULT); /* As hosts do every frame */
    if (!requested("")) return 6;
    stolas_wl_close(&win);
    if (strncmp(g_requests, "zwp_locked_pointer_v1.0 zwp_relative_pointer_v1.0 ", 50u) != 0) return 7;
    return strstr(g_requests, "zwp_pointer_constraints_v1.0 zwp_relative_pointer_manager_v1.0 ") == NULL ? 8 : 0;
}

/* Without relative motion a lock would leave the host without any motion at all. */
static int test_compositor_without_relative_motion(void) {
    StolasWaylandWindow win;
    StolasInputEvent got[8];
    PalWlImpl* w = open_window(&win, 0, 1);
    if (stolas_wayland_set_pointer_capture(&win, 1) != STOLAS_OK || !requested("wl_pointer.0 ")) return 1;
    on_ptr_motion(w, w->pointer, 0u, 110 * 256, 50 * 256);
    on_ptr_leave(w, w->pointer, 8u, w->surface);
    on_ptr_enter(w, w->pointer, 9u, w->surface, 600 * 256, 0);
    on_ptr_motion(w, w->pointer, 0u, 601 * 256, 2 * 256);
    if (drain(&win, got) != 1u || got[0].kind != STOLAS_EVENT_POINTER_DELTA) return 2;
    if (got[0].x != 22.0f || got[0].y != 4.0f || win.mouse_x != 200.0f || win.mouse_y != 100.0f) return 3;
    if (stolas_wayland_set_pointer_capture(&win, 0) != STOLAS_OK || win.pointer_captured) return 4;
    on_ptr_motion(w, w->pointer, 0u, 602 * 256, 2 * 256);
    if (drain(&win, got) != 1u || got[0].kind != STOLAS_EVENT_POINTER_MOV || got[0].x != 1204.0f) return 5;
    stolas_wl_close(&win);
    return 0;
}

static int test_fullscreen(void) {
    uint32_t full_state[2] = { 4u /* ACTIVATED */, XDG_TOPLEVEL_STATE_FULLSCREEN };
    wl_array full = { sizeof(full_state), sizeof(full_state), full_state };
    wl_array windowed = { 0u, 0u, NULL };
    StolasWaylandWindow win;
    StolasInputEvent got[8];
    PalWlImpl* w = open_window(&win, 0, 0);
    stolas_wayland_set_fullscreen(&win, 1);
    stolas_wayland_set_fullscreen(&win, 1);
    if (!requested("xdg_toplevel.11 ")) return 1;
    on_xdg_top_cfg(w, w->xdg_toplevel, 1920, 1080, &full);
    on_xdg_surf_cfg(w, w->xdg_surface, 1u);
    if (!win.fullscreen || drain(&win, got) != 1u || got[0].kind != STOLAS_EVENT_RESIZE || got[0].x != 3840.0f) return 2;

    /* A shortcut of the compositor ends it, and the size is up to the window */
    on_xdg_top_cfg(w, w->xdg_toplevel, 0, 0, &windowed);
    on_xdg_surf_cfg(w, w->xdg_surface, 2u);
    if (win.fullscreen || drain(&win, got) != 1u || got[0].x != 1280.0f || got[0].y != 720.0f) return 3;
    g_requests[0] = '\0';
    stolas_wayland_set_fullscreen(&win, 1);
    stolas_wayland_set_fullscreen(&win, 0); /* Before the compositor answers */
    if (!requested("xdg_toplevel.11 xdg_toplevel.12 ")) return 4;
    stolas_wl_close(&win);
    return 0;
}

/* Four keys of a Spanish keyboard, as in the text that a compositor sends. */
static const char g_keymap[] =
    "xkb_keymap {\n"
    "xkb_keycodes { <AE02> = 11; <AC01> = 38; <AC10> = 47; <AC11> = 48; };\n"
    "xkb_types { type \"FOUR_LEVEL_ALPHABETIC\" {\n"
    "    modifiers = Shift + Lock + Mod5;\n"
    "    map[Shift] = Level2; map[Lock] = Level2; map[Mod5] = Level3; map[Shift + Mod5] = Level4;\n"
    "}; };\n"
    "xkb_compat { };\n"
    "xkb_symbols {\n"
    "    key.type = \"FOUR_LEVEL_ALPHABETIC\";\n"
    "    key <AE02> { [ 2, quotedbl, at, oneeighth ] };\n"
    "    key <AC01> { [ a, A, ae, AE ] };\n"
    "    key <AC10> { [ ntilde, Ntilde, asciitilde, dead_doubleacute ] };\n"
    "    key <AC11> { [ dead_acute, dead_diaeresis, braceleft, dead_caron ] };\n"
    "};\n"
    "};\n";

/* Presses an evdev key with these modifiers of XKB held. Returns the text that comes out, or 0. */
static uint32_t type_key(StolasWaylandWindow* win, uint32_t key, uint32_t mods) {
    StolasInputEvent got[8];
    PalWlImpl* w = (PalWlImpl*)win->impl;
    uint32_t text = 0u;
    on_kbd_mods(w, w->keyboard, 0u, mods, 0u, 0u, 0u);
    on_kbd_key(w, w->keyboard, 0u, 0u, key, 1u);
    on_kbd_key(w, w->keyboard, 0u, 0u, key, 0u);
    const uint32_t n = drain(win, got);
    for (uint32_t i = 0u; i < n; ++i) {
        if (got[i].kind == STOLAS_EVENT_TEXT_CHAR) text = text << 8 | got[i].code;
    }
    return text;
}

static int test_text(void) {
    enum { KEY_2 = 3, KEY_A = 30, KEY_N_TILDE = 39, KEY_ACUTE = 40, SHIFT = 1, LOCK = 2, CTRL = 4, ALT_GR = 128 };
    StolasWaylandWindow win;
    PalWlImpl* w = open_window(&win, 0, 0);
    if (type_key(&win, KEY_N_TILDE, 0u) != ';' || type_key(&win, KEY_A, SHIFT) != 'A') return 1; /* US legends */

    xkbcommon_open(&w->xkb);
    if (!w->xkb.context) {
        puts("SKIP STOLAS_WAYLAND keymap | libxkbcommon.so.0 not found");
        stolas_wl_close(&win);
        return 0;
    }
    FILE* file = tmpfile();
    if (!file || fwrite(g_keymap, sizeof(g_keymap), 1u, file) != 1u || fflush(file) != 0) return 2;
    on_kbd_keymap(w, w->keyboard, 1u, dup(fileno(file)), sizeof(g_keymap));
    (void)fclose(file);
    if (!w->xkb.state) return 3;

    if (type_key(&win, KEY_N_TILDE, 0u) != 0xF1u || type_key(&win, KEY_N_TILDE, SHIFT) != 0xD1u) return 4;
    if (type_key(&win, KEY_N_TILDE, LOCK) != 0xD1u || type_key(&win, KEY_2, ALT_GR) != '@') return 5;
    if (type_key(&win, KEY_N_TILDE, CTRL) != 0u) return 6;
    if (type_key(&win, KEY_ACUTE, 0u) != 0u || type_key(&win, KEY_A, 0u) != 0xE1u) return 7;
    if (type_key(&win, KEY_ACUTE, 0u) != 0u || type_key(&win, KEY_A, SHIFT) != 0xC1u) return 8;
    if (type_key(&win, KEY_ACUTE, SHIFT) != 0u || type_key(&win, KEY_N_TILDE, 0u) != 0xA8F1u) return 9;
    if (type_key(&win, KEY_ACUTE, 0u) != 0u) return 10;
    on_kbd_leave(w, w->keyboard, 0u, w->surface); /* The accent does not wait in another window */
    if (type_key(&win, KEY_A, 0u) != 'a') return 11;
    stolas_wl_close(&win);
    return 0;
}

int main(void) {
    static const struct { const char* name; int (*run)(void); } tests[] = {
        { "locked pointer", test_locked_pointer },
        { "lock arguments", test_lock_arguments },
        { "compositor without relative motion", test_compositor_without_relative_motion },
        { "fullscreen", test_fullscreen },
        { "text", test_text },
    };
    int fails = 0;
    for (size_t i = 0u; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        const int check = tests[i].run();
        if (check != 0) { fprintf(stderr, "FAIL: Wayland %s, check %d\n", tests[i].name, check); ++fails; }
    }
    if (fails != 0) return 1;
    puts("PASS STOLAS_WAYLAND | locked pointer+fallback+focus loss+fullscreen+text OK");
    return 0;
}
