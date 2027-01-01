#if defined(__linux__)

#if !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include "stolas_xcb.h"
#include "stolas_keys.h"
#include "stolas_pointer.h"
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>

typedef xcb_connection_t*        (*PFN_xcb_connect)(const char*, int*);
typedef int                      (*PFN_xcb_connection_has_error)(xcb_connection_t*);
typedef int                      (*PFN_xcb_get_file_descriptor)(xcb_connection_t*);
typedef const void*              (*PFN_xcb_get_setup)(xcb_connection_t*);
typedef xcb_screen_iterator_t    (*PFN_xcb_setup_roots_iterator)(const void*);
typedef uint32_t                 (*PFN_xcb_generate_id)(xcb_connection_t*);
typedef xcb_void_cookie_t        (*PFN_xcb_create_window)(xcb_connection_t*, uint8_t, uint32_t, uint32_t, int16_t, int16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint32_t, uint32_t, const void*);
typedef xcb_void_cookie_t        (*PFN_xcb_map_window)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t        (*PFN_xcb_change_property)(xcb_connection_t*, uint8_t, uint32_t, uint32_t, uint32_t, uint8_t, uint32_t, const void*);
typedef xcb_intern_atom_cookie_t (*PFN_xcb_intern_atom)(xcb_connection_t*, uint8_t, uint16_t, const char*);
typedef xcb_intern_atom_reply_t* (*PFN_xcb_intern_atom_reply)(xcb_connection_t*, xcb_intern_atom_cookie_t, void**);
typedef xcb_void_cookie_t        (*PFN_xcb_open_font)(xcb_connection_t*, uint32_t, uint16_t, const char*);
typedef xcb_void_cookie_t        (*PFN_xcb_close_font)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t        (*PFN_xcb_create_glyph_cursor)(xcb_connection_t*, uint32_t, uint32_t, uint32_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t);
typedef xcb_void_cookie_t        (*PFN_xcb_change_window_attributes)(xcb_connection_t*, uint32_t, uint32_t, const void*);
typedef xcb_void_cookie_t        (*PFN_xcb_free_cursor)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t        (*PFN_xcb_free_pixmap)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t        (*PFN_xcb_free_gc)(xcb_connection_t*, uint32_t);
typedef xcb_void_cookie_t        (*PFN_xcb_create_pixmap)(xcb_connection_t*, uint8_t, uint32_t, uint32_t, uint16_t, uint16_t);
typedef xcb_void_cookie_t        (*PFN_xcb_create_gc)(xcb_connection_t*, uint32_t, uint32_t, uint32_t, const void*);
typedef xcb_void_cookie_t        (*PFN_xcb_poly_fill_rectangle)(xcb_connection_t*, uint32_t, uint32_t, uint32_t, const void*);
typedef xcb_void_cookie_t        (*PFN_xcb_create_cursor)(xcb_connection_t*, uint32_t, uint32_t, uint32_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t, uint16_t);
typedef const uint8_t*           (*PFN_xcb_get_extension_data)(xcb_connection_t*, xcb_extension_t*);

/* As in xcbext.h */
struct xcb_extension_t {
    const char* name;
    int32_t     global_id;
};
struct xcb_protocol_request_t {
    size_t           count;
    xcb_extension_t* ext;
    uint8_t          opcode;
    uint8_t          isvoid;
};

typedef struct xcb_query_pointer_reply_t {
    uint8_t  response_type;
    uint8_t  same_screen;
    uint16_t sequence;
    uint32_t length;
    uint32_t root;
    uint32_t child;
    int16_t  root_x;
    int16_t  root_y;
    int16_t  win_x;
    int16_t  win_y;
} xcb_query_pointer_reply_t;

#define XCB_CURSOR_HIDDEN     8u
#define XI_SELECT_EVENTS      46u
#define XI_QUERY_VERSION      47u
#define XI_RAW_MOTION         17u
#define XI_ALL_MASTER_DEVICES 1u
#define XKB_USE_EXTENSION     0u
#define XKB_SELECT_EVENTS     1u
#define XKB_GET_MAP           8u
#define XKB_PER_CLIENT_FLAGS  21u
#define XKB_USE_CORE_KBD      0x0100u
#define XKB_TYPES_AND_SYMS    3u
#define XKB_PCF_DETECTABLE_REPEAT 1u

/* StolasXcbCapture.raw_holds */
#define XCB_RAW_POSITIONS 0u
#define XCB_RAW_MOTION    1u
#define XCB_RAW_UNKNOWN   2u /* Taken for motion */

#define LOAD_XCB_SYM(dst, lib, name) \
    do { void* _sym = dlsym((lib), (name)); memcpy(&(dst), &_sym, sizeof(dst)); } while (0)

static uint32_t xcb_state_to_mods(uint16_t state) {
    uint32_t m = 0u;
    if (state & 0x0001u) m |= STOLAS_MOD_SHIFT;
    if (state & 0x0004u) m |= STOLAS_MOD_CTRL;
    if (state & 0x0008u) m |= STOLAS_MOD_ALT;
    return m;
}

/* The content of a new pixmap is undefined, so it is cleared before it becomes the cursor mask. */
static uint32_t xcb_create_hidden_cursor(StolasXcbWindow* w, PFN_xcb_generate_id fn_gen_id) {
    PFN_xcb_create_pixmap       fn_pixmap = NULL;
    PFN_xcb_create_gc           fn_gc = NULL;
    PFN_xcb_poly_fill_rectangle fn_fill = NULL;
    PFN_xcb_create_cursor       fn_cursor = NULL;
    PFN_xcb_free_gc             fn_free_gc = NULL;
    PFN_xcb_free_pixmap         fn_free_pixmap = NULL;
    LOAD_XCB_SYM(fn_pixmap,      w->lib, "xcb_create_pixmap");
    LOAD_XCB_SYM(fn_gc,          w->lib, "xcb_create_gc");
    LOAD_XCB_SYM(fn_fill,        w->lib, "xcb_poly_fill_rectangle");
    LOAD_XCB_SYM(fn_cursor,      w->lib, "xcb_create_cursor");
    LOAD_XCB_SYM(fn_free_gc,     w->lib, "xcb_free_gc");
    LOAD_XCB_SYM(fn_free_pixmap, w->lib, "xcb_free_pixmap");

    static const uint16_t rect[4] = { 0u, 0u, 1u, 1u };
    const uint32_t pixmap = fn_gen_id(w->conn);
    const uint32_t gc     = fn_gen_id(w->conn);
    const uint32_t cursor = fn_gen_id(w->conn);
    fn_pixmap(w->conn, 1u /* DEPTH */, pixmap, w->root, 1u, 1u);
    fn_gc(w->conn, gc, pixmap, 0u, NULL); /* The default foreground is 0 */
    fn_fill(w->conn, pixmap, gc, 1u, rect);
    fn_cursor(w->conn, cursor, pixmap, pixmap, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    fn_free_gc(w->conn, gc);
    fn_free_pixmap(w->conn, pixmap);
    return cursor;
}

static xcb_extension_t g_xinput = { "XInputExtension", 0 };
static xcb_extension_t g_xkb    = { "XKEYBOARD", 0 };

/* What the server answers about an extension, or NULL if it does not have it. */
static const uint8_t* xcb_find_ext(StolasXcbWindow* w, xcb_extension_t* ext) {
    PFN_xcb_get_extension_data fn_ext_data = NULL;
    LOAD_XCB_SYM(fn_ext_data, w->lib, "xcb_get_extension_data");
    const uint8_t* reply = fn_ext_data(w->conn, ext);
    return (reply && reply[8] /* present */) ? reply : NULL;
}

/* Built by hand because some distributions package libxcb-xinput and libxcb-xkb apart from libxcb. libxcb fills in the first
 * word and keeps the two vectors in front of ours for itself. */
static uint32_t xcb_ext_request(
    StolasXcbWindow* w, xcb_extension_t* ext, uint8_t opcode, uint32_t* words, size_t size, uint8_t isvoid
) {
    const xcb_protocol_request_t req = { 1u, ext, opcode, isvoid };
    struct iovec vec[3];
    vec[2].iov_base = words;
    vec[2].iov_len  = size;
    return w->capture.send_request(w->conn, 0, &vec[2], &req);
}

static void* xcb_ext_ask(StolasXcbWindow* w, xcb_extension_t* ext, uint8_t opcode, uint32_t* words, size_t size) {
    return w->wait_for_reply(w->conn, xcb_ext_request(w, ext, opcode, words, size, 0u), NULL);
}

/* The opcode of XInput, or 0 below version 2.1, where a grab hides raw motion from everyone. */
static uint32_t xi_find_raw_motion(StolasXcbWindow* w) {
    const uint8_t* ext = xcb_find_ext(w, &g_xinput);
    if (!ext) return 0u;
    uint32_t version[2] = { 0u, 2u | (1u << 16) };
    uint16_t* reply = (uint16_t*)xcb_ext_ask(w, &g_xinput, XI_QUERY_VERSION, version, sizeof(version));
    const int found = reply && ((uint32_t)reply[4] << 8 | reply[5]) >= 0x0201u;
    free(reply);
    return found ? ext[9] /* major_opcode */ : 0u;
}

static void xi_select_raw_motion(StolasXcbWindow* w, uint32_t on) {
    uint32_t select[5] = { 0u, w->root, 1u /* masks */, XI_ALL_MASTER_DEVICES | (1u << 16) /* words */, on << XI_RAW_MOTION };
    (void)xcb_ext_request(w, &g_xinput, XI_SELECT_EVENTS, select, sizeof(select), 1u);
}

/* =========================================================================
 * Keyboard Layout
 * ========================================================================= */

/* From here on the state of a key event has the layout in bits 13 and 14, and the server reports when the map changes. */
static void xkb_init(StolasXcbWindow* w) {
    const uint8_t* ext = xcb_find_ext(w, &g_xkb);
    if (!ext) return;
    uint32_t version[2] = { 0u, 1u };
    uint8_t* reply = (uint8_t*)xcb_ext_ask(w, &g_xkb, XKB_USE_EXTENSION, version, sizeof(version));
    if (reply && reply[1] /* supported */) {
        uint32_t select[4] = {
            0u, XKB_USE_CORE_KBD | (3u << 16) /* NEW_KEYBOARD | MAP */, 1u << 16 /* all of NEW_KEYBOARD */,
            XKB_TYPES_AND_SYMS | (XKB_TYPES_AND_SYMS << 16)
        };
        (void)xcb_ext_request(w, &g_xkb, XKB_SELECT_EVENTS, select, sizeof(select), 1u);
        uint32_t flags[7] = {
            0u, XKB_USE_CORE_KBD, XKB_PCF_DETECTABLE_REPEAT, XKB_PCF_DETECTABLE_REPEAT, 0u, 0u, 0u
        };
        free(xcb_ext_ask(w, &g_xkb, XKB_PER_CLIENT_FLAGS, flags, sizeof(flags)));
        w->keyboard.xkb_event = ext[10] /* first_event */;
        w->keyboard.stale     = 1u;
    }
    free(reply);
}

/* The reply to XkbGetMap for the layout of the user, or NULL without XKEYBOARD. */
static const uint8_t* xkb_current_map(StolasXcbWindow* w) {
    StolasXcbKeyboard* kb = &w->keyboard;
    if (kb->stale) {
        uint32_t get_map[7] = { 0u, XKB_USE_CORE_KBD | (XKB_TYPES_AND_SYMS << 16) };
        free(kb->map);
        kb->map   = (uint8_t*)xcb_ext_ask(w, &g_xkb, XKB_GET_MAP, get_map, sizeof(get_map));
        kb->stale = 0u;
    }
    return kb->map;
}

/* A key type takes 8 bytes, 8 for each entry and in some 4 more for the modifiers that the entry preserves. */
static const uint8_t* xkb_skip_types(const uint8_t* type, uint32_t count) {
    for (; count > 0u; --count) type += 8u + type[5] /* entries */ * (type[6] /* with preserve */ ? 12u : 8u);
    return type;
}

/* The keysym of a key for the layout and the modifiers in the state of its event, or 0. */
static uint32_t xkb_find_keysym(const uint8_t* map, uint32_t keycode, uint32_t state) {
    const uint8_t* types = map + 40;
    const uint8_t* key   = xkb_skip_types(types, map[15] /* nTypes */);
    const uint32_t first = map[17] /* firstKeySym */;
    if (keycode < first || keycode >= first + map[20] /* nKeySyms */) return 0u;
    for (uint32_t i = first; i < keycode; ++i) key += 8u + 4u * ((const uint16_t*)key)[3] /* keysyms */;
    const uint32_t layouts = key[4] & 0x0Fu;
    if (layouts == 0u) return 0u;
    const uint32_t layout = ((state >> 13) & 3u) % layouts;
    const uint8_t* type   = xkb_skip_types(types, key[layout]);
    uint32_t level = 0u;
    for (uint32_t i = 0u; i < type[5]; ++i) {
        const uint8_t* entry = type + 8u + 8u * i;
        if (entry[0] /* active */ && entry[1] == (state & type[0])) level = entry[2];
    }
    return ((const uint32_t*)key)[2u + layout * key[5] /* levels */ + level];
}

int32_t stolas_xcb_window_create(StolasXcbWindow* w, uint32_t width, uint32_t height, const char* title) {
    memset(w, 0, sizeof(*w));
    w->fd = -1;
    w->lib = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!w->lib) w->lib = dlopen("libxcb.so", RTLD_NOW | RTLD_LOCAL);
    if (!w->lib) return -1;

    PFN_xcb_connect              fn_connect = NULL;
    PFN_xcb_connection_has_error fn_has_err = NULL;
    PFN_xcb_get_file_descriptor  fn_get_fd  = NULL;
    PFN_xcb_get_setup            fn_setup   = NULL;
    PFN_xcb_setup_roots_iterator fn_roots   = NULL;
    PFN_xcb_generate_id          fn_gen_id  = NULL;
    PFN_xcb_create_window        fn_create  = NULL;
    PFN_xcb_map_window           fn_map     = NULL;
    PFN_xcb_change_property      fn_prop    = NULL;
    PFN_xcb_intern_atom          fn_intern  = NULL;
    PFN_xcb_intern_atom_reply    fn_ireply  = NULL;

    LOAD_XCB_SYM(fn_connect,        w->lib, "xcb_connect");
    LOAD_XCB_SYM(fn_has_err,        w->lib, "xcb_connection_has_error");
    LOAD_XCB_SYM(fn_get_fd,         w->lib, "xcb_get_file_descriptor");
    LOAD_XCB_SYM(fn_setup,          w->lib, "xcb_get_setup");
    LOAD_XCB_SYM(fn_roots,          w->lib, "xcb_setup_roots_iterator");
    LOAD_XCB_SYM(fn_gen_id,         w->lib, "xcb_generate_id");
    LOAD_XCB_SYM(fn_create,         w->lib, "xcb_create_window");
    LOAD_XCB_SYM(fn_map,            w->lib, "xcb_map_window");
    LOAD_XCB_SYM(fn_prop,           w->lib, "xcb_change_property");
    LOAD_XCB_SYM(fn_intern,         w->lib, "xcb_intern_atom");
    LOAD_XCB_SYM(fn_ireply,         w->lib, "xcb_intern_atom_reply");
    LOAD_XCB_SYM(w->disconnect,     w->lib, "xcb_disconnect");
    LOAD_XCB_SYM(w->flush,          w->lib, "xcb_flush");
    LOAD_XCB_SYM(w->poll_for_event, w->lib, "xcb_poll_for_event");
    LOAD_XCB_SYM(w->wait_for_reply, w->lib, "xcb_wait_for_reply");
    LOAD_XCB_SYM(w->send_event,     w->lib, "xcb_send_event");
    LOAD_XCB_SYM(w->get_property,   w->lib, "xcb_get_property");
    LOAD_XCB_SYM(w->capture.grab_pointer,   w->lib, "xcb_grab_pointer");
    LOAD_XCB_SYM(w->capture.ungrab_pointer, w->lib, "xcb_ungrab_pointer");
    LOAD_XCB_SYM(w->capture.query_pointer,  w->lib, "xcb_query_pointer");
    LOAD_XCB_SYM(w->capture.warp_pointer,   w->lib, "xcb_warp_pointer");
    LOAD_XCB_SYM(w->capture.send_request,   w->lib, "xcb_send_request");

    if (!fn_connect || !fn_has_err || !fn_get_fd || !fn_setup || !fn_roots || !fn_gen_id ||
        !fn_create || !fn_map || !fn_prop || !fn_intern || !fn_ireply ||
        !w->disconnect || !w->flush || !w->poll_for_event || !w->wait_for_reply || !w->send_event || !w->get_property ||
        !w->capture.grab_pointer || !w->capture.ungrab_pointer || !w->capture.query_pointer ||
        !w->capture.warp_pointer || !w->capture.send_request) {
        dlclose(w->lib);
        w->lib = NULL;
        return -2;
    }

    int screen_idx = 0;
    w->conn = fn_connect(NULL, &screen_idx);
    if (!w->conn || fn_has_err(w->conn)) {
        if (w->conn) w->disconnect(w->conn);
        dlclose(w->lib);
        memset(w, 0, sizeof(*w));
        w->fd = -1;
        return -3;
    }

    xcb_screen_iterator_t iter = fn_roots(fn_setup(w->conn));
    xcb_screen_t* scr = iter.data;
    if (!scr) {
        w->disconnect(w->conn);
        dlclose(w->lib);
        memset(w, 0, sizeof(*w));
        w->fd = -1;
        return -4;
    }

    w->root = scr->root;
    w->capture.screen[0] = scr->width_in_pixels;
    w->capture.screen[1] = scr->height_in_pixels;
    w->win = fn_gen_id(w->conn);
    const uint32_t event_mask = 0x00008000u /* EXPOSE */ | 0x00000004u /* BTN_PRESS */ |
                                0x00000008u /* BTN_REL */ | 0x00000040u /* PTR_MOTION */ |
                                0x00000001u /* KEY_PRESS */ | 0x00000002u /* KEY_RELEASE */ |
                                0x00020000u /* STRUCTURE */ | 0x00200000u /* FOCUS_CHANGE */ |
                                0x00400000u /* PROPERTY_CHANGE */;
    const uint32_t vals[2] = { scr->black_pixel, event_mask };
    fn_create(w->conn, 0u /* COPY_FROM_PARENT */, w->win, scr->root,
              0, 0, (uint16_t)width, (uint16_t)height, 0u,
              1u /* INPUT_OUTPUT */, scr->root_visual,
              0x00000002u /* BACK_PIXEL */ | 0x00000800u /* EVENT_MASK */, vals);

    fn_prop(w->conn, 0u /* REPLACE */, w->win, 39u /* WM_NAME */, 31u /* STRING */,
            8u, (uint32_t)strlen(title), title);

    xcb_intern_atom_cookie_t c_proto = fn_intern(w->conn, 1u, 12u, "WM_PROTOCOLS");
    xcb_intern_atom_cookie_t c_del   = fn_intern(w->conn, 0u, 16u, "WM_DELETE_WINDOW");
    xcb_intern_atom_cookie_t c_state = fn_intern(w->conn, 0u, 13u, "_NET_WM_STATE");
    xcb_intern_atom_cookie_t c_full  = fn_intern(w->conn, 0u, 24u, "_NET_WM_STATE_FULLSCREEN");
    xcb_intern_atom_reply_t* r_proto = fn_ireply(w->conn, c_proto, NULL);
    xcb_intern_atom_reply_t* r_del   = fn_ireply(w->conn, c_del, NULL);
    xcb_intern_atom_reply_t* r_state = fn_ireply(w->conn, c_state, NULL);
    xcb_intern_atom_reply_t* r_full  = fn_ireply(w->conn, c_full, NULL);
    if (r_proto && r_del) {
        w->atom_wm_delete = r_del->atom;
        fn_prop(w->conn, 0u, w->win, r_proto->atom, 4u /* ATOM */, 32u, 1u, &r_del->atom);
    }
    if (r_state && r_full) {
        w->atom_wm_state   = r_state->atom;
        w->atom_fullscreen = r_full->atom;
    }
    free(r_proto);
    free(r_del);
    free(r_state);
    free(r_full);

    fn_map(w->conn, w->win);

    /* Load standard X11 glyph cursors so window never inherits terminal I-beam */
    PFN_xcb_open_font fn_open_font = NULL;
    PFN_xcb_close_font fn_close_font = NULL;
    PFN_xcb_create_glyph_cursor fn_mk_cur = NULL;
    LOAD_XCB_SYM(fn_open_font,       w->lib, "xcb_open_font");
    LOAD_XCB_SYM(fn_close_font,      w->lib, "xcb_close_font");
    LOAD_XCB_SYM(fn_mk_cur,          w->lib, "xcb_create_glyph_cursor");
    LOAD_XCB_SYM(w->fn_change_attrs, w->lib, "xcb_change_window_attributes");
    LOAD_XCB_SYM(w->fn_free_cursor,  w->lib, "xcb_free_cursor");
    if (fn_open_font && fn_close_font && fn_mk_cur && w->fn_change_attrs) {
        static const uint16_t x11_glyphs[8] = { 68u, 60u, 152u, 108u, 116u, 52u, 52u, 34u };
        uint32_t font_id = fn_gen_id(w->conn);
        fn_open_font(w->conn, font_id, 6u, "cursor");
        for (uint32_t i = 0u; i < 8u; ++i) {
            uint32_t cid = fn_gen_id(w->conn);
            fn_mk_cur(w->conn, cid, font_id, font_id, x11_glyphs[i], (uint16_t)(x11_glyphs[i] + 1u),
                      0u, 0u, 0u, 65535u, 65535u, 65535u);
            w->cursors[i] = cid;
        }
        fn_close_font(w->conn, font_id);
        w->cur_cursor_shape = 99u;
        stolas_xcb_set_cursor(w, STOLAS_CURSOR_DEFAULT);
    }
    w->cursors[XCB_CURSOR_HIDDEN] = xcb_create_hidden_cursor(w, fn_gen_id);
    w->capture.xi_opcode = xi_find_raw_motion(w);
    xkb_init(w);

    w->flush(w->conn);
    w->fd     = (int32_t)fn_get_fd(w->conn);
    w->width  = width;
    w->height = height;
    return 0;
}

void stolas_xcb_set_cursor(StolasXcbWindow* w, uint32_t cursor_shape) {
    if (!w || !w->conn || !w->fn_change_attrs) return;
    const uint32_t s = cursor_shape < 8u ? cursor_shape : 0u;
    if (s == w->cur_cursor_shape || w->cursors[s] == 0u) return;
    PFN_xcb_change_window_attributes fn_attr = NULL;
    memcpy(&fn_attr, &w->fn_change_attrs, sizeof(fn_attr));
    uint32_t cid = w->cursors[s];
    fn_attr(w->conn, w->win, 0x00004000u /* CW_CURSOR */, &cid);
    w->flush(w->conn);
    w->cur_cursor_shape = s;
}

/* =========================================================================
 * Pointer Capture & Fullscreen
 * ========================================================================= */

/* The middle of what the screen shows of the window. The server would move a warp to a point off screen. */
static int32_t xcb_visible_middle(int32_t origin, int32_t size, int32_t screen) {
    const int32_t lo = origin < 0 ? -origin : 0;
    const int32_t hi = origin + size > screen ? screen - origin : size;
    return (lo + hi) / 2;
}

/* Leaves the pointer room on every side until the next drain. */
static void xcb_center_pointer(StolasXcbWindow* w) {
    StolasXcbCapture* c = &w->capture;
    c->warp_to[0] = xcb_visible_middle(c->origin[0], (int32_t)w->width, c->screen[0]);
    c->warp_to[1] = xcb_visible_middle(c->origin[1], (int32_t)w->height, c->screen[1]);
    if (c->last[0] == c->origin[0] + c->warp_to[0] && c->last[1] == c->origin[1] + c->warp_to[1]) return;
    c->warp_seq = c->warp_pointer(w->conn, 0u, w->win, 0, 0, 0u, 0u, (int16_t)c->warp_to[0], (int16_t)c->warp_to[1]).sequence;
    c->warping  = 1u;
}

/* The warp comes first because Xwayland only honors it while the cursor is hidden. */
static void xcb_release_pointer(StolasXcbWindow* w) {
    StolasXcbCapture* c = &w->capture;
    c->switch_seq = c->warp_pointer(w->conn, 0u, w->win, 0, 0, 0u, 0u, (int16_t)w->mouse_x, (int16_t)w->mouse_y).sequence;
    c->switching  = 1u;
    c->warping    = 0u;
    c->ungrab_pointer(w->conn, 0u /* CURRENT_TIME */);
    if (c->xi_opcode) xi_select_raw_motion(w, 0u);
    w->flush(w->conn);
    w->pointer_captured = 0u;
}

int32_t stolas_xcb_set_pointer_capture(StolasXcbWindow* w, int32_t captured) {
    if (!w || !w->conn) return STOLAS_ERR_INVALID;
    if ((captured != 0) == (w->pointer_captured != 0u)) return STOLAS_OK;
    if (!captured) {
        xcb_release_pointer(w);
        return STOLAS_OK;
    }
    if (w->focus_lost) return STOLAS_ERR_IO;

    StolasXcbCapture* c = &w->capture;
    const uint32_t grab = c->grab_pointer(
        w->conn, 0u, w->win, 0x004Cu /* BTN_PRESS | BTN_REL | PTR_MOTION */, 1u, 1u /* ASYNC */,
        w->win, w->cursors[XCB_CURSOR_HIDDEN], 0u /* CURRENT_TIME */
    ).sequence;
    const uint32_t query = c->query_pointer(w->conn, w->win).sequence;
    uint8_t* granted = (uint8_t*)w->wait_for_reply(w->conn, grab, NULL);
    xcb_query_pointer_reply_t* at = (xcb_query_pointer_reply_t*)w->wait_for_reply(w->conn, query, NULL);
    const int ok = granted && granted[1] == 0u /* status */ && at;
    if (ok) {
        c->last[0]    = at->root_x;
        c->last[1]    = at->root_y;
        c->origin[0]  = at->root_x - at->win_x;
        c->origin[1]  = at->root_y - at->win_y;
        c->raw[0]     = 0.0f;
        c->raw[1]     = 0.0f;
        c->raw_holds  = XCB_RAW_UNKNOWN;
        c->switch_seq = query;
        c->switching  = 1u;
        w->mouse_x    = (float)at->win_x;
        w->mouse_y    = (float)at->win_y;
        w->pointer_captured = 1u;
        if (c->xi_opcode) xi_select_raw_motion(w, 1u);
        xcb_center_pointer(w);
        w->flush(w->conn);
    }
    free(granted);
    free(at);
    return ok ? STOLAS_OK : STOLAS_ERR_IO;
}

/* 1 for an event that the server sent before it handled the last capture or release. */
static int xcb_from_before_switch(StolasXcbCapture* c, uint32_t seq) {
    if (c->switching && (int32_t)(seq - c->switch_seq) >= 0) c->switching = 0u;
    return c->switching != 0u;
}

/* Returns 0 for positions that the pointer had while captured: nobody saw it there. */
static int xcb_update_mouse(StolasXcbWindow* w, const xcb_generic_event_t* ev) {
    const xcb_pointer_event_t* pe = (const xcb_pointer_event_t*)ev;
    w->key_modifiers = xcb_state_to_mods(pe->state);
    if (w->pointer_captured || xcb_from_before_switch(&w->capture, ev->full_sequence)) return 0;
    w->mouse_x = (float)pe->event_x;
    w->mouse_y = (float)pe->event_y;
    return 1;
}

/* Adds an XI_RawMotion event: a bit mask of axes, then one 32.32 fixed point value for each. */
static void xcb_add_raw_motion(StolasXcbCapture* c, const xcb_generic_event_t* ev) {
    const uint32_t* axes  = (const uint32_t*)(ev + 1);
    const uint32_t* value = axes + (ev->pad[4] >> 16) /* words in the mask */;
    for (uint32_t i = 0u; i < 2u; ++i) {
        if ((axes[0] & (1u << i)) == 0u) continue;
        c->raw[i] += (float)(int32_t)value[0] + (float)value[1] * 0x1p-32f;
        value += 2;
    }
}

/* Whether raw motion explains a pointer that moved to pos: 2 if it leads there, 1 if an edge stopped it on the way. That is
 * the edge of the screen once another client asked for the pointer: the server refuses the grab, but ends our confinement. */
static uint32_t xcb_match_raw(float raw, float moved, int32_t pos, int32_t origin, int32_t size, int32_t screen) {
    const float rest = raw - moved;
    if (rest > -1.0f && rest < 1.0f) return 2u; /* The position has no fraction */
    if (rest > 0.0f) return (pos == origin + size - 1 || pos == screen - 1) ? 1u : 0u;
    return (pos == origin || pos == 0) ? 1u : 0u;
}

/* The distance between positions ends at the edge of the window and loses a fraction with every warp. Raw motion does
 * not, but tablets, virtual machines and XTEST can put a position in it, so it has to explain where the pointer went.
 * In a corner any position would, and what the last event outside of one carried decides. */
static uint32_t xcb_push_captured_motion(
    StolasXcbWindow* w, const xcb_generic_event_t* ev, StolasInputEvent* out_events, uint32_t count, uint32_t capacity
) {
    StolasXcbCapture* c = &w->capture;
    const xcb_pointer_event_t* pe = (const xcb_pointer_event_t*)ev;
    const int32_t pos[2]  = { pe->root_x, pe->root_y };
    const int32_t in[2]   = { pe->event_x, pe->event_y };
    const int32_t size[2] = { (int32_t)w->width, (int32_t)w->height };
    float    moved[2];
    uint32_t match[2];
    for (uint32_t i = 0u; i < 2u; ++i) {
        moved[i]     = (float)(pos[i] - c->last[i]);
        c->last[i]   = pos[i];
        c->origin[i] = pos[i] - in[i];
        match[i]     = xcb_match_raw(c->raw[i], moved[i], pos[i], c->origin[i], size[i], c->screen[i]);
    }
    /* Our own warp. Motion from before it still counts from the old position, and motion can come back to the middle. */
    if (c->warping && (int32_t)(ev->full_sequence - c->warp_seq) >= 0 && in[0] == c->warp_to[0] && in[1] == c->warp_to[1]) {
        c->warping = 0u;
        return count;
    }
    const float* delta = moved;
    if (c->raw[0] != 0.0f || c->raw[1] != 0.0f) {
        if (match[0] != 1u || match[1] != 1u) c->raw_holds = (match[0] && match[1]) ? XCB_RAW_MOTION : XCB_RAW_POSITIONS;
        if (c->raw_holds != XCB_RAW_POSITIONS) delta = c->raw;
    } else if (c->raw_holds == XCB_RAW_MOTION) {
        return count; /* No mouse did this: the server keeps the pointer in a window that moves, or a client warped it */
    }
    count = stolas_push_delta(out_events, count, capacity, delta[0], delta[1]);
    c->raw[0] = 0.0f;
    c->raw[1] = 0.0f;
    return count;
}

void stolas_xcb_set_fullscreen(StolasXcbWindow* w, int32_t fullscreen) {
    if (!w || !w->conn || (fullscreen != 0) == (w->fullscreen != 0u)) return;
    w->fullscreen = fullscreen ? 1u : 0u;
    const xcb_client_message_event_t request = {
        33u, 32u, 0u, w->win, w->atom_wm_state, { w->fullscreen /* ADD or REMOVE */, w->atom_fullscreen, 0u, 1u /* APPLICATION */, 0u }
    };
    w->send_event(w->conn, 0u, w->root, 0x00180000u /* SUBSTRUCTURE_NOTIFY | SUBSTRUCTURE_REDIRECT */, (const char*)&request);
    w->flush(w->conn);
}

/* The window manager can enter or leave fullscreen on its own. */
static void xcb_read_fullscreen(StolasXcbWindow* w) {
    const uint32_t query = w->get_property(w->conn, 0u, w->win, w->atom_wm_state, 4u /* ATOM */, 0u, 32u).sequence;
    uint32_t* reply = (uint32_t*)w->wait_for_reply(w->conn, query, NULL);
    w->fullscreen = 0u;
    for (uint32_t i = 0u; reply && i < reply[4] /* value_len */; ++i) {
        if (reply[8u + i] == w->atom_fullscreen) w->fullscreen = 1u;
    }
    free(reply);
}

uint32_t stolas_xcb_drain_events(
    StolasXcbWindow*  w,
    StolasInputEvent* out_events,
    uint32_t           max_events,
    uint32_t*          out_resized,
    uint32_t*          out_closed
) {
    if (out_resized) *out_resized = 0u;
    if (out_closed)  *out_closed  = 0u;
    if (!w || !w->conn || !w->poll_for_event) return 0u;

    uint32_t ev_count = 0u;
    xcb_generic_event_t* ev;
    while ((ev = w->poll_for_event(w->conn)) != NULL) {
        const uint8_t kind = ev->response_type & 0x7Fu;
        if (kind == 33u /* CLIENT_MESSAGE */) {
            const xcb_client_message_event_t* cm = (const xcb_client_message_event_t*)ev;
            if (cm->data32[0] == w->atom_wm_delete && out_closed) *out_closed = 1u;
        } else if (kind == 22u /* CONFIGURE_NOTIFY */) {
            const xcb_configure_notify_event_t* cn = (const xcb_configure_notify_event_t*)ev;
            if (cn->width > 0u && cn->height > 0u && (cn->width != w->width || cn->height != w->height)) {
                w->width  = cn->width;
                w->height = cn->height;
                if (out_resized) *out_resized = 1u;
                if (out_events && ev_count < max_events) {
                    out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_RESIZE, 0u, (float)w->width, (float)w->height };
                }
            }
        } else if (kind == 12u /* EXPOSE */) {
            if (out_events && ev_count < max_events) {
                out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_RESIZE, 0u, (float)w->width, (float)w->height };
            }
        } else if (kind == 9u /* FOCUS_IN */) {
            w->focus_lost = 0u;
        } else if (kind == 10u /* FOCUS_OUT */) {
            w->key_modifiers     = 0u;
            w->focus_lost        = 1u;
            w->keyboard.dead_key = 0u;
            if (w->pointer_captured) xcb_release_pointer(w);
            if (out_events && ev_count < max_events) {
                out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_FOCUS_LOST, 0u, w->mouse_x, w->mouse_y };
            }
        } else if (kind == 28u /* PROPERTY_NOTIFY */) {
            if (ev->pad[1] /* atom */ == w->atom_wm_state) xcb_read_fullscreen(w);
        } else if (kind == 35u /* GENERIC */) {
            if (w->pointer_captured && ev->pad0 == w->capture.xi_opcode && (ev->pad[1] & 0xFFFFu) == XI_RAW_MOTION &&
                !xcb_from_before_switch(&w->capture, ev->full_sequence)) {
                xcb_add_raw_motion(&w->capture, ev);
            }
        } else if (kind == 6u /* MOTION_NOTIFY */) {
            if (xcb_update_mouse(w, ev)) {
                if (out_events && ev_count < max_events) {
                    out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_MOV, 0u, w->mouse_x, w->mouse_y };
                }
            } else if (w->pointer_captured && !xcb_from_before_switch(&w->capture, ev->full_sequence)) {
                ev_count = xcb_push_captured_motion(w, ev, out_events, ev_count, out_events ? max_events : 0u);
            }
        } else if (kind == 4u /* BUTTON_PRESS */) {
            const xcb_pointer_event_t* pe = (const xcb_pointer_event_t*)ev;
            (void)xcb_update_mouse(w, ev);
            if (out_events && ev_count < max_events) {
                if (pe->detail >= 1u && pe->detail <= 3u) {
                    out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_BTN, pe->detail, w->mouse_x, w->mouse_y };
                } else if (pe->detail == 4u || pe->detail == 5u) {
                    const float dy = (pe->detail == 4u) ? 1.0f : -1.0f;
                    out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_SCROLL, 0u, 0.0f, dy };
                } else if (pe->detail == 6u || pe->detail == 7u) {
                    const float dx = (pe->detail == 6u) ? -1.0f : 1.0f;
                    out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_SCROLL, 0u, dx, 0.0f };
                }
            }
        } else if (kind == 5u /* BUTTON_RELEASE */) {
            const xcb_pointer_event_t* pe = (const xcb_pointer_event_t*)ev;
            (void)xcb_update_mouse(w, ev);
            if (out_events && ev_count < max_events && pe->detail >= 1u && pe->detail <= 3u) {
                out_events[ev_count++] = (StolasInputEvent){
                    STOLAS_EVENT_POINTER_BTN, (uint32_t)pe->detail | STOLAS_MOUSE_RELEASE_BIT, w->mouse_x, w->mouse_y
                };
            }
        } else if (kind == 2u /* KEY_PRESS */ || kind == 3u /* KEY_RELEASE */) {
            const xcb_pointer_event_t* ke = (const xcb_pointer_event_t*)ev;
            const uint32_t evdev = (ke->detail >= 8u) ? (uint32_t)(ke->detail - 8u) : 0u;
            uint32_t mods = xcb_state_to_mods(ke->state);
            const uint32_t mbit = stolas_evdev_mod_bit(evdev);
            if (kind == 2u) mods |= mbit;
            else mods &= ~mbit;
            w->key_modifiers = mods;

            const uint32_t mkey = stolas_evdev_to_key(evdev);
            if (out_events && mkey != STOLAS_KEY_NONE && ev_count < max_events) {
                const uint32_t ek = (kind == 2u) ? STOLAS_EVENT_KEY : STOLAS_EVENT_KEY_UP;
                out_events[ev_count++] = (StolasInputEvent){ ek, mkey, w->mouse_x, w->mouse_y };
            }
            if (kind == 2u) {
                const uint8_t* map = xkb_current_map(w);
                const uint32_t sym = map ? xkb_find_keysym(map, ke->detail, ke->state)
                                         : stolas_evdev_to_ascii(evdev, mods & STOLAS_MOD_SHIFT); /* US legends */
                uint32_t text[2];
                const uint32_t n = stolas_keysym_to_text(sym, mods, &w->keyboard.dead_key, text);
                for (uint32_t i = 0u; i < n && out_events && ev_count < max_events; ++i) {
                    out_events[ev_count++] = (StolasInputEvent){ STOLAS_EVENT_TEXT_CHAR, text[i], w->mouse_x, w->mouse_y };
                }
            }
        } else if (w->keyboard.xkb_event != 0u && kind == w->keyboard.xkb_event) {
            w->keyboard.stale = 1u;
        }
        free(ev);
    }
    if (w->pointer_captured && !w->capture.warping) {
        xcb_center_pointer(w);
        w->flush(w->conn);
    }
    return ev_count;
}

void stolas_xcb_window_destroy(StolasXcbWindow* w) {
    if (w->pointer_captured) {
        xcb_release_pointer(w);
        /* The server ignores what it has not read of a connection that is gone, so this waits until it has */
        free(w->wait_for_reply(w->conn, w->capture.query_pointer(w->conn, w->win).sequence, NULL));
    }
    if (w->conn && w->fn_free_cursor) {
        PFN_xcb_free_cursor fn_fc = NULL;
        memcpy(&fn_fc, &w->fn_free_cursor, sizeof(fn_fc));
        for (uint32_t i = 0u; i < 9u; ++i) {
            if (w->cursors[i]) fn_fc(w->conn, w->cursors[i]);
        }
    }
    if (w->conn && w->disconnect) w->disconnect(w->conn);
    if (w->lib) dlclose(w->lib);
    free(w->keyboard.map);
    memset(w, 0, sizeof(*w));
    w->fd = -1;
}

#else

typedef int stolas_xcb_nonempty_tu;

#endif /* __linux__ */
