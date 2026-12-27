#if !defined(_WIN32)

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
  #define _DARWIN_C_SOURCE
#endif
#if !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include "stolas_jobs.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define JOB_POOL_MAX_WORKERS STOLAS_JOB_POOL_MAX_WORKERS
#define JOB_POOL_MAX_THREADS STOLAS_JOB_POOL_MAX_THREADS

_Static_assert(JOB_POOL_MAX_WORKERS == 63u, "JobPool must support 63 background workers");
_Static_assert(JOB_POOL_MAX_THREADS == JOB_POOL_MAX_WORKERS + 1u, "JobPool max threads mismatch");

static inline void stolas_cpu_pause(void) {
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#endif
}

typedef struct StolasJobPool {
    pthread_mutex_t  dispatch_mu;
    pthread_mutex_t  mu;
    pthread_cond_t   cv_work;
    pthread_t        threads[JOB_POOL_MAX_WORKERS];
    uint32_t         worker_count;
    int              initialized;
    _Alignas(64) StolasJobFn     fn;
    StolasWorkJobFn  work_fn;
    void*            ctx;
    uint32_t         item_count;
    uint32_t         grain_size;
    uint32_t         active_bg_limit;
    uint32_t         use_work_sig;
    _Atomic uint32_t shutdown;
    _Atomic uint32_t generation;
    _Alignas(64) _Atomic uint32_t sleeping;
    _Alignas(64) _Atomic uint64_t next_item;
    _Alignas(64) _Atomic uint32_t active_workers;
} StolasJobPool;

_Static_assert(offsetof(StolasJobPool, fn) % 64u == 0u, "JobPool broadcast line must be 64B aligned");
_Static_assert(offsetof(StolasJobPool, sleeping) % 64u == 0u, "JobPool sleeping line must be 64B aligned");
_Static_assert(offsetof(StolasJobPool, next_item) % 64u == 0u, "JobPool next_item line must be 64B aligned");
_Static_assert(offsetof(StolasJobPool, active_workers) % 64u == 0u, "JobPool active_workers line must be 64B aligned");
_Static_assert(offsetof(StolasJobPool, sleeping) - offsetof(StolasJobPool, fn) >= 64u, "sleeping must not share generation line");
_Static_assert(offsetof(StolasJobPool, next_item) - offsetof(StolasJobPool, sleeping) >= 64u, "next_item must have own cache line");
_Static_assert(offsetof(StolasJobPool, active_workers) - offsetof(StolasJobPool, next_item) >= 64u, "active_workers must have own cache line");

static StolasJobPool g_job_pool;
static pthread_mutex_t g_pool_init_mu = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local uint32_t g_tls_in_worker = 0u;

static uint32_t job_pool_desired_workers(uint32_t max_threads_arg) {
    if (max_threads_arg > 0u) {
        if (max_threads_arg <= 1u) return 0u;
        if (max_threads_arg >= JOB_POOL_MAX_THREADS) return JOB_POOL_MAX_WORKERS;
        return max_threads_arg - 1u;
    }
    const char* env = getenv("STOLAS_MAX_THREADS");
    if (env && env[0] != '\0') {
        errno = 0;
        char* end = NULL;
        long parsed = strtol(env, &end, 10);
        if (end != env && *end == '\0') {
            if (errno == ERANGE) {
                return (parsed == LONG_MAX) ? JOB_POOL_MAX_WORKERS : 0u;
            }
            if (parsed <= 1L) return 0u;
            if (parsed >= (long)JOB_POOL_MAX_THREADS) return JOB_POOL_MAX_WORKERS;
            return (uint32_t)(parsed - 1L);
        }
    }
#ifdef _SC_NPROCESSORS_ONLN
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
#else
    long ncpu = 2L;
#endif
    if (ncpu >= (long)JOB_POOL_MAX_THREADS) return JOB_POOL_MAX_WORKERS;
    return (ncpu > 1L) ? (uint32_t)(ncpu - 1L) : 1u;
}

static inline void job_pool_invoke(uint32_t begin, uint32_t end, uint32_t wid) {
    if (g_job_pool.use_work_sig) {
        g_job_pool.work_fn(begin, end, wid, g_job_pool.ctx);
    } else {
        g_job_pool.fn(g_job_pool.ctx, begin, end, wid);
    }
}

static void* job_pool_worker(void* arg) {
    const uint32_t wid = (uint32_t)(uintptr_t)arg;
    uint32_t seen_gen = 0u;
    g_tls_in_worker = 1u;
    for (;;) {
        uint32_t g = atomic_load_explicit(&g_job_pool.generation, memory_order_acquire);
        if (g == seen_gen) {
            for (uint32_t spin = 0u; spin < 2048u; ++spin) {
                stolas_cpu_pause();
                g = atomic_load_explicit(&g_job_pool.generation, memory_order_acquire);
                if (g != seen_gen || atomic_load_explicit(&g_job_pool.shutdown, memory_order_acquire)) break;
            }
            if (g == seen_gen) {
                if (atomic_load_explicit(&g_job_pool.shutdown, memory_order_acquire)) break;
                /* Dekker spin-then-park: publish sleeping BEFORE re-checking generation */
                pthread_mutex_lock(&g_job_pool.mu);
                atomic_fetch_add_explicit(&g_job_pool.sleeping, 1u, memory_order_seq_cst);
                while (!atomic_load_explicit(&g_job_pool.shutdown, memory_order_seq_cst) &&
                       atomic_load_explicit(&g_job_pool.generation, memory_order_seq_cst) == seen_gen) {
                    pthread_cond_wait(&g_job_pool.cv_work, &g_job_pool.mu);
                }
                atomic_fetch_sub_explicit(&g_job_pool.sleeping, 1u, memory_order_seq_cst);
                pthread_mutex_unlock(&g_job_pool.mu);
                if (atomic_load_explicit(&g_job_pool.shutdown, memory_order_acquire)) break;
                g = atomic_load_explicit(&g_job_pool.generation, memory_order_acquire);
                if (g == seen_gen) continue;
            }
        }
        if (atomic_load_explicit(&g_job_pool.shutdown, memory_order_acquire)) break;
        seen_gen = g;

        if (wid <= g_job_pool.active_bg_limit) {
            const uint64_t cnt   = (uint64_t)g_job_pool.item_count;
            const uint32_t grain = g_job_pool.grain_size;
            if (grain == 0u) {
                const uint64_t nthr  = (uint64_t)g_job_pool.active_bg_limit + 1ULL;
                const uint64_t begin = (cnt * (uint64_t)wid) / nthr;
                const uint64_t end   = (cnt * (uint64_t)(wid + 1u)) / nthr;
                if (begin < end) job_pool_invoke((uint32_t)begin, (uint32_t)end, wid);
            } else {
                const uint64_t st = (uint64_t)grain;
                for (;;) {
                    const uint64_t begin = atomic_fetch_add_explicit(&g_job_pool.next_item, st, memory_order_relaxed);
                    if (begin >= cnt) break;
                    uint64_t end = begin + st;
                    if (end > cnt) end = cnt;
                    job_pool_invoke((uint32_t)begin, (uint32_t)end, wid);
                }
            }
        }
        /* Every live worker unconditionally completes the generation barrier so the
           main thread cannot overwrite job fields or tear down caller stack context
           while an inactive worker from a smaller active_bg_limit dispatch is still
           observing the previous generation (prevents ARM64/oversubscribed ABA). */
        atomic_fetch_sub_explicit(&g_job_pool.active_workers, 1u, memory_order_release);
    }
    g_tls_in_worker = 0u;
    return NULL;
}

int32_t stolas_job_pool_init_with_threads(uint32_t max_threads) {
    pthread_mutex_lock(&g_pool_init_mu);
    if (g_job_pool.initialized) {
        pthread_mutex_unlock(&g_pool_init_mu);
        return STOLAS_OK;
    }
    memset(&g_job_pool, 0, sizeof(g_job_pool));
    pthread_mutex_init(&g_job_pool.dispatch_mu, NULL);
    pthread_mutex_init(&g_job_pool.mu, NULL);
    pthread_cond_init(&g_job_pool.cv_work, NULL);
    atomic_init(&g_job_pool.shutdown, 0u);
    atomic_init(&g_job_pool.generation, 0u);
    atomic_init(&g_job_pool.sleeping, 0u);
    atomic_init(&g_job_pool.next_item, 0ULL);
    atomic_init(&g_job_pool.active_workers, 0u);

    const uint32_t want = job_pool_desired_workers(max_threads);
    uint32_t created = 0u;
    for (uint32_t i = 0u; i < want; ++i) {
        if (pthread_create(&g_job_pool.threads[created], NULL, job_pool_worker,
                           (void*)(uintptr_t)(created + 1u)) == 0) {
            ++created;
        }
    }
    g_job_pool.worker_count = created;
    g_job_pool.initialized  = 1;
    pthread_mutex_unlock(&g_pool_init_mu);
    return STOLAS_OK;
}

void stolas_job_pool_init(void) {
    (void)stolas_job_pool_init_with_threads(0u);
}

void stolas_job_pool_shutdown(void) {
    pthread_mutex_lock(&g_pool_init_mu);
    if (!g_job_pool.initialized) {
        pthread_mutex_unlock(&g_pool_init_mu);
        return;
    }
    pthread_mutex_lock(&g_job_pool.dispatch_mu);
    pthread_mutex_lock(&g_job_pool.mu);
    atomic_store_explicit(&g_job_pool.shutdown, 1u, memory_order_seq_cst);
    pthread_cond_broadcast(&g_job_pool.cv_work);
    pthread_mutex_unlock(&g_job_pool.mu);
    for (uint32_t i = 0u; i < g_job_pool.worker_count; ++i) {
        pthread_join(g_job_pool.threads[i], NULL);
    }
    pthread_mutex_unlock(&g_job_pool.dispatch_mu);
    pthread_cond_destroy(&g_job_pool.cv_work);
    pthread_mutex_destroy(&g_job_pool.mu);
    pthread_mutex_destroy(&g_job_pool.dispatch_mu);
    g_job_pool.worker_count = 0u;
    g_job_pool.initialized  = 0;
    pthread_mutex_unlock(&g_pool_init_mu);
}

uint32_t stolas_job_pool_worker_count(void) {
    return g_job_pool.initialized ? g_job_pool.worker_count : 0u;
}

uint32_t stolas_job_pool_thread_count(void) {
    if (g_job_pool.initialized) return g_job_pool.worker_count + 1u;
    return job_pool_desired_workers(0u) + 1u;
}

uint32_t stolas_job_pool_sleeping_count(void) {
    return g_job_pool.initialized
        ? atomic_load_explicit(&g_job_pool.sleeping, memory_order_acquire)
        : 0u;
}

static void job_pool_dispatch_impl(
    StolasJobFn     fn,
    StolasWorkJobFn work_fn,
    uint32_t        use_work_sig,
    void*           job_ctx,
    uint32_t        item_count,
    uint32_t        grain_size,
    uint32_t        requested_threads
) {
    if (item_count == 0u || (!fn && !work_fn)) return;
    if (g_tls_in_worker != 0u || requested_threads == 1u ||
        (grain_size > 0u && item_count <= grain_size) ||
        (grain_size == 0u && item_count <= 1u)) {
        if (use_work_sig) work_fn(0u, item_count, 0u, job_ctx);
        else fn(job_ctx, 0u, item_count, 0u);
        return;
    }

    if (!g_job_pool.initialized) stolas_job_pool_init();

    pthread_mutex_lock(&g_job_pool.dispatch_mu);
    uint32_t avail_bg = g_job_pool.worker_count;
    uint32_t max_total = avail_bg + 1u;
    uint32_t target_threads = (requested_threads == 0u || requested_threads > max_total)
        ? max_total
        : requested_threads;
    if (grain_size > 0u) {
        uint32_t max_useful = (item_count + grain_size - 1u) / grain_size;
        if (target_threads > max_useful) target_threads = max_useful;
    }

    if (target_threads <= 1u || avail_bg == 0u) {
        pthread_mutex_unlock(&g_job_pool.dispatch_mu);
        if (grain_size == 0u) {
            if (use_work_sig) work_fn(0u, item_count, 0u, job_ctx);
            else fn(job_ctx, 0u, item_count, 0u);
            return;
        }
        const uint64_t cnt = (uint64_t)item_count;
        const uint64_t st  = (uint64_t)grain_size;
        for (uint64_t i = 0ULL; i < cnt; i += st) {
            const uint64_t end = (i + st < cnt) ? (i + st) : cnt;
            if (use_work_sig) work_fn((uint32_t)i, (uint32_t)end, 0u, job_ctx);
            else fn(job_ctx, (uint32_t)i, (uint32_t)end, 0u);
        }
        return;
    }

    const uint32_t active_bg = target_threads - 1u;
    g_job_pool.fn              = fn;
    g_job_pool.work_fn         = work_fn;
    g_job_pool.use_work_sig    = use_work_sig;
    g_job_pool.ctx             = job_ctx;
    g_job_pool.item_count      = item_count;
    g_job_pool.grain_size      = grain_size;
    g_job_pool.active_bg_limit = active_bg;
    atomic_store_explicit(&g_job_pool.next_item, 0ULL, memory_order_relaxed);
    atomic_store_explicit(&g_job_pool.active_workers, avail_bg, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_job_pool.generation, 1u, memory_order_seq_cst);
    if (atomic_load_explicit(&g_job_pool.sleeping, memory_order_seq_cst) > 0u) {
        pthread_mutex_lock(&g_job_pool.mu);
        pthread_cond_broadcast(&g_job_pool.cv_work);
        pthread_mutex_unlock(&g_job_pool.mu);
    }

    /* Main thread participates as worker 0 for zero wasted latency */
    g_tls_in_worker = 1u;
    const uint64_t cnt = (uint64_t)item_count;
    if (grain_size == 0u) {
        const uint64_t nthr = (uint64_t)active_bg + 1ULL;
        const uint64_t end  = cnt / nthr;
        if (end > 0ULL) job_pool_invoke(0u, (uint32_t)end, 0u);
    } else {
        const uint64_t st = (uint64_t)grain_size;
        for (;;) {
            const uint64_t begin = atomic_fetch_add_explicit(&g_job_pool.next_item, st, memory_order_relaxed);
            if (begin >= cnt) break;
            uint64_t end = begin + st;
            if (end > cnt) end = cnt;
            job_pool_invoke((uint32_t)begin, (uint32_t)end, 0u);
        }
    }
    g_tls_in_worker = 0u;
    while (atomic_load_explicit(&g_job_pool.active_workers, memory_order_acquire) > 0u) {
        stolas_cpu_pause();
    }
    pthread_mutex_unlock(&g_job_pool.dispatch_mu);
}

void stolas_job_pool_dispatch(void* job_fn_ptr, void* job_ctx, uint32_t item_count, uint32_t grain_size) {
    if (!job_fn_ptr || item_count == 0u) return;
    StolasJobFn fn = NULL;
    memcpy(&fn, &job_fn_ptr, sizeof(fn));
    job_pool_dispatch_impl(fn, NULL, 0u, job_ctx, item_count, grain_size, 0u);
}

void stolas_work_pool_dispatch(
    StolasWorkJobFn fn,
    void*           ctx,
    uint32_t        item_count,
    uint32_t        grain_size,
    uint32_t        requested_threads
) {
    if (!fn || item_count == 0u) return;
    const uint32_t eff_grain = grain_size == 0u ? 1u : grain_size;
    job_pool_dispatch_impl(NULL, fn, 1u, ctx, item_count, eff_grain, requested_threads);
}

#else

#ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
#endif
#include "stolas_jobs.h"
#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define JOB_POOL_MAX_WORKERS STOLAS_JOB_POOL_MAX_WORKERS
#define JOB_POOL_MAX_THREADS STOLAS_JOB_POOL_MAX_THREADS

STOLAS_STATIC_ASSERT(JOB_POOL_MAX_WORKERS == 63u, "JobPool must support 63 background workers");
STOLAS_STATIC_ASSERT(JOB_POOL_MAX_THREADS == JOB_POOL_MAX_WORKERS + 1u, "JobPool max threads mismatch");

#if defined(_MSC_VER) && !defined(__clang__)
  #define STOLAS_TLS __declspec(thread)
#else
  #define STOLAS_TLS _Thread_local
#endif

#if defined(_MSC_VER)
  #pragma warning(push)
  #pragma warning(disable: 4324)
#endif
typedef struct StolasJobPoolWin32 {
    CRITICAL_SECTION dispatch_mu;
    CRITICAL_SECTION mu;
    CONDITION_VARIABLE cv_work;
    HANDLE           threads[JOB_POOL_MAX_WORKERS];
    uint32_t         worker_count;
    LONG             initialized;
    STOLAS_ALIGN(64) StolasJobFn     fn;
    StolasWorkJobFn  work_fn;
    void*            ctx;
    uint32_t         item_count;
    uint32_t         grain_size;
    uint32_t         active_bg_limit;
    uint32_t         use_work_sig;
    volatile LONG    shutdown;
    volatile LONG    generation;
    STOLAS_ALIGN(64) volatile LONG   sleeping;
    STOLAS_ALIGN(64) volatile LONG64 next_item;
    STOLAS_ALIGN(64) volatile LONG   active_workers;
} StolasJobPoolWin32;
#if defined(_MSC_VER)
  #pragma warning(pop)
#endif

STOLAS_STATIC_ASSERT(offsetof(StolasJobPoolWin32, fn) % 64u == 0u, "Win32 JobPool broadcast line must be 64B aligned");
STOLAS_STATIC_ASSERT(offsetof(StolasJobPoolWin32, sleeping) % 64u == 0u, "Win32 JobPool sleeping line must be 64B aligned");
STOLAS_STATIC_ASSERT(offsetof(StolasJobPoolWin32, next_item) % 64u == 0u, "Win32 JobPool next_item line must be 64B aligned");
STOLAS_STATIC_ASSERT(offsetof(StolasJobPoolWin32, active_workers) % 64u == 0u, "Win32 JobPool active_workers line must be 64B aligned");

static StolasJobPoolWin32 g_job_pool;
static INIT_ONCE          g_pool_init_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION   g_pool_init_mu;
static STOLAS_TLS uint32_t g_tls_in_worker = 0u;

static BOOL CALLBACK init_pool_lock_once(PINIT_ONCE once, PVOID param, PVOID* ctx) {
    (void)once; (void)param; (void)ctx;
    InitializeCriticalSection(&g_pool_init_mu);
    return TRUE;
}

static void lock_pool_init(void) {
    (void)InitOnceExecuteOnce(&g_pool_init_once, init_pool_lock_once, NULL, NULL);
    EnterCriticalSection(&g_pool_init_mu);
}

static uint32_t job_pool_desired_workers(uint32_t max_threads_arg) {
    if (max_threads_arg > 0u) {
        if (max_threads_arg <= 1u) return 0u;
        if (max_threads_arg >= JOB_POOL_MAX_THREADS) return JOB_POOL_MAX_WORKERS;
        return max_threads_arg - 1u;
    }
    char* env = NULL;
#if defined(_MSC_VER)
    size_t env_len = 0u;
    if (_dupenv_s(&env, &env_len, "STOLAS_MAX_THREADS") != 0) env = NULL;
#else
    const char* env_ro = getenv("STOLAS_MAX_THREADS");
    if (env_ro && env_ro[0] != '\0') env = _strdup(env_ro);
#endif
    if (env && env[0] != '\0') {
        errno = 0;
        char* end = NULL;
        long parsed = strtol(env, &end, 10);
        if (end != env && *end == '\0') {
            free(env);
            if (errno == ERANGE) {
                return (parsed == LONG_MAX) ? JOB_POOL_MAX_WORKERS : 0u;
            }
            if (parsed <= 1L) return 0u;
            if (parsed >= (long)JOB_POOL_MAX_THREADS) return JOB_POOL_MAX_WORKERS;
            return (uint32_t)(parsed - 1L);
        }
    }
    free(env);
    DWORD ncpu = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (ncpu == 0u) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        ncpu = si.dwNumberOfProcessors;
    }
    if (ncpu >= JOB_POOL_MAX_THREADS) return JOB_POOL_MAX_WORKERS;
    return (ncpu > 1u) ? (uint32_t)(ncpu - 1u) : 1u;
}

static void job_pool_invoke(uint32_t begin, uint32_t end, uint32_t wid) {
    if (g_job_pool.use_work_sig) {
        g_job_pool.work_fn(begin, end, wid, g_job_pool.ctx);
    } else {
        g_job_pool.fn(g_job_pool.ctx, begin, end, wid);
    }
}

static DWORD WINAPI job_pool_worker_win32(LPVOID arg) {
    const uint32_t wid = (uint32_t)(uintptr_t)arg;
    LONG seen_gen = 0;
    g_tls_in_worker = 1u;
    for (;;) {
        LONG g = InterlockedCompareExchange(&g_job_pool.generation, 0, 0);
        if (g == seen_gen) {
            for (uint32_t spin = 0u; spin < 2048u; ++spin) {
                YieldProcessor();
                g = InterlockedCompareExchange(&g_job_pool.generation, 0, 0);
                if (g != seen_gen || InterlockedCompareExchange(&g_job_pool.shutdown, 0, 0) != 0) break;
            }
            if (g == seen_gen) {
                if (InterlockedCompareExchange(&g_job_pool.shutdown, 0, 0) != 0) break;
                EnterCriticalSection(&g_job_pool.mu);
                (void)InterlockedIncrement(&g_job_pool.sleeping);
                while (InterlockedCompareExchange(&g_job_pool.shutdown, 0, 0) == 0 &&
                       InterlockedCompareExchange(&g_job_pool.generation, 0, 0) == seen_gen) {
                    (void)SleepConditionVariableCS(&g_job_pool.cv_work, &g_job_pool.mu, INFINITE);
                }
                (void)InterlockedDecrement(&g_job_pool.sleeping);
                LeaveCriticalSection(&g_job_pool.mu);
                if (InterlockedCompareExchange(&g_job_pool.shutdown, 0, 0) != 0) break;
                g = InterlockedCompareExchange(&g_job_pool.generation, 0, 0);
                if (g == seen_gen) continue;
            }
        }
        if (InterlockedCompareExchange(&g_job_pool.shutdown, 0, 0) != 0) break;
        seen_gen = g;

        if (wid <= g_job_pool.active_bg_limit) {
            const uint64_t cnt   = (uint64_t)g_job_pool.item_count;
            const uint32_t grain = g_job_pool.grain_size;
            if (grain == 0u) {
                const uint64_t nthr  = (uint64_t)g_job_pool.active_bg_limit + 1ULL;
                const uint64_t begin = (cnt * (uint64_t)wid) / nthr;
                const uint64_t end   = (cnt * (uint64_t)(wid + 1u)) / nthr;
                if (begin < end) job_pool_invoke((uint32_t)begin, (uint32_t)end, wid);
            } else {
                const LONG64 st = (LONG64)grain;
                for (;;) {
                    const LONG64 begin_s = InterlockedExchangeAdd64(&g_job_pool.next_item, st);
                    if (begin_s < 0 || (uint64_t)begin_s >= cnt) break;
                    const uint64_t begin = (uint64_t)begin_s;
                    uint64_t end = begin + (uint64_t)grain;
                    if (end > cnt) end = cnt;
                    job_pool_invoke((uint32_t)begin, (uint32_t)end, wid);
                }
            }
        }
        MemoryBarrier();
        (void)InterlockedDecrement(&g_job_pool.active_workers);
    }
    g_tls_in_worker = 0u;
    return 0;
}

int32_t stolas_job_pool_init_with_threads(uint32_t max_threads) {
    lock_pool_init();
    if (g_job_pool.initialized) {
        LeaveCriticalSection(&g_pool_init_mu);
        return STOLAS_OK;
    }
    memset(&g_job_pool, 0, sizeof(g_job_pool));
    InitializeCriticalSection(&g_job_pool.dispatch_mu);
    InitializeCriticalSection(&g_job_pool.mu);
    InitializeConditionVariable(&g_job_pool.cv_work);

    const uint32_t want = job_pool_desired_workers(max_threads);
    uint32_t created = 0u;
    for (uint32_t i = 0u; i < want; ++i) {
        HANDLE h = CreateThread(NULL, 0, job_pool_worker_win32, (LPVOID)(uintptr_t)(created + 1u), 0, NULL);
        if (h != NULL) {
            g_job_pool.threads[created++] = h;
        }
    }
    g_job_pool.worker_count = created;
    (void)InterlockedExchange(&g_job_pool.initialized, 1);
    LeaveCriticalSection(&g_pool_init_mu);
    return STOLAS_OK;
}

void stolas_job_pool_init(void) {
    (void)stolas_job_pool_init_with_threads(0u);
}

void stolas_job_pool_shutdown(void) {
    lock_pool_init();
    if (!g_job_pool.initialized) {
        LeaveCriticalSection(&g_pool_init_mu);
        return;
    }
    EnterCriticalSection(&g_job_pool.dispatch_mu);
    EnterCriticalSection(&g_job_pool.mu);
    (void)InterlockedExchange(&g_job_pool.shutdown, 1);
    WakeAllConditionVariable(&g_job_pool.cv_work);
    LeaveCriticalSection(&g_job_pool.mu);
    for (uint32_t i = 0u; i < g_job_pool.worker_count; ++i) {
        (void)WaitForSingleObject(g_job_pool.threads[i], INFINITE);
        (void)CloseHandle(g_job_pool.threads[i]);
        g_job_pool.threads[i] = NULL;
    }
    LeaveCriticalSection(&g_job_pool.dispatch_mu);
    DeleteCriticalSection(&g_job_pool.mu);
    DeleteCriticalSection(&g_job_pool.dispatch_mu);
    g_job_pool.worker_count = 0u;
    (void)InterlockedExchange(&g_job_pool.initialized, 0);
    LeaveCriticalSection(&g_pool_init_mu);
}

uint32_t stolas_job_pool_worker_count(void) {
    return (InterlockedCompareExchange(&g_job_pool.initialized, 0, 0) != 0) ? g_job_pool.worker_count : 0u;
}

uint32_t stolas_job_pool_thread_count(void) {
    if (InterlockedCompareExchange(&g_job_pool.initialized, 0, 0) != 0) return g_job_pool.worker_count + 1u;
    return job_pool_desired_workers(0u) + 1u;
}

uint32_t stolas_job_pool_sleeping_count(void) {
    return (InterlockedCompareExchange(&g_job_pool.initialized, 0, 0) != 0)
        ? (uint32_t)InterlockedCompareExchange(&g_job_pool.sleeping, 0, 0)
        : 0u;
}

static void job_pool_dispatch_impl(
    StolasJobFn     fn,
    StolasWorkJobFn work_fn,
    uint32_t        use_work_sig,
    void*           job_ctx,
    uint32_t        item_count,
    uint32_t        grain_size,
    uint32_t        requested_threads
) {
    if (item_count == 0u || (!fn && !work_fn)) return;
    if (g_tls_in_worker != 0u || requested_threads == 1u ||
        (grain_size > 0u && item_count <= grain_size) ||
        (grain_size == 0u && item_count <= 1u)) {
        if (use_work_sig) work_fn(0u, item_count, 0u, job_ctx);
        else fn(job_ctx, 0u, item_count, 0u);
        return;
    }

    if (InterlockedCompareExchange(&g_job_pool.initialized, 0, 0) == 0) stolas_job_pool_init();

    EnterCriticalSection(&g_job_pool.dispatch_mu);
    const uint32_t avail_bg = g_job_pool.worker_count;
    const uint32_t max_total = avail_bg + 1u;
    uint32_t target_threads = (requested_threads == 0u || requested_threads > max_total)
        ? max_total
        : requested_threads;
    if (grain_size > 0u) {
        const uint32_t max_useful = (item_count + grain_size - 1u) / grain_size;
        if (target_threads > max_useful) target_threads = max_useful;
    }

    if (target_threads <= 1u || avail_bg == 0u) {
        LeaveCriticalSection(&g_job_pool.dispatch_mu);
        if (grain_size == 0u) {
            if (use_work_sig) work_fn(0u, item_count, 0u, job_ctx);
            else fn(job_ctx, 0u, item_count, 0u);
            return;
        }
        const uint64_t cnt = (uint64_t)item_count;
        const uint64_t st  = (uint64_t)grain_size;
        for (uint64_t i = 0ULL; i < cnt; i += st) {
            const uint64_t end = (i + st < cnt) ? (i + st) : cnt;
            if (use_work_sig) work_fn((uint32_t)i, (uint32_t)end, 0u, job_ctx);
            else fn(job_ctx, (uint32_t)i, (uint32_t)end, 0u);
        }
        return;
    }

    const uint32_t active_bg = target_threads - 1u;
    g_job_pool.fn              = fn;
    g_job_pool.work_fn         = work_fn;
    g_job_pool.use_work_sig    = use_work_sig;
    g_job_pool.ctx             = job_ctx;
    g_job_pool.item_count      = item_count;
    g_job_pool.grain_size      = grain_size;
    g_job_pool.active_bg_limit = active_bg;
    (void)InterlockedExchange64(&g_job_pool.next_item, 0);
    (void)InterlockedExchange(&g_job_pool.active_workers, (LONG)avail_bg);
    (void)InterlockedIncrement(&g_job_pool.generation);
    if (InterlockedCompareExchange(&g_job_pool.sleeping, 0, 0) > 0) {
        EnterCriticalSection(&g_job_pool.mu);
        WakeAllConditionVariable(&g_job_pool.cv_work);
        LeaveCriticalSection(&g_job_pool.mu);
    }

    g_tls_in_worker = 1u;
    const uint64_t cnt = (uint64_t)item_count;
    if (grain_size == 0u) {
        const uint64_t nthr = (uint64_t)active_bg + 1ULL;
        const uint64_t end  = cnt / nthr;
        if (end > 0ULL) job_pool_invoke(0u, (uint32_t)end, 0u);
    } else {
        const LONG64 st = (LONG64)grain_size;
        for (;;) {
            const LONG64 begin_s = InterlockedExchangeAdd64(&g_job_pool.next_item, st);
            if (begin_s < 0 || (uint64_t)begin_s >= cnt) break;
            const uint64_t begin = (uint64_t)begin_s;
            uint64_t end = begin + (uint64_t)grain_size;
            if (end > cnt) end = cnt;
            job_pool_invoke((uint32_t)begin, (uint32_t)end, 0u);
        }
    }
    g_tls_in_worker = 0u;
    while (InterlockedCompareExchange(&g_job_pool.active_workers, 0, 0) > 0) {
        YieldProcessor();
    }
    MemoryBarrier();
    LeaveCriticalSection(&g_job_pool.dispatch_mu);
}

void stolas_job_pool_dispatch(void* job_fn_ptr, void* job_ctx, uint32_t item_count, uint32_t grain_size) {
    if (!job_fn_ptr || item_count == 0u) return;
    StolasJobFn fn = NULL;
    memcpy(&fn, &job_fn_ptr, sizeof(fn));
    job_pool_dispatch_impl(fn, NULL, 0u, job_ctx, item_count, grain_size, 0u);
}

void stolas_work_pool_dispatch(StolasWorkJobFn fn, void* ctx, uint32_t item_count, uint32_t grain_size, uint32_t req) {
    if (!fn || item_count == 0u) return;
    const uint32_t eff_grain = grain_size == 0u ? 1u : grain_size;
    job_pool_dispatch_impl(NULL, fn, 1u, ctx, item_count, eff_grain, req);
}

#endif /* !_WIN32 */
