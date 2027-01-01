/*
 * Pointer capture, fullscreen and text of the X11 backend on a real server. A second connection plays the mouse and the
 * keyboard through XTEST, the other clients and the window manager. It takes the pointer and the focus, so the display is an
 * argument and never the one of the desktop by accident: verify_pal.py starts an Xvfb of 1280x800 for it.
 */
#include "stolas_xcb.c"

#include <stdio.h>
#include <time.h>

typedef struct Seen {
    float    dx, dy;
    uint32_t buttons, focus_lost, resizes;
    uint32_t text; /* The last codepoints, one in each byte */
} Seen;

static StolasXcbWindow        w;
static xcb_connection_t*      g_peer;
static PFN_xcb_send_request   g_send;
static PFN_xcb_wait_for_reply g_reply;
static PFN_xcb_poll_for_event g_poll;
static const char*            g_mode;
static int                    g_fails;

#define CHECK(cond) \
    do { if (!(cond)) { fprintf(stderr, "FAIL: X11 %s, line %d: %s\n", g_mode, __LINE__, #cond); ++g_fails; } } while (0)

/* =========================================================================
 * Requests by their protocol encoding; the first word holds the byte that some of them keep there
 * ========================================================================= */
static uint32_t x_send(xcb_connection_t* conn, xcb_extension_t* ext, uint8_t opcode, uint32_t* words, size_t size, uint8_t isvoid) {
    const xcb_protocol_request_t req = { 1u, ext, opcode, isvoid };
    struct iovec vec[3];
    vec[2].iov_base = words;
    vec[2].iov_len  = size;
    return g_send(conn, 0, &vec[2], &req);
}
#define PEER(ext, opcode, ...) \
    ((void)x_send(g_peer, (ext), (opcode), (uint32_t[]){ __VA_ARGS__ }, sizeof((uint32_t[]){ __VA_ARGS__ }), 1u))
#define ASK(conn, ext, opcode, ...) \
    ((uint8_t*)g_reply((conn), x_send((conn), (ext), (opcode), (uint32_t[]){ __VA_ARGS__ }, sizeof((uint32_t[]){ __VA_ARGS__ }), 0u), NULL))

static xcb_extension_t g_xtest  = { "XTEST", 0 };
static xcb_extension_t g_xfixes = { "XFIXES", 0 };

static void move_mouse(uint32_t relative, int32_t x, int32_t y) {
    PEER(&g_xtest, 2u, 0u, 6u | relative << 8, 0u, w.root, 0u, 0u, (uint16_t)x | (uint32_t)(uint16_t)y << 16, 0u, 0u);
}
static void push(int32_t dx, int32_t dy) { move_mouse(1u, dx, dy); }
static void set_focus(uint32_t window)   { PEER(NULL, 42u, 0u, window, 0u); }
static void place_window(int32_t x, int32_t y) { PEER(NULL, 12u, 0u, w.win, 3u /* X | Y */, (uint32_t)x, (uint32_t)y); }

/* Any request with a reply: the server has handled what this connection sent before. */
static void sync_with(xcb_connection_t* conn) { free(ASK(conn, NULL, 43u, 0u)); }

/* The server is done with both connections before each drain, and a drain can cause new events. */
static Seen settle(void) {
    Seen seen = { 0.0f, 0.0f, 0u, 0u, 0u, 0u };
    for (int round = 0; round < 4; ++round) {
        StolasInputEvent ev[64];
        sync_with(g_peer);
        sync_with(w.conn);
        const uint32_t n = stolas_xcb_drain_events(&w, ev, 64u, NULL, NULL);
        for (uint32_t i = 0u; i < n; ++i) {
            if (ev[i].kind == STOLAS_EVENT_POINTER_DELTA) { seen.dx += ev[i].x; seen.dy += ev[i].y; }
            if (ev[i].kind == STOLAS_EVENT_TEXT_CHAR) seen.text = seen.text << 8 | ev[i].code;
            seen.buttons    += ev[i].kind == STOLAS_EVENT_POINTER_BTN;
            seen.focus_lost += ev[i].kind == STOLAS_EVENT_FOCUS_LOST;
            seen.resizes    += ev[i].kind == STOLAS_EVENT_RESIZE;
        }
    }
    return seen;
}

static void expect(const char* what, Seen seen, float dx, float dy) {
    if (seen.dx == dx && seen.dy == dy) return;
    fprintf(stderr, "FAIL: X11 %s, %s: got (%g, %g), expected (%g, %g)\n", g_mode, what, seen.dx, seen.dy, dx, dy);
    ++g_fails;
}

static int pointer_is_free(void) {
    uint8_t* reply = ASK(g_peer, NULL, 26u, 0u, w.root, 0x01010004u /* ASYNC, BTN_PRESS */, 0u, 0u, 0u);
    const int is_free = reply && reply[1] == 0u;
    free(reply);
    if (is_free) PEER(NULL, 27u, 0u, 0u);
    return is_free;
}

static int pointer_at(int32_t x, int32_t y, uint32_t root) {
    int16_t* reply = (int16_t*)ASK(g_peer, NULL, 38u, 0u, root);
    const int same = reply && reply[8] == x && reply[9] == y;
    if (reply && !same) fprintf(stderr, "the pointer is at (%d, %d)\n", reply[8], reply[9]);
    free(reply);
    return same;
}

static int cursor_is_visible(void) {
    uint16_t* reply = (uint16_t*)ASK(g_peer, &g_xfixes, 4u, 0u);
    uint32_t alpha = 0u;
    if (!reply) { fprintf(stderr, "no cursor image\n"); return -1; }
    for (uint32_t i = 0u; i < (uint32_t)reply[6] * reply[7]; ++i) alpha |= ((const uint32_t*)reply)[8u + i] >> 24;
    free(reply);
    return alpha != 0u;
}

static void open_window(int raw) {
    g_mode = raw ? "with raw motion" : "without raw motion";
    CHECK(stolas_xcb_window_create(&w, 640u, 480u, "Stolas X11 test") == 0);
    CHECK(w.capture.xi_opcode != 0u);
    if (!raw) w.capture.xi_opcode = 0u;
    place_window(200, 100);
    set_focus(w.win);
    (void)settle();
}

/* =========================================================================
 * Tests
 * ========================================================================= */
static void push_past_edges(int raw) {
    Seen total = { 0.0f, 0.0f, 0u, 0u, 0u, 0u };
    for (int i = 0; i < 100; ++i) {
        push(10, -3);
        const Seen step = settle();
        total.dx += step.dx;
        total.dy += step.dy;
    }
    expect("1,000 px to the right in steps", total, 1000.0f, -300.0f);
    if (!raw) return; /* Positions end at the edge, half a window away */
    for (int i = 0; i < 10; ++i) push(-100, 0);
    expect("1,000 px to the left between two drains", settle(), -1000.0f, 0.0f);
    push(1000, 1000);
    expect("1,000 px into the corner in one event", settle(), 1000.0f, 1000.0f);
}

static void test_capture(int raw) {
    open_window(raw);
    const uint32_t root = w.root;
    move_mouse(0u, 250, 160);
    (void)settle();
    CHECK(w.mouse_x == 50.0f && w.mouse_y == 60.0f);
    CHECK(cursor_is_visible() == 1);

    CHECK(stolas_xcb_set_pointer_capture(&w, 1) == STOLAS_OK);
    expect("the warp to the middle", settle(), 0.0f, 0.0f);
    CHECK(cursor_is_visible() == 0);
    push_past_edges(raw);

    move_mouse(0u, 560, 320); /* The middle is at (520, 340) */
    expect("a device that reports positions", settle(), 40.0f, -20.0f);
    move_mouse(0u, 1270, 790);
    expect("a position beyond the corner", settle(), 319.0f, 239.0f);
    push(0, 7);
    expect("motion after a position", settle(), 0.0f, 7.0f);

    PEER(&g_xtest, 2u, 0u, 4u | 1u << 8, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    PEER(&g_xtest, 2u, 0u, 5u | 1u << 8, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    CHECK(settle().buttons == 2u);
    CHECK(w.mouse_x == 50.0f && w.mouse_y == 60.0f);

    /* Most of the window leaves the screen, its middle included, and the server pushes the pointer along */
    place_window(-400, 100);
    const Seen pushed = settle();
    if (raw) expect("a window that moves", pushed, 0.0f, 0.0f);
    Seen total = { 0.0f, 0.0f, 0u, 0u, 0u, 0u };
    for (int i = 0; i < 30; ++i) {
        push(-10, 0);
        total.dx += settle().dx;
    }
    expect("a window with its middle off screen", total, -300.0f, 0.0f);
    place_window(200, 100);
    (void)settle();

    CHECK(!pointer_is_free()); /* The server refuses the pointer to the peer, but no longer confines it for us */
    push_past_edges(raw);

    push(50, 0);
    sync_with(g_peer);
    CHECK(stolas_xcb_set_pointer_capture(&w, 0) == STOLAS_OK);
    CHECK(stolas_xcb_set_pointer_capture(&w, 1) == STOLAS_OK);
    push(raw ? 1000 : 100, 0);
    expect("a second capture before the first one is drained", settle(), raw ? 1000.0f : 100.0f, 0.0f);

    CHECK(stolas_xcb_set_pointer_capture(&w, 0) == STOLAS_OK);
    expect("the release", settle(), 0.0f, 0.0f);
    CHECK(w.mouse_x == 50.0f && w.mouse_y == 60.0f);
    CHECK(pointer_at(250, 160, root));
    CHECK(pointer_is_free());
    CHECK(cursor_is_visible() == 1);

    CHECK(stolas_xcb_set_pointer_capture(&w, 1) == STOLAS_OK);
    push(5, 6);
    set_focus(0u); /* Another window takes it */
    const Seen lost = settle();
    expect("motion before the focus loss", lost, 5.0f, 6.0f);
    CHECK(lost.focus_lost == 1u && !w.pointer_captured);
    CHECK(pointer_at(250, 160, root));
    CHECK(pointer_is_free());
    CHECK(stolas_xcb_set_pointer_capture(&w, 1) == STOLAS_ERR_IO);

    set_focus(w.win);
    (void)settle();
    CHECK(stolas_xcb_set_pointer_capture(&w, 1) == STOLAS_OK);
    stolas_xcb_window_destroy(&w);
    w.root = root;
    CHECK(pointer_at(250, 160, root));
    CHECK(pointer_is_free());
}

static uint32_t intern(const char* name, uint32_t length) {
    uint32_t words[8] = { 0u, length };
    memcpy(&words[2], name, length);
    uint32_t* reply = (uint32_t*)g_reply(g_peer, x_send(g_peer, NULL, 16u, words, 8u + (length + 3u) / 4u * 4u, 0u), NULL);
    const uint32_t atom = reply ? reply[2] : 0u;
    free(reply);
    return atom;
}

/* The number of requests to change the fullscreen state that reached the window manager; checks what they ask for. */
static uint32_t fullscreen_requests(uint32_t add) {
    const uint32_t state = intern("_NET_WM_STATE", 13u), full = intern("_NET_WM_STATE_FULLSCREEN", 24u);
    uint32_t count = 0u;
    xcb_generic_event_t* ev;
    (void)settle();
    while ((ev = g_poll(g_peer)) != NULL) {
        const xcb_client_message_event_t* msg = (const xcb_client_message_event_t*)ev;
        if ((ev->response_type & 0x7Fu) == 33u) {
            CHECK(msg->window == w.win && msg->type == state && msg->format == 32u);
            CHECK(msg->data32[0] == add && msg->data32[1] == full && msg->data32[2] == 0u);
            ++count;
        }
        free(ev);
    }
    return count;
}

static void test_fullscreen(void) {
    open_window(1);
    g_mode = "fullscreen";
    const uint32_t state = intern("_NET_WM_STATE", 13u), full = intern("_NET_WM_STATE_FULLSCREEN", 24u);
    PEER(NULL, 2u, 0u, w.root, 0x800u /* EVENT_MASK */, 0x00180000u); /* From here on the peer is the window manager */
    sync_with(g_peer);
    stolas_xcb_set_fullscreen(&w, 1);
    stolas_xcb_set_fullscreen(&w, 1);
    CHECK(fullscreen_requests(1u) == 1u);
    PEER(NULL, 18u, 0u, w.win, state, 4u /* ATOM */, 32u, 1u, full);
    PEER(NULL, 12u, 0u, w.win, 15u, 0u, 0u, 1280u, 800u);
    CHECK(settle().resizes >= 1u);
    CHECK(w.fullscreen == 1u && w.width == 1280u && w.height == 800u);

    PEER(NULL, 19u, 0u, w.win, state); /* The user leaves fullscreen with a shortcut of the window manager */
    (void)settle();
    CHECK(w.fullscreen == 0u);
    stolas_xcb_set_fullscreen(&w, 1);
    CHECK(fullscreen_requests(1u) == 1u);
    stolas_xcb_set_fullscreen(&w, 0);
    CHECK(fullscreen_requests(0u) == 1u);
    stolas_xcb_window_destroy(&w);
}

static void press(uint32_t keycode, uint32_t down) {
    PEER(&g_xtest, 2u, 0u, (down ? 2u : 3u) | keycode << 8, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
}

/* The text that comes out of a key, with another one held down or 0. */
static uint32_t type_key(uint32_t keycode, uint32_t held) {
    if (held) press(held, 1u);
    press(keycode, 1u);
    press(keycode, 0u);
    if (held) press(held, 0u);
    return settle().text;
}

static void lock_layout(uint32_t layout) {
    PEER(&g_xkb, 5u /* LatchLockState */, 0u, XKB_USE_CORE_KBD, 1u | layout << 8, 0u);
}

static void test_text(void) {
    enum { KEY_CTRL = 37, KEY_A = 38, KEY_SEMICOLON = 47, KEY_QUOTE = 48, KEY_SHIFT = 50, KEY_NUM_LOCK = 77, KEY_KP_7 = 79 };
    open_window(1);
    g_mode = "text";
    CHECK(type_key(KEY_SEMICOLON, 0u) == ';' && type_key(KEY_SEMICOLON, KEY_SHIFT) == ':');
    CHECK(type_key(KEY_KP_7, 0u) == 0u);
    CHECK(type_key(KEY_NUM_LOCK, 0u) == 0u && type_key(KEY_KP_7, 0u) == '7');

    /* Another client adds a Spanish layout behind the US one: ntilde, Ntilde, dead_acute and dead_diaeresis */
    PEER(NULL, 100u /* ChangeKeyboardMapping */, 2u << 8 /* keys */, KEY_SEMICOLON | 4u << 8 /* keysyms for each */,
         ';', ':', 0xF1u, 0xD1u, '\'', '"', 0xFE51u, 0xFE57u);
    CHECK(type_key(KEY_SEMICOLON, 0u) == ';');
    free(ASK(g_peer, &g_xkb, XKB_USE_EXTENSION, 0u, 1u));
    lock_layout(1u);
    CHECK(type_key(KEY_SEMICOLON, 0u) == 0xF1u && type_key(KEY_SEMICOLON, KEY_SHIFT) == 0xD1u);
    CHECK(type_key(KEY_SEMICOLON, KEY_CTRL) == 0u);
    CHECK(type_key(KEY_QUOTE, 0u) == 0u && type_key(KEY_A, 0u) == 0xE1u);
    CHECK(type_key(KEY_QUOTE, 0u) == 0u && type_key(KEY_A, KEY_SHIFT) == 0xC1u);
    CHECK(type_key(KEY_QUOTE, 0u) == 0u);
    set_focus(0u);
    (void)settle();
    set_focus(w.win);
    CHECK(type_key(KEY_A, 0u) == 'a'); /* The accent did not wait in another window */
    lock_layout(0u);
    CHECK(type_key(KEY_SEMICOLON, 0u) == ';');
    stolas_xcb_window_destroy(&w);
}

static void test_repeat(void) {
    enum { KEY_A = 38 };
    open_window(1);
    g_mode = "repeat";
    press(KEY_A, 1u);
    sync_with(g_peer);
    uint32_t downs = 0u, ups = 0u;
    const struct timespec wait = { 0, 50000000L }; /* 50 ms */
    for (int step = 0; step < 24 && downs < 2u; ++step) {
        StolasInputEvent ev[64];
        nanosleep(&wait, NULL);
        sync_with(w.conn);
        const uint32_t n = stolas_xcb_drain_events(&w, ev, 64u, NULL, NULL);
        for (uint32_t i = 0u; i < n; ++i) {
            downs += ev[i].kind == STOLAS_EVENT_KEY;
            ups   += ev[i].kind == STOLAS_EVENT_KEY_UP;
        }
    }
    CHECK(downs >= 2u && ups == 0u);
    press(KEY_A, 0u);
    sync_with(g_peer);
    sync_with(w.conn);
    StolasInputEvent ev[64];
    const uint32_t n = stolas_xcb_drain_events(&w, ev, 64u, NULL, NULL);
    for (uint32_t i = 0u; i < n; ++i) ups += ev[i].kind == STOLAS_EVENT_KEY_UP;
    CHECK(ups == 1u);
    stolas_xcb_window_destroy(&w);
}

int main(int argc, char** argv) {
    if (argc != 2) { fprintf(stderr, "usage: %s DISPLAY\n", argv[0]); return 2; }
    (void)setenv("DISPLAY", argv[1], 1);
    void* lib = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "FAIL: X11 without libxcb.so.1\n"); return 1; }
    PFN_xcb_connect    fn_connect = NULL;
    PFN_xcb_disconnect fn_disconnect = NULL;
    LOAD_XCB_SYM(fn_connect,    lib, "xcb_connect");
    LOAD_XCB_SYM(fn_disconnect, lib, "xcb_disconnect");
    LOAD_XCB_SYM(g_send,        lib, "xcb_send_request");
    LOAD_XCB_SYM(g_reply,       lib, "xcb_wait_for_reply");
    LOAD_XCB_SYM(g_poll,        lib, "xcb_poll_for_event");
    g_peer = fn_connect(NULL, NULL);
    free(ASK(g_peer, &g_xfixes, 0u, 0u, 4u, 0u)); /* QueryVersion comes before any other request of XFIXES */

    test_capture(1);
    test_capture(0);
    test_text();
    test_repeat();
    test_fullscreen(); /* Last, because it leaves the peer as the window manager */
    fn_disconnect(g_peer);
    dlclose(lib);
    if (g_fails != 0) return 1;
    puts("PASS STOLAS_X11 | 1,000 px past the edge+focus loss+release+fullscreen+text on a live server OK");
    return 0;
}
