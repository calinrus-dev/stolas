#include "stolas_abi.h"
#include "stolas_gamepad.h"
#include "stolas_jobs.h"
#include "stolas_keys.h"
#include "stolas_macos.h"
#include "stolas_os.h"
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
    if (stolas_macos_to_ascii('@', STOLAS_MOD_ALT) != '@' ||
        stolas_macos_to_ascii('s', STOLAS_MOD_CTRL) != 0u ||
        stolas_macos_to_ascii('@', STOLAS_MOD_CTRL | STOLAS_MOD_ALT) != 0u ||
        stolas_macos_to_ascii(0x7Fu /* Backspace */, 0u) != 0u) {
        fprintf(stderr, "FAIL: macOS text translation\n");
        return 1;
    }
#if defined(__linux__)
    if (test_x11_keys_and_focus() != 0) { fprintf(stderr, "FAIL: X11 keys and focus\n"); return 1; }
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

#if defined(__APPLE__)
    /* Verify macOS Cocoa symbols link cleanly without opening a GUI window on CI */
    stolas_macos_set_cursor(NULL, STOLAS_CURSOR_DEFAULT);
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
    const uint32_t thr = stolas_job_pool_thread_count();
    stolas_job_pool_shutdown();
    printf("PASS STOLAS_PAL WIN64 | abi+keys+kgen+cow+dlpack+io+dekker_jobs(threads=%u) OK\n", thr);
#endif
    return 0;
}
