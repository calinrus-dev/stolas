#if defined(__linux__) && !defined(_GNU_SOURCE)
  #define _GNU_SOURCE
#endif

#include "stolas_abi.h"
#include "stolas_gamepad.h"
#include "stolas_jobs.h"
#include "stolas_keys.h"
#include "stolas_macos.h"
#include "stolas_os.h"
#include "stolas_pointer.h"
#include "stolas_wayland.h"
#include "stolas_xcb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(_WIN32)
  #include <stdatomic.h>
  #include <unistd.h>
#else
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#endif
#if defined(__linux__)
  #include <dirent.h>
  #include <fcntl.h>
  #include <linux/input.h>
  #include <stdarg.h>
#endif

extern void* KGEN_CompilerRT_AlignedAlloc(size_t alignment, size_t size);
extern void  KGEN_CompilerRT_AlignedFree(void* ptr);

#if !defined(_WIN32)
typedef struct JobStressCtx {
    _Atomic uint64_t sum;
    _Atomic uint32_t worker_mask;
} JobStressCtx;

static void job_fn_4arg(void* ctx_p, uint32_t begin, uint32_t end, uint32_t wid) {
    JobStressCtx* c = (JobStressCtx*)ctx_p;
    uint64_t local = 0ULL;
    for (uint32_t i = begin; i < end; ++i) local += (uint64_t)(i + 1u);
    atomic_fetch_add_explicit(&c->sum, local, memory_order_relaxed);
    if (wid < 32u) atomic_fetch_or_explicit(&c->worker_mask, 1u << wid, memory_order_relaxed);
}

static void work_fn_5arg(uint32_t begin, uint32_t end, uint32_t wid, void* ctx_p) {
    JobStressCtx* c = (JobStressCtx*)ctx_p;
    uint64_t local = 0ULL;
    for (uint32_t i = begin; i < end; ++i) local += (uint64_t)(i + 1u);
    atomic_fetch_add_explicit(&c->sum, local, memory_order_relaxed);
    if (wid < 32u) atomic_fetch_or_explicit(&c->worker_mask, 1u << wid, memory_order_relaxed);
}

static void work_fn_recursive(uint32_t begin, uint32_t end, uint32_t wid, void* ctx_p) {
    (void)wid;
    /* Nested dispatch inside worker must run inline without deadlocking */
    stolas_work_pool_dispatch(work_fn_5arg, ctx_p, end - begin, 4u, 4u);
}

typedef struct QueuePairCtx {
    void*    q;
    uint32_t count;
} QueuePairCtx;

static void producer_fn(void* arg) {
    QueuePairCtx* p = (QueuePairCtx*)arg;
    for (uint32_t i = 1u; i <= p->count; ++i) {
        (void)stolas_queue_push(p->q, (void*)(uintptr_t)i);
    }
    stolas_queue_close(p->q);
}
#endif

#if defined(__linux__)
/* W and F5 go down, then another window takes the focus. */
static const uint8_t g_x11_queue[3][2] = { { 2u, 25u }, { 2u, 71u }, { 10u, 0u } };
static uint32_t g_x11_next;

static xcb_generic_event_t* next_x11_event(xcb_connection_t* conn) {
    (void)conn;
    if (g_x11_next == 3u) return NULL;
    xcb_generic_event_t* ev = (xcb_generic_event_t*)calloc(1u, sizeof(xcb_generic_event_t));
    if (!ev) abort();
    memcpy(ev, g_x11_queue[g_x11_next++], 2u); /* Event type and key code */
    return ev;
}

static int test_x11_keys_and_focus(void) {
    static const uint32_t want[4][2] = {
        { STOLAS_EVENT_KEY, 'W' }, { STOLAS_EVENT_TEXT_CHAR, 'w' }, { STOLAS_EVENT_KEY, STOLAS_KEY_F5 },
        { STOLAS_EVENT_FOCUS_LOST, 0u },
    };
    StolasInputEvent got[8];
    StolasXcbWindow w;
    memset(&w, 0, sizeof(w));
    w.conn = (xcb_connection_t*)&g_x11_next;
    w.poll_for_event = next_x11_event;
    if (stolas_xcb_drain_events(&w, got, 8u, NULL, NULL) != 4u) return 1;
    for (uint32_t i = 0u; i < 4u; ++i) {
        if (got[i].kind != want[i][0] || got[i].code != want[i][1]) return 1;
    }
    return 0;
}

/* An X server that shows a window of 400x200 at (100, 50), with the pointer at (10, 20) in it. */
static struct {
    uint32_t            seq;     /* Of the last request */
    uint8_t             status;  /* It answers to GrabPointer */
    uint8_t             grabbed;
    int16_t             warp[2];
    uint32_t            sent;
    uint32_t            read;
    xcb_generic_event_t events[8];
} g_xsrv;

static int32_t xsrv_flush(xcb_connection_t* c) { (void)c; return 1; }

static xcb_void_cookie_t xsrv_grab(
    xcb_connection_t* c, uint8_t owner_events, uint32_t win, uint16_t mask, uint8_t pointer_mode, uint8_t keyboard_mode,
    uint32_t confine_to, uint32_t cursor, uint32_t time
) {
    (void)c; (void)owner_events; (void)win; (void)mask; (void)pointer_mode; (void)keyboard_mode; (void)confine_to; (void)cursor; (void)time;
    g_xsrv.grabbed = g_xsrv.status == 0u;
    return (xcb_void_cookie_t){ ++g_xsrv.seq };
}

static xcb_void_cookie_t xsrv_ungrab(xcb_connection_t* c, uint32_t time) {
    (void)c; (void)time;
    g_xsrv.grabbed = 0u;
    return (xcb_void_cookie_t){ ++g_xsrv.seq };
}

static xcb_void_cookie_t xsrv_query(xcb_connection_t* c, uint32_t win) {
    (void)c; (void)win;
    return (xcb_void_cookie_t){ ++g_xsrv.seq };
}

static xcb_void_cookie_t xsrv_warp(
    xcb_connection_t* c, uint32_t src, uint32_t dst, int16_t sx, int16_t sy, uint16_t sw, uint16_t sh, int16_t x, int16_t y
) {
    (void)c; (void)src; (void)dst; (void)sx; (void)sy; (void)sw; (void)sh;
    g_xsrv.warp[0] = x;
    g_xsrv.warp[1] = y;
    return (xcb_void_cookie_t){ ++g_xsrv.seq };
}

/* One reply fits both requests: the status of GrabPointer and the positions of QueryPointer are in different places. */
static void* xsrv_reply(xcb_connection_t* c, uint32_t seq, void** error) {
    static const int16_t positions[4] = { 110, 70, 10, 20 };
    uint8_t* reply = (uint8_t*)calloc(1u, 32u);
    (void)c; (void)seq; (void)error;
    if (!reply) abort();
    reply[1] = g_xsrv.status;
    memcpy(reply + 16, positions, sizeof(positions));
    return reply;
}

static void xsrv_send(uint8_t type, uint32_t seq, int16_t x, int16_t y) {
    const xcb_pointer_event_t pe = {
        .response_type = type, .detail = 1u, .root_x = x, .root_y = y, .event_x = (int16_t)(x - 100), .event_y = (int16_t)(y - 50)
    };
    xcb_generic_event_t* ev = &g_xsrv.events[g_xsrv.sent++ % 8u];
    memcpy(ev, &pe, sizeof(pe));
    ev->full_sequence = seq;
}

static xcb_generic_event_t* xsrv_poll(xcb_connection_t* c) {
    (void)c;
    if (g_xsrv.read == g_xsrv.sent) return NULL;
    xcb_generic_event_t* ev = (xcb_generic_event_t*)malloc(sizeof(xcb_generic_event_t));
    if (!ev) abort();
    *ev = g_xsrv.events[g_xsrv.read++ % 8u];
    return ev;
}

/* Returns the number of the first check that fails. */
static int test_x11_capture(void) {
    enum { FOCUS_IN = 9, FOCUS_OUT = 10, MOTION = 6, PRESS = 4 };
    StolasInputEvent got[8];
    StolasXcbWindow w;
    memset(&w, 0, sizeof(w));
    memset(&g_xsrv, 0, sizeof(g_xsrv));
    w.conn = (xcb_connection_t*)&g_xsrv;
    w.width = 400u;
    w.height = 200u;
    w.flush = xsrv_flush;
    w.poll_for_event = xsrv_poll;
    w.wait_for_reply = xsrv_reply;
    w.capture.grab_pointer = xsrv_grab;
    w.capture.ungrab_pointer = xsrv_ungrab;
    w.capture.query_pointer = xsrv_query;
    w.capture.warp_pointer = xsrv_warp;
    w.capture.screen[0] = 1000;
    w.capture.screen[1] = 600;

    g_xsrv.status = 1u; /* Another client holds the pointer */
    if (stolas_xcb_set_pointer_capture(&w, 1) != STOLAS_ERR_IO || w.pointer_captured) return 1;
    g_xsrv.status = 0u;
    if (stolas_xcb_set_pointer_capture(&w, 1) != STOLAS_OK || !w.pointer_captured || !g_xsrv.grabbed) return 2;
    if (g_xsrv.warp[0] != 200 || g_xsrv.warp[1] != 100) return 3;
    uint32_t warp = g_xsrv.seq;
    if (stolas_xcb_set_pointer_capture(&w, 1) != STOLAS_OK || g_xsrv.seq != warp) return 4;

    xsrv_send(MOTION, warp - 2u, 480, 240); /* Before the capture */
    xsrv_send(MOTION, warp - 1u, 300, 150); /* The mouse gets to the middle first: +190, +80 */
    xsrv_send(MOTION, warp, 305, 155);      /* +5, +5, on its way when the server moved the pointer */
    xsrv_send(MOTION, warp, 300, 150);      /* The warp */
    xsrv_send(MOTION, warp, 307, 150);
    xsrv_send(MOTION, warp, 300, 150);      /* Back through the middle */
    xsrv_send(MOTION, warp, 300, 143);
    if (stolas_xcb_drain_events(&w, got, 8u, NULL, NULL) != 1u) return 5;
    if (got[0].kind != STOLAS_EVENT_POINTER_DELTA || got[0].x != 195.0f || got[0].y != 78.0f) return 6;

    warp = g_xsrv.seq; /* Back to the middle */
    xsrv_send(MOTION, warp, 300, 150);
    xsrv_send(PRESS, warp, 300, 150);
    xsrv_send(FOCUS_OUT, warp, 0, 0);
    xsrv_send(MOTION, warp, 290, 150); /* Before the release */
    if (stolas_xcb_drain_events(&w, got, 8u, NULL, NULL) != 2u) return 7;
    if (got[0].kind != STOLAS_EVENT_POINTER_BTN || got[0].x != 10.0f || got[0].y != 20.0f) return 8;
    if (got[1].kind != STOLAS_EVENT_FOCUS_LOST || w.pointer_captured || g_xsrv.grabbed) return 9;
    if (g_xsrv.warp[0] != 10 || g_xsrv.warp[1] != 20 || w.mouse_x != 10.0f || w.mouse_y != 20.0f) return 10;

    if (stolas_xcb_set_pointer_capture(&w, 1) != STOLAS_ERR_IO) return 11;
    xsrv_send(FOCUS_IN, g_xsrv.seq, 0, 0);
    if (stolas_xcb_drain_events(&w, got, 8u, NULL, NULL) != 0u) return 12;
    if (stolas_xcb_set_pointer_capture(&w, 1) != STOLAS_OK || stolas_xcb_set_pointer_capture(&w, 0) != STOLAS_OK) return 13;
    if (w.pointer_captured || g_xsrv.grabbed) return 14;
    return 0;
}
#endif

/* The text of keys pressed one after another, by their keysyms. Both lists end at a 0. */
static int test_keysym_text(void) {
    enum { GRAVE = 0xFE50, ACUTE, CIRCUMFLEX, TILDE, MACRON, DIAERESIS = 0xFE57, RING, CEDILLA = 0xFE5B, BACKSPACE = 0xFF08, SHIFT = 0xFFE1 };
    static const struct { uint32_t keysyms[4], mods, want[4]; } cases[] = {
        { { 0xF1u, 0xBFu, 0xFFu }, 0u, { 0xF1u, 0xBFu, 0xFFu } },
        { { 0xD1u }, STOLAS_MOD_SHIFT, { 0xD1u } },
        { { 0xF1u, 'a' }, STOLAS_MOD_CTRL, { 0u } },
        { { 0xF1u, 'a' }, STOLAS_MOD_ALT, { 0u } },
        { { ACUTE, 'a' }, 0u, { 0xE1u } },
        { { ACUTE, SHIFT, 'A' }, 0u, { 0xC1u } },
        { { GRAVE, 'e', 'e' }, 0u, { 0xE8u, 'e' } },
        { { CIRCUMFLEX, 'O' }, 0u, { 0xD4u } },
        { { TILDE, 'n' }, 0u, { 0xF1u } },
        { { DIAERESIS, 'y' }, 0u, { 0xFFu } },
        { { RING, 'A' }, 0u, { 0xC5u } },
        { { CEDILLA, 'c' }, 0u, { 0xE7u } },
        { { ACUTE, ' ' }, 0u, { 0xB4u } },
        { { ACUTE, ACUTE, 'a' }, 0u, { 0xB4u, 'a' } },
        { { ACUTE, DIAERESIS, 'U' }, 0u, { 0xB4u, 0xDCu } },
        { { ACUTE, 'b' }, 0u, { 0xB4u, 'b' } },
        { { ACUTE, BACKSPACE, 'a' }, 0u, { 'a' } },
        { { MACRON, 'a' }, 0u, { 'a' } },
        { { 0xFFB7u /* KP_7 */, 0xFFABu /* KP_Add */ }, 0u, { '7', '+' } },
        { { 0x20ACu /* EuroSign */, 0x9Fu }, 0u, { 0u } },
    };
    for (uint32_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        uint32_t got[6] = { 0u }, dead = 0u, n = 0u, same = 0u;
        for (uint32_t k = 0u; cases[i].keysyms[k]; ++k) n += stolas_keysym_to_text(cases[i].keysyms[k], cases[i].mods, &dead, &got[n]);
        while (same < n && got[same] == cases[i].want[same]) ++same;
        if (same != n || cases[i].want[n] != 0u) return (int)i + 1;
    }
    return 0;
}

/* Captured motion is one event until something else happens, and a full buffer still takes it. */
static int test_push_delta(void) {
    StolasInputEvent evs[3];
    uint32_t n = stolas_push_delta(evs, 0u, 3u, 0.0f, 0.0f);
    if (n != 0u) return 1;
    n = stolas_push_delta(evs, n, 3u, 2.0f, 0.5f);
    n = stolas_push_delta(evs, n, 3u, -3.0f, 0.25f);
    if (n != 1u || evs[0].kind != STOLAS_EVENT_POINTER_DELTA || evs[0].x != -1.0f || evs[0].y != 0.75f) return 1;
    evs[n++] = (StolasInputEvent){ STOLAS_EVENT_POINTER_BTN, STOLAS_MOUSE_LEFT, 0.0f, 0.0f };
    n = stolas_push_delta(evs, n, 3u, 4.0f, 0.0f);
    n = stolas_push_delta(evs, n, 3u, 4.0f, 0.0f);
    if (n != 3u || evs[0].x != -1.0f || evs[2].x != 8.0f) return 1;
    evs[2].kind = STOLAS_EVENT_KEY;
    return stolas_push_delta(evs, n, 3u, 1.0f, 0.0f) != 3u || evs[2].x != 8.0f;
}

/* Pad 1 goes through these states in order; want holds the events each change has to produce. */
typedef struct PadStep {
    const char*      name;
    StolasPadState   now;
    uint32_t         count;
    StolasInputEvent want[5];
} PadStep;

#define PAD_BIT(btn) (1u << (btn))

static const PadStep g_pad_steps[] = {
    { "connect with two presses", { 1u, PAD_BIT(STOLAS_PAD_BTN_A) | PAD_BIT(STOLAS_PAD_BTN_B), { 0.0f } }, 3u, {
        { STOLAS_EVENT_GAMEPAD_CONN, 1u, 1.0f, 0.0f },
        { STOLAS_EVENT_GAMEPAD_BTN, STOLAS_PAD_BTN_A, 1.0f, 1.0f },
        { STOLAS_EVENT_GAMEPAD_BTN, STOLAS_PAD_BTN_B, 1.0f, 1.0f },
    } },
    { "release and press", { 1u, PAD_BIT(STOLAS_PAD_BTN_B) | PAD_BIT(STOLAS_PAD_BTN_X), { 0.0f } }, 2u, {
        { STOLAS_EVENT_GAMEPAD_BTN, STOLAS_PAD_BTN_A, 0.0f, 1.0f },
        { STOLAS_EVENT_GAMEPAD_BTN, STOLAS_PAD_BTN_X, 1.0f, 1.0f },
    } },
    { "stick and trigger", { 1u, PAD_BIT(STOLAS_PAD_BTN_B) | PAD_BIT(STOLAS_PAD_BTN_X),
                             { 0.75f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f } }, 2u, {
        { STOLAS_EVENT_GAMEPAD_AXIS, STOLAS_PAD_AXIS_LX, 0.75f, 1.0f },
        { STOLAS_EVENT_GAMEPAD_AXIS, STOLAS_PAD_AXIS_RT, 1.0f, 1.0f },
    } },
    { "disconnect", { 0u, 0u, { 0.0f } }, 5u, {
        { STOLAS_EVENT_GAMEPAD_CONN, 1u, 0.0f, 0.0f },
        { STOLAS_EVENT_GAMEPAD_BTN, STOLAS_PAD_BTN_B, 0.0f, 1.0f },
        { STOLAS_EVENT_GAMEPAD_BTN, STOLAS_PAD_BTN_X, 0.0f, 1.0f },
        { STOLAS_EVENT_GAMEPAD_AXIS, STOLAS_PAD_AXIS_LX, 0.0f, 1.0f },
        { STOLAS_EVENT_GAMEPAD_AXIS, STOLAS_PAD_AXIS_RT, 0.0f, 1.0f },
    } },
};

/* With room for one event per call, every change still arrives once and in order. */
static int test_pad_full_queue(void) {
    int fails = 0;
    StolasPadState told;
    memset(&told, 0, sizeof(told));
    for (size_t s = 0u; s < sizeof(g_pad_steps) / sizeof(g_pad_steps[0]); ++s) {
        const PadStep* step = &g_pad_steps[s];
        for (uint32_t i = 0u; i <= step->count; ++i) {
            StolasInputEvent got;
            const uint32_t n = stolas_pad_diff_state(1u, &told, &step->now, &got, 1u);
            const int ok = (i == step->count) ? (n == 0u)
                                              : (n == 1u && memcmp(&got, &step->want[i], sizeof(got)) == 0);
            if (!ok) {
                fprintf(stderr, "FAIL: gamepad %s, event %u with a full queue\n", step->name, i);
                ++fails;
                break;
            }
        }
        told = step->now;
    }
    return fails;
}

#if defined(__linux__)
/*
 * One evdev gamepad without hardware. The definitions below replace the libc ones in this binary, so the
 * host finds its pad here: the event queue is a pipe and the ioctls answer with the state the kernel holds.
 */
static struct {
    int      queue[2];
    int      fd;     /* The host's end of the queue */
    uint32_t listed;
    uint16_t vendor; /* 0 while no pad is plugged in */
    uint16_t held;   /* The one key that is down */
    int32_t  stick;  /* ABS_X, from -100 to 100 */
} g_pad;

DIR* opendir(const char* name) { (void)name; g_pad.listed = 0u; return (DIR*)&g_pad; }
int  closedir(DIR* dir) { (void)dir; return 0; }

struct dirent* readdir(DIR* dir) {
    static struct dirent node = { .d_name = "event0" };
    (void)dir;
    return (g_pad.vendor != 0u && g_pad.listed++ == 0u) ? &node : NULL;
}

int open(const char* path, int flags, ...) {
    if (strcmp(path, "/dev/input/event0") == 0) return g_pad.fd = dup(g_pad.queue[0]);
    va_list ap;
    va_start(ap, flags);
    const unsigned int mode = (flags & O_CREAT) ? va_arg(ap, unsigned int) : 0u;
    va_end(ap);
    return openat(AT_FDCWD, path, flags, mode);
}

int ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    va_start(ap, request);
    void* out = va_arg(ap, void*);
    va_end(ap);
    (void)fd;
    memset(out, 0, _IOC_SIZE(request));
    uint8_t* bits = (uint8_t*)out;
    const uint32_t nr = _IOC_NR(request);
    if (nr == _IOC_NR(EVIOCGID)) {
        ((struct input_id*)out)->vendor = g_pad.vendor;
    } else if (nr == _IOC_NR(EVIOCGBIT(EV_KEY, 0))) {
        bits[BTN_SOUTH / 8] = (uint8_t)(1u << (BTN_SOUTH % 8));
    } else if (nr == _IOC_NR(EVIOCGKEY(0))) {
        bits[g_pad.held / 8] = (uint8_t)(1u << (g_pad.held % 8));
    } else if (nr == _IOC_NR(EVIOCGABS(ABS_X))) {
        *(struct input_absinfo*)out = (struct input_absinfo){ .value = g_pad.stick, .minimum = -100, .maximum = 100 };
    }
    return 0;
}

static void pad_send(uint16_t type, uint16_t code, int32_t value) {
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type  = type;
    ev.code  = code;
    ev.value = value;
    if (write(g_pad.queue[1], &ev, sizeof(ev)) != (ssize_t)sizeof(ev)) abort();
}

/* Polls with room for a single event and checks that it is this one. */
static int pad_next(StolasGamepadHost* host, uint32_t kind, uint32_t code, float x) {
    StolasInputEvent ev;
    return stolas_gamepad_poll(host, &ev, 1u) == 1u && ev.kind == kind && ev.code == code && ev.x == x;
}

static StolasGamepadHost* pad_plug(uint16_t vendor) {
    memset(&g_pad, 0, sizeof(g_pad));
    g_pad.vendor = vendor;
    if (pipe2(g_pad.queue, O_NONBLOCK) != 0) abort();
    StolasGamepadHost* host = stolas_gamepad_create();
    if (!host || !pad_next(host, STOLAS_EVENT_GAMEPAD_CONN, 0u, 1.0f)) abort();
    return host;
}

static void pad_unplug(StolasGamepadHost* host) {
    stolas_gamepad_destroy(host);
    close(g_pad.queue[0]);
    close(g_pad.queue[1]);
    g_pad.vendor = 0u;
}

static int test_evdev_pad(void) {
    /* Left and top face buttons as each kernel driver reports them. */
    static const struct { const char* name; uint16_t vendor, left, top; } pads[3] = {
        { "PlayStation", 0x054Cu, BTN_WEST, BTN_NORTH },
        { "Nintendo", 0x057Eu, BTN_WEST, BTN_NORTH },
        { "Xbox", 0x045Eu, BTN_X, BTN_Y },
    };
    const uint32_t btn = STOLAS_EVENT_GAMEPAD_BTN;
    int fails = 0;
    for (uint32_t i = 0u; i < 3u; ++i) {
        StolasGamepadHost* host = pad_plug(pads[i].vendor);
        pad_send(EV_KEY, pads[i].left, 1);
        int ok = pad_next(host, btn, STOLAS_PAD_BTN_X, 1.0f);
        pad_send(EV_KEY, pads[i].top, 1);
        ok = pad_next(host, btn, STOLAS_PAD_BTN_Y, 1.0f) && ok;
        if (!ok) { fprintf(stderr, "FAIL: evdev face buttons of a %s pad\n", pads[i].name); ++fails; }
        pad_unplug(host);
    }

    /* Y is released before there was room to report its press. */
    StolasGamepadHost* host = pad_plug(0x045Eu);
    pad_send(EV_KEY, BTN_X, 1);
    pad_send(EV_KEY, BTN_Y, 1);
    int ok = pad_next(host, btn, STOLAS_PAD_BTN_X, 1.0f);
    pad_send(EV_KEY, BTN_Y, 0);
    if (!ok || !pad_next(host, btn, STOLAS_PAD_BTN_Y, 1.0f) || !pad_next(host, btn, STOLAS_PAD_BTN_Y, 0.0f)) {
        fprintf(stderr, "FAIL: evdev tap behind a full queue\n");
        ++fails;
    }
    pad_unplug(host);

    /* The overflow took the release of X but left an older press, and the kernel now holds D-pad left and the stick. */
    host = pad_plug(0x045Eu);
    pad_send(EV_KEY, BTN_X, 1);
    ok = pad_next(host, btn, STOLAS_PAD_BTN_X, 1.0f);
    g_pad.held  = BTN_DPAD_LEFT;
    g_pad.stick = 100;
    pad_send(EV_SYN, SYN_DROPPED, 0);
    pad_send(EV_KEY, BTN_X, 1);
    pad_send(EV_SYN, SYN_REPORT, 0);
    if (!ok || !pad_next(host, btn, STOLAS_PAD_BTN_X, 0.0f) || !pad_next(host, btn, STOLAS_PAD_BTN_LEFT, 1.0f) ||
        !pad_next(host, STOLAS_EVENT_GAMEPAD_AXIS, STOLAS_PAD_AXIS_LX, 1.0f)) {
        fprintf(stderr, "FAIL: evdev state after SYN_DROPPED\n");
        ++fails;
    }
    pad_unplug(host);

    /* A pad leaves with X down. Whichever poll rescans and reuses its slot, the release still arrives. */
    for (uint32_t idle = 0u; idle < 130u; ++idle) {
        StolasInputEvent ev;
        host = pad_plug(0x045Eu);
        for (uint32_t i = 0u; i < idle; ++i) (void)stolas_gamepad_poll(host, &ev, 1u);
        pad_send(EV_KEY, BTN_X, 1);
        ok = pad_next(host, btn, STOLAS_PAD_BTN_X, 1.0f);
        if (dup2(g_pad.queue[1], g_pad.fd) < 0) abort(); /* Reading the write end fails, like a node that is gone */
        ok = pad_next(host, STOLAS_EVENT_GAMEPAD_CONN, 0u, 0.0f) && ok;
        /* The poll that reuses the slot reports the new pad first */
        ok = (pad_next(host, btn, STOLAS_PAD_BTN_X, 0.0f) || pad_next(host, btn, STOLAS_PAD_BTN_X, 0.0f)) && ok;
        pad_unplug(host);
        if (!ok) { fprintf(stderr, "FAIL: evdev release after unplugging, %u idle polls\n", idle); ++fails; break; }
    }
    return fails;
}
#endif

#if defined(_WIN32)
typedef struct WinJobStressCtx {
    volatile LONG64 sum;
    volatile LONG   worker_mask;
} WinJobStressCtx;

static void win_job_fn_4arg(void* ctx_p, uint32_t begin, uint32_t end, uint32_t wid) {
    WinJobStressCtx* c = (WinJobStressCtx*)ctx_p;
    LONG64 local = 0;
    for (uint32_t i = begin; i < end; ++i) local += (LONG64)(i + 1u);
    (void)InterlockedExchangeAdd64(&c->sum, local);
    if (wid < 32u) (void)InterlockedOr(&c->worker_mask, (LONG)(1u << wid));
}

static void win_work_fn_5arg(uint32_t begin, uint32_t end, uint32_t wid, void* ctx_p) {
    WinJobStressCtx* c = (WinJobStressCtx*)ctx_p;
    LONG64 local = 0;
    for (uint32_t i = begin; i < end; ++i) local += (LONG64)(i + 1u);
    (void)InterlockedExchangeAdd64(&c->sum, local);
    if (wid < 32u) (void)InterlockedOr(&c->worker_mask, (LONG)(1u << wid));
}

static void win_work_fn_recursive(uint32_t begin, uint32_t end, uint32_t wid, void* ctx_p) {
    (void)wid;
    stolas_work_pool_dispatch(win_work_fn_5arg, ctx_p, end - begin, 4u, 4u);
}
#endif

#if defined(_WIN32)
typedef volatile LONG TestCounter;
#define COUNTER_INC(p) ((void)InterlockedIncrement(p))
#define COUNTER_GET(p) ((uint32_t)InterlockedCompareExchange((p), 0, 0))
#define TEST_YIELD()   Sleep(0)
#else
typedef _Atomic uint32_t TestCounter;
#define COUNTER_INC(p) ((void)atomic_fetch_add((p), 1u))
#define COUNTER_GET(p) atomic_load(p)
#define TEST_YIELD()   ((void)usleep(0))
#endif

#define WAKE_ITEMS 257u

typedef struct WakeCtx {
    TestCounter hits[WAKE_ITEMS];
    TestCounter arrived;
    TestCounter bad_wid;
    TestCounter woken;
    uint32_t    threads;
} WakeCtx;

static void wake_work_fn(uint32_t begin, uint32_t end, uint32_t wid, void* ctx_p) {
    WakeCtx* c = (WakeCtx*)ctx_p;
    if (wid >= c->threads) COUNTER_INC(&c->bad_wid);
    for (uint32_t i = begin; i < end; ++i) COUNTER_INC(&c->hits[i]);
}

static void wake_job_fn(void* ctx_p, uint32_t begin, uint32_t end, uint32_t wid) {
    wake_work_fn(begin, end, wid, ctx_p);
}

/* Holds every thread of the dispatch in its callback while the caller checks parked flags.
   This detects unused workers whose generation advances, not extra signals on unchanged slots. */
static void wake_barrier_fn(uint32_t begin, uint32_t end, uint32_t wid, void* ctx_p) {
    WakeCtx* c = (WakeCtx*)ctx_p;
    wake_work_fn(begin, end, wid, ctx_p);
    COUNTER_INC(&c->arrived);
    while (COUNTER_GET(&c->arrived) < c->threads) TEST_YIELD();
    if (wid != 0u) return;
    const uint32_t idle = stolas_job_pool_thread_count() - c->threads;
    const uint64_t until = stolas_time_ns() + 2000000ULL;
    while (stolas_time_ns() < until) {
        if (stolas_job_pool_sleeping_count() < idle) COUNTER_INC(&c->woken);
    }
}

/* With one item per thread, item i belongs to worker i and the caller (worker 0) runs item 0. */
static void share_job_fn(void* ctx_p, uint32_t begin, uint32_t end, uint32_t wid) {
    WakeCtx* c = (WakeCtx*)ctx_p;
    if (begin != wid || end != wid + 1u) COUNTER_INC(&c->bad_wid);
    wake_work_fn(begin, end, wid, ctx_p);
}

/* Needs a pool of 8 threads. */
static int test_selective_wake(void) {
    static const uint32_t requests[8] = { 1u, 2u, 4u, 8u, 3u, 7u, 1u, 8u };
    static const uint32_t grains[3] = { 0u, 1u, 16u };
    void* job_ptr = NULL;
    StolasJobFn job_fn = wake_job_fn;
    memcpy(&job_ptr, &job_fn, sizeof(job_ptr));
    if (stolas_job_pool_thread_count() != 8u) return 1;
    for (uint32_t iter = 0u; iter < 1200u; ++iter) {
        WakeCtx c;
        memset(&c, 0, sizeof(c));
        const uint32_t grain = grains[iter % 3u];
        if (iter % 5u == 4u) {
            c.threads = 8u;
            stolas_job_pool_dispatch(job_ptr, &c, WAKE_ITEMS, grain);
        } else {
            c.threads = requests[iter % 8u];
            stolas_work_pool_dispatch(wake_work_fn, &c, WAKE_ITEMS, grain, c.threads);
        }
        if (COUNTER_GET(&c.bad_wid) != 0u) return 2;
        for (uint32_t i = 0u; i < WAKE_ITEMS; ++i) {
            if (COUNTER_GET(&c.hits[i]) != 1u) return 3;
        }
    }
    for (uint32_t iter = 0u; iter < 20u; ++iter) {
        WakeCtx c;
        memset(&c, 0, sizeof(c));
        c.threads = (iter % 2u == 0u) ? 2u : 4u;
        const uint64_t deadline = stolas_time_ns() + 10000000000ULL;
        while (stolas_job_pool_sleeping_count() != 7u) {
            if (stolas_time_ns() > deadline) return 4;
            TEST_YIELD();
        }
        stolas_work_pool_dispatch(wake_barrier_fn, &c, c.threads, 1u, c.threads);
        if (COUNTER_GET(&c.bad_wid) != 0u || COUNTER_GET(&c.woken) != 0u) return 5;
    }
    job_fn = share_job_fn;
    memcpy(&job_ptr, &job_fn, sizeof(job_ptr));
    for (uint32_t items = 2u; items <= 4u; items += 2u) {
        WakeCtx c;
        memset(&c, 0, sizeof(c));
        c.threads = items;
        stolas_job_pool_dispatch(job_ptr, &c, items, 0u);
        if (COUNTER_GET(&c.bad_wid) != 0u) return 6;
        for (uint32_t i = 0u; i < items; ++i) {
            if (COUNTER_GET(&c.hits[i]) != 1u) return 7;
        }
    }
    return 0;
}

int main(void) {
    /* 1. ABI & Key translation */
    if (sizeof(StolasInputEvent) != 16u || sizeof(StolasUIPrimitive) != 64u || sizeof(StolasUIPushGPU) != 32u) {
        fprintf(stderr, "FAIL: ABI struct sizes\n");
        return 1;
    }
    if (stolas_evdev_to_key(1u) != STOLAS_KEY_ESC ||
        stolas_evdev_to_ascii(30u, 0u) != 'a' ||
        stolas_evdev_to_ascii(30u, 1u) != 'A' ||
        stolas_evdev_mod_bit(29u) != STOLAS_MOD_CTRL) {
        fprintf(stderr, "FAIL: evdev key translation\n");
        return 1;
    }
    if (stolas_macos_text_char('@', STOLAS_MOD_ALT) != '@' ||
        stolas_macos_text_char(0xF1u, 0u) != 0xF1u ||
        stolas_macos_text_char(0xBFu, STOLAS_MOD_SHIFT | STOLAS_MOD_ALT) != 0xBFu ||
        stolas_macos_text_char('s', STOLAS_MOD_CTRL) != 0u ||
        stolas_macos_text_char(0xF1u, STOLAS_MOD_CTRL) != 0u ||
        stolas_macos_text_char('@', STOLAS_MOD_CTRL | STOLAS_MOD_ALT) != 0u ||
        stolas_macos_text_char(0x7Fu /* Backspace */, 0u) != 0u ||
        stolas_macos_text_char(0x9Fu /* The last control code */, 0u) != 0u ||
        stolas_macos_text_char(0xF700u /* Up arrow */, 0u) != 0u) {
        fprintf(stderr, "FAIL: macOS text translation\n");
        return 1;
    }
    const int text_check = test_keysym_text();
    if (text_check != 0) { fprintf(stderr, "FAIL: text of keysyms, case %d\n", text_check); return 1; }
    if (test_push_delta() != 0) { fprintf(stderr, "FAIL: captured motion queue\n"); return 1; }
#if defined(__linux__)
    if (test_x11_keys_and_focus() != 0) { fprintf(stderr, "FAIL: X11 keys and focus\n"); return 1; }
    const int capture_check = test_x11_capture();
    if (capture_check != 0) { fprintf(stderr, "FAIL: X11 pointer capture, check %d\n", capture_check); return 1; }
#endif

    /* 1b. Gamepad normalization, deadzone, edge deltas & disconnect cleanup */
    {
        if (stolas_pad_normalize_stick(0, -32768, 32767, 0.15f) != 0.0f ||
            stolas_pad_normalize_stick(32767, -32768, 32767, 0.15f) < 0.99f ||
            stolas_pad_normalize_stick(-32768, -32768, 32767, 0.15f) > -0.99f ||
            stolas_pad_normalize_trigger(10, 0, 255, 0.10f) != 0.0f ||
            stolas_pad_normalize_trigger(255, 0, 255, 0.10f) < 0.99f) {
            fprintf(stderr, "FAIL: gamepad normalization\n");
            return 1;
        }
        StolasPadState prev, next;
        memset(&prev, 0, sizeof(prev));
        memset(&next, 0, sizeof(next));
        StolasInputEvent evs[16];
        next.connected = 1u;
        next.buttons = (1u << STOLAS_PAD_BTN_A);
        next.axes[STOLAS_PAD_AXIS_LX] = 0.75f;
        uint32_t ne = stolas_pad_diff_state(0u, &prev, &next, evs, 16u);
        if (ne != 3u || evs[0].kind != STOLAS_EVENT_GAMEPAD_CONN || evs[1].kind != STOLAS_EVENT_GAMEPAD_BTN ||
            evs[1].code != STOLAS_PAD_BTN_A || evs[1].x != 1.0f || evs[2].kind != STOLAS_EVENT_GAMEPAD_AXIS) {
            fprintf(stderr, "FAIL: gamepad connect/btn/axis diff\n");
            return 1;
        }
        memset(&next, 0, sizeof(next));
        ne = stolas_pad_diff_state(0u, &prev, &next, evs, 16u);
        if (ne != 3u || evs[0].kind != STOLAS_EVENT_GAMEPAD_CONN || evs[0].x != 0.0f ||
            evs[1].kind != STOLAS_EVENT_GAMEPAD_BTN || evs[1].x != 0.0f ||
            evs[2].kind != STOLAS_EVENT_GAMEPAD_AXIS || evs[2].x != 0.0f) {
            fprintf(stderr, "FAIL: gamepad disconnect cleanup\n");
            return 1;
        }
        StolasGamepadHost* pad = stolas_gamepad_create();
        if (!pad) { fprintf(stderr, "FAIL: stolas_gamepad_create\n"); return 1; }
        (void)stolas_gamepad_poll(pad, evs, 16u);
        stolas_gamepad_destroy(pad);
        int pad_fails = test_pad_full_queue();
#if defined(__linux__)
        pad_fails += test_evdev_pad();
#endif
        if (pad_fails != 0) return 1;
    }

    /* 2. KGEN aligned alloc + CoW buffer + DLPack v1.0 */
    void* km = KGEN_CompilerRT_AlignedAlloc(64u, 4096u);
    if (!km || (((uintptr_t)km) & 63u) != 0u) { fprintf(stderr, "FAIL: kgen alloc\n"); return 1; }
    memset(km, 0x5A, 4096u);
    KGEN_CompilerRT_AlignedFree(km);

    void* blk = stolas_buf_alloc(4096u, 64u, 1u);
    if (!blk || stolas_buf_size(blk) != 4096u || stolas_buf_refcount(blk) != 1) {
        fprintf(stderr, "FAIL: stolas_buf_alloc\n");
        return 1;
    }
    int64_t shape[2] = { 16, 64 };
    int64_t strides[2] = { 64, 1 };
    StolasDLManagedTensorVersioned* dl = stolas_dlpack_export_buffer(
        blk, 0u, STOLAS_KDL_CPU, 0, STOLAS_DLPACK_FLOAT, 32u, 2, shape, strides, 0u
    );
    if (!dl || stolas_buf_refcount(blk) != 2 || dl->dl_tensor.ndim != 2 || dl->dl_tensor.data != stolas_buf_data(blk)) {
        fprintf(stderr, "FAIL: DLPack v1.0 export\n");
        return 1;
    }
    stolas_dlpack_consume_and_release(dl);
    if (stolas_buf_refcount(blk) != 1) { fprintf(stderr, "FAIL: DLPack deleter refcount\n"); return 1; }
    stolas_buf_release(blk);

    /* 3. File roundtrip */
    const char* tmp_path =
#if defined(_WIN32)
        "build\\verify\\stolas_io_test.bin";
#else
        "/tmp/stolas_pal_io_test.bin";
#endif
    const uint8_t payload[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    if (stolas_file_write_all(tmp_path, payload, sizeof(payload)) != STOLAS_OK) {
        fprintf(stderr, "FAIL: file_write_all\n");
        return 1;
    }
    uint8_t* rd_ptr = NULL; uint64_t rd_sz = 0u; uint32_t rd_mmap = 0u;
    if (stolas_file_read_open(tmp_path, &rd_ptr, &rd_sz, &rd_mmap) != STOLAS_OK ||
        rd_sz != sizeof(payload) || memcmp(rd_ptr, payload, sizeof(payload)) != 0) {
        fprintf(stderr, "FAIL: file_read_open\n");
        return 1;
    }
    stolas_file_read_close(rd_ptr, rd_sz, rd_mmap);

#if !defined(_WIN32)
    /* 4. Streaming writer + MPMC queue + stage thread */
    void* wr = stolas_writer_open(tmp_path);
    if (!wr || stolas_writer_write(wr, payload, sizeof(payload)) != STOLAS_OK || stolas_writer_close(wr) != STOLAS_OK) {
        fprintf(stderr, "FAIL: streaming writer\n");
        return 1;
    }
    (void)unlink(tmp_path);

    void* q = stolas_queue_create(4u);
    QueuePairCtx qctx = { q, 64u };
    void* th = stolas_thread_spawn(producer_fn, &qctx);
    uint64_t qsum = 0ULL;
    void* item = NULL;
    while (stolas_queue_pop(q, &item) == 1) qsum += (uint64_t)(uintptr_t)item;
    stolas_thread_join(th);
    stolas_queue_destroy(q);
    if (qsum != (64ULL * 65ULL) / 2ULL) { fprintf(stderr, "FAIL: MPMC queue sum\n"); return 1; }

    /* 5. Lock-free Dekker JobPool (4-arg + 5-arg + recursive safety) */
    stolas_job_pool_init_with_threads(8u);
    JobStressCtx jctx;
    atomic_init(&jctx.sum, 0ULL);
    atomic_init(&jctx.worker_mask, 0u);
    const uint32_t N = 50000u;
    const uint64_t expected = ((uint64_t)N * (uint64_t)(N + 1u)) / 2ULL;

    void* fn_ptr = NULL;
    StolasJobFn fn4 = job_fn_4arg;
    memcpy(&fn_ptr, &fn4, sizeof(fn_ptr));
    stolas_job_pool_dispatch(fn_ptr, &jctx, N, 64u);
    if (atomic_load(&jctx.sum) != expected) { fprintf(stderr, "FAIL: 4-arg job_pool sum\n"); return 1; }

    atomic_store(&jctx.sum, 0ULL);
    stolas_work_pool_dispatch(work_fn_5arg, &jctx, N, 64u, 4u);
    if (atomic_load(&jctx.sum) != expected) { fprintf(stderr, "FAIL: 5-arg work_pool sum\n"); return 1; }

    atomic_store(&jctx.sum, 0ULL);
    stolas_work_pool_dispatch(work_fn_recursive, &jctx, 64u, 16u, 4u);
    if (atomic_load(&jctx.sum) == 0ULL) { fprintf(stderr, "FAIL: recursive dispatch\n"); return 1; }

    /* Regression gate: rapid alternating small/large active_bg_limit dispatches with
       per-iteration stack context (catches stale-generation worker ABA on ARM64). */
    const uint32_t req_pattern[6] = { 2u, 8u, 2u, 4u, 8u, 3u };
    for (uint32_t iter = 0u; iter < 600u; ++iter) {
        JobStressCtx sc;
        atomic_init(&sc.sum, 0ULL);
        atomic_init(&sc.worker_mask, 0u);
        const uint32_t cnt = (iter % 2u == 0u) ? 32u : 1024u;
        const uint32_t gr  = (iter % 2u == 0u) ? 16u : 16u;
        const uint32_t req = req_pattern[iter % 6u];
        stolas_work_pool_dispatch(work_fn_5arg, &sc, cnt, gr, req);
        const uint64_t exp_s = ((uint64_t)cnt * (uint64_t)(cnt + 1u)) / 2ULL;
        if (atomic_load(&sc.sum) != exp_s) {
            fprintf(stderr, "FAIL: alternating barrier iter=%u req=%u\n", iter, req);
            return 1;
        }
    }

    const int wake_check = test_selective_wake();
    if (wake_check != 0) { fprintf(stderr, "FAIL: selective worker wake, check %d\n", wake_check); return 1; }

#if defined(__APPLE__)
    /* Verify macOS Cocoa symbols link cleanly without opening a GUI window on CI */
    stolas_macos_set_cursor(NULL, STOLAS_CURSOR_DEFAULT);
    stolas_macos_set_fullscreen(NULL, 1);
    if (stolas_macos_set_pointer_capture(NULL, 1) != STOLAS_ERR_INVALID) { fprintf(stderr, "FAIL: macOS capture without a window\n"); return 1; }
    stolas_macos_close(NULL);
#endif
    const uint32_t thr = stolas_job_pool_thread_count();
    stolas_job_pool_shutdown();
    printf("PASS STOLAS_PAL | abi+keys+kgen+cow+dlpack+io+mpmc+dekker_jobs(threads=%u) OK\n", thr);
#else
    (void)stolas_job_pool_init_with_threads(8u);
    WinJobStressCtx jctx = { 0, 0 };
    const uint32_t N = 50000u;
    const LONG64 expected = (LONG64)(((uint64_t)N * (uint64_t)(N + 1u)) / 2ULL);
    void* fn_ptr = NULL;
    StolasJobFn fn4 = win_job_fn_4arg;
    memcpy(&fn_ptr, &fn4, sizeof(fn_ptr));
    stolas_job_pool_dispatch(fn_ptr, &jctx, N, 64u);
    if (InterlockedCompareExchange64(&jctx.sum, 0, 0) != expected) { fprintf(stderr, "FAIL: win32 4-arg job_pool sum\n"); return 1; }
    (void)InterlockedExchange64(&jctx.sum, 0);
    stolas_work_pool_dispatch(win_work_fn_5arg, &jctx, N, 64u, 4u);
    if (InterlockedCompareExchange64(&jctx.sum, 0, 0) != expected) { fprintf(stderr, "FAIL: win32 5-arg work_pool sum\n"); return 1; }
    (void)InterlockedExchange64(&jctx.sum, 0);
    stolas_work_pool_dispatch(win_work_fn_recursive, &jctx, 64u, 16u, 4u);
    if (InterlockedCompareExchange64(&jctx.sum, 0, 0) == 0) { fprintf(stderr, "FAIL: win32 recursive dispatch\n"); return 1; }
    const int wake_check = test_selective_wake();
    if (wake_check != 0) { fprintf(stderr, "FAIL: win32 selective worker wake, check %d\n", wake_check); return 1; }
    const uint32_t thr = stolas_job_pool_thread_count();
    stolas_job_pool_shutdown();
    printf("PASS STOLAS_PAL WIN64 | abi+keys+kgen+cow+dlpack+io+dekker_jobs(threads=%u) OK\n", thr);
#endif
    return 0;
}
