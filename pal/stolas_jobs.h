#ifndef STOLAS_JOBS_H
#define STOLAS_JOBS_H

#include "stolas_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Lock-free atomic work-stealing thread pool with spin-then-park Dekker wakeup.
 * Supports up to 64 threads (63 background workers + calling thread = worker 0).
 * Optional STOLAS_MAX_THREADS env var clamps total threads to [1, 64].
 * Recursive-safe: nested dispatches from inside a worker execute inline on the caller.
 */
#define STOLAS_JOB_POOL_MAX_WORKERS 63u
#define STOLAS_JOB_POOL_MAX_THREADS 64u

/* Initializes the global pool (max_threads == 0 uses STOLAS_MAX_THREADS or CPU count). */
int32_t  stolas_job_pool_init_with_threads(uint32_t max_threads);
void     stolas_job_pool_init(void);
void     stolas_job_pool_shutdown(void);
uint32_t stolas_job_pool_worker_count(void);
uint32_t stolas_job_pool_thread_count(void);
uint32_t stolas_job_pool_sleeping_count(void);

/* 4-argument C-ABI dispatch: fn(ctx, begin, end, worker_id). */
void stolas_job_pool_dispatch(
    void*    job_fn_ptr,
    void*    job_ctx,
    uint32_t item_count,
    uint32_t grain_size
);

/* 5-argument strip/work-pool dispatch: fn(start, end, worker_id, ctx) with per-call thread cap. */
void stolas_work_pool_dispatch(
    StolasWorkJobFn fn,
    void*           ctx,
    uint32_t        item_count,
    uint32_t        grain_size,
    uint32_t        requested_threads
);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_JOBS_H */
