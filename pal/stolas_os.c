#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
  #define _DARWIN_C_SOURCE
#endif

#include "stolas_os.h"
#include "stolas_jobs.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  #include <malloc.h>
  #include <stdio.h>
#else
  #include <fcntl.h>
  #include <pthread.h>
  #include <stdatomic.h>
  #include <sys/mman.h>
  #include <sys/resource.h>
  #include <sys/stat.h>
  #include <time.h>
  #include <unistd.h>
#endif

#define STOLAS_WRITE_CHUNK_BYTES (4u * 1024u * 1024u)

/* ---------- Aligned Allocation ---------- */

static uint64_t stolas_sanitize_align(uint64_t alignment) {
    uint64_t a = alignment < 64u ? 64u : alignment;
    if ((a & (a - 1u)) != 0u) {
        uint64_t p = 64u;
        while (p < a && p < (1ULL << 20)) p <<= 1u;
        a = p;
    }
    return a;
}

void* stolas_alloc_aligned(uint64_t byte_size, uint64_t alignment) {
    uint64_t size  = byte_size == 0u ? 1u : byte_size;
    uint64_t align = stolas_sanitize_align(alignment);
#if defined(_WIN32)
    return _aligned_malloc((size_t)size, (size_t)align);
#else
    void* ptr = NULL;
    if (posix_memalign(&ptr, (size_t)align, (size_t)size) != 0) return NULL;
    return ptr;
#endif
}

void* stolas_alloc_zeroed(uint64_t byte_size, uint64_t alignment) {
    uint64_t size = byte_size == 0u ? 1u : byte_size;
    void* ptr = stolas_alloc_aligned(size, alignment);
    if (ptr != NULL) memset(ptr, 0, (size_t)size);
    return ptr;
}

void stolas_free_aligned(void* ptr) {
    if (!ptr) return;
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}

/* ---------- Clock & System Telemetry ---------- */

uint64_t stolas_time_ns(void) {
#if defined(_WIN32)
    LARGE_INTEGER freq, now;
    if (!QueryPerformanceFrequency(&freq) || freq.QuadPart <= 0) return 0u;
    if (!QueryPerformanceCounter(&now)) return 0u;
    return (uint64_t)((now.QuadPart * 1000000000LL) / freq.QuadPart);
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0u;
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}

uint32_t stolas_cpu_count(void) {
#if defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uint32_t n = (uint32_t)si.dwNumberOfProcessors;
    if (n < 1u) return 1u;
    return (n > STOLAS_JOB_POOL_MAX_THREADS) ? STOLAS_JOB_POOL_MAX_THREADS : n;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1L) return 1u;
    if (n > (long)STOLAS_JOB_POOL_MAX_THREADS) return STOLAS_JOB_POOL_MAX_THREADS;
    return (uint32_t)n;
#endif
}

uint64_t stolas_peak_rss_kb(void) {
#if defined(_WIN32)
    return 0u;
#else
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0) return 0u;
    if (ru.ru_maxrss <= 0) return 0u;
#if defined(__APPLE__)
    return (uint64_t)ru.ru_maxrss / 1024u;
#else
    return (uint64_t)ru.ru_maxrss;
#endif
#endif
}

void stolas_write_stderr(const uint8_t* data, uint64_t len) {
    if (!data || len == 0u) return;
#if defined(_WIN32)
    (void)fwrite(data, 1u, (size_t)len, stderr);
#else
    uint64_t off = 0u;
    while (off < len) {
        ssize_t w = write(STDERR_FILENO, data + off, (size_t)(len - off));
        if (w > 0) off += (uint64_t)w;
        else if (w < 0 && errno == EINTR) continue;
        else break;
    }
#endif
}

void stolas_exit(int32_t code) {
    stolas_job_pool_shutdown();
    exit((int)code);
}

/* ---------- Atomic Refcounted 64B-Aligned CoW Buffer ---------- */

typedef struct StolasBufferBlock {
#if defined(_WIN32)
    volatile LONG64     refcount;
#else
    atomic_int_fast64_t refcount;
#endif
    uint64_t            size;
    uint64_t            alignment;
    uint8_t*            data;
} StolasBufferBlock;

void* stolas_buf_alloc(uint64_t byte_size, uint64_t alignment, uint32_t zero_init) {
    StolasBufferBlock* blk = (StolasBufferBlock*)malloc(sizeof(StolasBufferBlock));
    if (!blk) return NULL;
    uint64_t align = stolas_sanitize_align(alignment);
    uint8_t* mem = zero_init
        ? (uint8_t*)stolas_alloc_zeroed(byte_size, align)
        : (uint8_t*)stolas_alloc_aligned(byte_size, align);
    if (!mem) {
        free(blk);
        return NULL;
    }
#if defined(_WIN32)
    blk->refcount = 1;
#else
    atomic_init(&blk->refcount, 1);
#endif
    blk->size      = byte_size;
    blk->alignment = align;
    blk->data      = mem;
    return blk;
}

void stolas_buf_retain(void* handle) {
    if (!handle) return;
    StolasBufferBlock* blk = (StolasBufferBlock*)handle;
#if defined(_WIN32)
    InterlockedIncrement64(&blk->refcount);
#else
    atomic_fetch_add_explicit(&blk->refcount, 1, memory_order_relaxed);
#endif
}

void stolas_buf_release(void* handle) {
    if (!handle) return;
    StolasBufferBlock* blk = (StolasBufferBlock*)handle;
#if defined(_WIN32)
    if (InterlockedDecrement64(&blk->refcount) == 0) {
        stolas_free_aligned(blk->data);
        free(blk);
    }
#else
    int64_t prev = atomic_fetch_sub_explicit(&blk->refcount, 1, memory_order_acq_rel);
    if (prev == 1) {
        stolas_free_aligned(blk->data);
        free(blk);
    }
#endif
}

int64_t stolas_buf_refcount(void* handle) {
    if (!handle) return 0;
    StolasBufferBlock* blk = (StolasBufferBlock*)handle;
#if defined(_WIN32)
    return (int64_t)InterlockedCompareExchange64(&blk->refcount, 0, 0);
#else
    return atomic_load_explicit(&blk->refcount, memory_order_acquire);
#endif
}

uint8_t* stolas_buf_data(void* handle) {
    return handle ? ((StolasBufferBlock*)handle)->data : NULL;
}

uint64_t stolas_buf_size(void* handle) {
    return handle ? ((StolasBufferBlock*)handle)->size : 0u;
}

/* ---------- Official DLPack v1.0 Zero-Copy Export ---------- */

static void stolas_dlpack_deleter(StolasDLManagedTensorVersioned* self) {
    if (!self) return;
    void* blk = self->manager_ctx;
    free(self->dl_tensor.shape);
    free(self->dl_tensor.strides);
    free(self);
    stolas_buf_release(blk);
}

StolasDLManagedTensorVersioned* stolas_dlpack_export_buffer(
    void*          buf_handle,
    uint64_t       byte_offset,
    int32_t        device_type,
    int32_t        device_id,
    uint8_t        dtype_code,
    uint8_t        dtype_bits,
    int32_t        ndim,
    const int64_t* shape,
    const int64_t* strides,
    uint64_t       flags
) {
    if (!buf_handle || ndim <= 0 || ndim > 8 || !shape || !strides) return NULL;
    StolasBufferBlock* blk = (StolasBufferBlock*)buf_handle;
    if (byte_offset > blk->size) return NULL;

    StolasDLManagedTensorVersioned* mt =
        (StolasDLManagedTensorVersioned*)calloc(1u, sizeof(StolasDLManagedTensorVersioned));
    int64_t* sh = (int64_t*)malloc((size_t)ndim * sizeof(int64_t));
    int64_t* st = (int64_t*)malloc((size_t)ndim * sizeof(int64_t));
    if (!mt || !sh || !st) {
        free(mt);
        free(sh);
        free(st);
        return NULL;
    }

    memcpy(sh, shape, (size_t)ndim * sizeof(int64_t));
    memcpy(st, strides, (size_t)ndim * sizeof(int64_t));
    stolas_buf_retain(buf_handle);

    mt->version.major          = STOLAS_DLPACK_MAJOR_VERSION;
    mt->version.minor          = STOLAS_DLPACK_MINOR_VERSION;
    mt->manager_ctx            = buf_handle;
    mt->deleter                = stolas_dlpack_deleter;
    mt->flags                  = flags;
    mt->dl_tensor.data         = blk->data;
    mt->dl_tensor.device.device_type = device_type;
    mt->dl_tensor.device.device_id   = device_id;
    mt->dl_tensor.ndim         = ndim;
    mt->dl_tensor.dtype.code   = dtype_code;
    mt->dl_tensor.dtype.bits   = dtype_bits;
    mt->dl_tensor.dtype.lanes  = 1u;
    mt->dl_tensor.shape        = sh;
    mt->dl_tensor.strides      = st;
    mt->dl_tensor.byte_offset  = byte_offset;
    return mt;
}

void stolas_dlpack_consume_and_release(StolasDLManagedTensorVersioned* tensor) {
    if (tensor && tensor->deleter) tensor->deleter(tensor);
}

/* ---------- POSIX File / Stream / Thread / MPMC Queue Implementations ---------- */

#if !defined(_WIN32)

static int32_t stolas_read_stream_to_buf(int fd, uint8_t** out_data, uint64_t* out_size) {
    size_t cap = 65536u;
    size_t len = 0u;
    uint8_t* buf = (uint8_t*)malloc(cap);
    if (!buf) return STOLAS_ERR_ALLOC;

    for (;;) {
        if (len == cap) {
            size_t next_cap = cap * 2u;
            if (next_cap < cap) { free(buf); return STOLAS_ERR_ALLOC; }
            uint8_t* grown = (uint8_t*)realloc(buf, next_cap);
            if (!grown) { free(buf); return STOLAS_ERR_ALLOC; }
            buf = grown;
            cap = next_cap;
        }
        ssize_t n = read(fd, buf + len, cap - len);
        if (n > 0) len += (size_t)n;
        else if (n == 0) break;
        else if (errno != EINTR) { free(buf); return STOLAS_ERR_IO; }
    }
    *out_data = buf;
    *out_size = (uint64_t)len;
    return STOLAS_OK;
}

int32_t stolas_file_read_open(const char* path, uint8_t** out_data, uint64_t* out_size, uint32_t* out_is_mmap) {
    if (!path || !out_data || !out_size || !out_is_mmap) return STOLAS_ERR_INVALID;
    *out_data = NULL; *out_size = 0u; *out_is_mmap = 0u;

    int is_stdin = (path[0] == '-' && path[1] == '\0');
    int fd = is_stdin ? STDIN_FILENO : open(path, O_RDONLY);
    if (fd < 0) return STOLAS_ERR_IO;

    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        if (st.st_size == 0) {
            if (!is_stdin) close(fd);
            return STOLAS_OK;
        }
        size_t sz = (size_t)st.st_size;
        void* mapped = mmap(NULL, sz, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped != MAP_FAILED) {
            (void)posix_madvise(mapped, sz, POSIX_MADV_SEQUENTIAL);
            if (!is_stdin) close(fd);
            *out_data = (uint8_t*)mapped;
            *out_size = (uint64_t)sz;
            *out_is_mmap = 1u;
            return STOLAS_OK;
        }
    }
    int32_t rc = stolas_read_stream_to_buf(fd, out_data, out_size);
    if (!is_stdin) close(fd);
    return rc;
}

void stolas_file_read_close(uint8_t* data, uint64_t size, uint32_t is_mmap) {
    if (!data) return;
    if (is_mmap != 0u) {
        if (size > 0u) munmap(data, (size_t)size);
    } else {
        free(data);
    }
}

static int32_t stolas_fd_write_all(int fd, const uint8_t* data, uint64_t len) {
    uint64_t off = 0u;
    while (off < len) {
        uint64_t rem = len - off;
        size_t chunk = rem > STOLAS_WRITE_CHUNK_BYTES ? STOLAS_WRITE_CHUNK_BYTES : (size_t)rem;
        ssize_t w = write(fd, data + off, chunk);
        if (w > 0) off += (uint64_t)w;
        else if (w < 0 && errno == EINTR) continue;
        else return STOLAS_ERR_IO;
    }
    return STOLAS_OK;
}

int32_t stolas_file_write_all(const char* path, const uint8_t* data, uint64_t size) {
    if (!path || (!data && size > 0u)) return STOLAS_ERR_INVALID;
    int is_stdout = (path[0] == '-' && path[1] == '\0');
    int fd = is_stdout ? STDOUT_FILENO : open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return STOLAS_ERR_IO;
    int32_t rc = stolas_fd_write_all(fd, data, size);
    if (!is_stdout && close(fd) != 0 && rc == STOLAS_OK) rc = STOLAS_ERR_IO;
    return rc;
}

typedef struct StolasWriter {
    int      fd;
    int      is_stdout;
    uint8_t* buf;
    uint64_t cap;
    uint64_t used;
} StolasWriter;

void* stolas_writer_open(const char* path) {
    if (!path) return NULL;
    int is_stdout = (path[0] == '-' && path[1] == '\0');
    int fd = is_stdout ? STDOUT_FILENO : open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return NULL;
    StolasWriter* w = (StolasWriter*)malloc(sizeof(StolasWriter));
    if (!w) { if (!is_stdout) close(fd); return NULL; }
    uint8_t* buf = (uint8_t*)stolas_alloc_aligned(STOLAS_WRITE_CHUNK_BYTES, 64u);
    if (!buf) { if (!is_stdout) close(fd); free(w); return NULL; }
    w->fd = fd; w->is_stdout = is_stdout; w->buf = buf;
    w->cap = STOLAS_WRITE_CHUNK_BYTES; w->used = 0u;
    return w;
}

int32_t stolas_writer_flush(void* writer) {
    if (!writer) return STOLAS_ERR_INVALID;
    StolasWriter* w = (StolasWriter*)writer;
    if (w->used == 0u) return STOLAS_OK;
    int32_t rc = stolas_fd_write_all(w->fd, w->buf, w->used);
    if (rc == STOLAS_OK) w->used = 0u;
    return rc;
}

int32_t stolas_writer_write(void* writer, const uint8_t* data, uint64_t len) {
    if (!writer || (!data && len > 0u)) return STOLAS_ERR_INVALID;
    if (len == 0u) return STOLAS_OK;
    StolasWriter* w = (StolasWriter*)writer;
    if (len >= w->cap) {
        int32_t rc = stolas_writer_flush(w);
        if (rc != STOLAS_OK) return rc;
        return stolas_fd_write_all(w->fd, data, len);
    }
    if (w->used + len > w->cap) {
        int32_t rc = stolas_writer_flush(w);
        if (rc != STOLAS_OK) return rc;
    }
    memcpy(w->buf + w->used, data, (size_t)len);
    w->used += len;
    return STOLAS_OK;
}

int32_t stolas_writer_close(void* writer) {
    if (!writer) return STOLAS_ERR_INVALID;
    StolasWriter* w = (StolasWriter*)writer;
    int32_t rc = stolas_writer_flush(w);
    if (!w->is_stdout && close(w->fd) != 0 && rc == STOLAS_OK) rc = STOLAS_ERR_IO;
    stolas_free_aligned(w->buf);
    free(w);
    return rc;
}

typedef struct StolasStageThread {
    pthread_t      tid;
    StolasThreadFn fn;
    void*          ctx;
} StolasStageThread;

static void* stolas_stage_entry(void* arg) {
    StolasStageThread* st = (StolasStageThread*)arg;
    st->fn(st->ctx);
    return NULL;
}

void* stolas_thread_spawn(StolasThreadFn fn, void* ctx) {
    if (!fn) return NULL;
    StolasStageThread* st = (StolasStageThread*)calloc(1u, sizeof(StolasStageThread));
    if (!st) return NULL;
    st->fn = fn; st->ctx = ctx;
    if (pthread_create(&st->tid, NULL, stolas_stage_entry, st) != 0) { free(st); return NULL; }
    return st;
}

void stolas_thread_join(void* thread_handle) {
    if (!thread_handle) return;
    StolasStageThread* st = (StolasStageThread*)thread_handle;
    pthread_join(st->tid, NULL);
    free(st);
}

typedef struct StolasRingQueue {
    pthread_mutex_t mu;
    pthread_cond_t  not_empty;
    pthread_cond_t  not_full;
    void**          slots;
    uint32_t        cap;
    uint32_t        head;
    uint32_t        tail;
    uint32_t        count;
    int32_t         closed;
} StolasRingQueue;

void* stolas_queue_create(uint32_t capacity) {
    uint32_t cap = capacity > 0u ? capacity : 8u;
    StolasRingQueue* q = (StolasRingQueue*)calloc(1u, sizeof(StolasRingQueue));
    if (!q) return NULL;
    q->slots = (void**)calloc(cap, sizeof(void*));
    if (!q->slots) { free(q); return NULL; }
    q->cap = cap;
    pthread_mutex_init(&q->mu, NULL);
    pthread_cond_init(&q->not_empty, NULL);
    pthread_cond_init(&q->not_full, NULL);
    return q;
}

int32_t stolas_queue_push(void* queue, void* item) {
    if (!queue) return STOLAS_ERR_INVALID;
    StolasRingQueue* q = (StolasRingQueue*)queue;
    pthread_mutex_lock(&q->mu);
    while (q->count == q->cap && !q->closed) pthread_cond_wait(&q->not_full, &q->mu);
    if (q->closed) { pthread_mutex_unlock(&q->mu); return STOLAS_ERR_IO; }
    q->slots[q->tail] = item;
    q->tail = (q->tail + 1u) % q->cap;
    q->count += 1u;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->mu);
    return STOLAS_OK;
}

int32_t stolas_queue_pop(void* queue, void** out_item) {
    if (!queue || !out_item) return STOLAS_ERR_INVALID;
    StolasRingQueue* q = (StolasRingQueue*)queue;
    pthread_mutex_lock(&q->mu);
    while (q->count == 0u && !q->closed) pthread_cond_wait(&q->not_empty, &q->mu);
    if (q->count == 0u && q->closed) {
        *out_item = NULL;
        pthread_mutex_unlock(&q->mu);
        return 0;
    }
    *out_item = q->slots[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->count -= 1u;
    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->mu);
    return 1;
}

void stolas_queue_close(void* queue) {
    if (!queue) return;
    StolasRingQueue* q = (StolasRingQueue*)queue;
    pthread_mutex_lock(&q->mu);
    q->closed = 1;
    pthread_cond_broadcast(&q->not_empty);
    pthread_cond_broadcast(&q->not_full);
    pthread_mutex_unlock(&q->mu);
}

void stolas_queue_destroy(void* queue) {
    if (!queue) return;
    StolasRingQueue* q = (StolasRingQueue*)queue;
    pthread_cond_destroy(&q->not_empty);
    pthread_cond_destroy(&q->not_full);
    pthread_mutex_destroy(&q->mu);
    free(q->slots);
    free(q);
}

static volatile sig_atomic_t g_stolas_stop = 0;
static void stolas_sig_handler(int sig) { (void)sig; g_stolas_stop = 1; }

void stolas_install_signal_handlers(void) {
    g_stolas_stop = 0;
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = stolas_sig_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
    (void)signal(SIGPIPE, SIG_IGN);
}

int32_t stolas_signal_stop_requested(void) { return g_stolas_stop ? 1 : 0; }
void    stolas_signal_reset(void) { g_stolas_stop = 0; }

int32_t stolas_stream_open_read(const char* path, int32_t* out_fd) {
    if (!out_fd) return STOLAS_ERR_INVALID;
    *out_fd = -1;
    if (!path || path[0] == '\0' || (path[0] == '-' && path[1] == '\0')) {
        *out_fd = STDIN_FILENO;
        return STOLAS_OK;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) return STOLAS_ERR_IO;
    *out_fd = (int32_t)fd;
    return STOLAS_OK;
}

int64_t stolas_stream_read_exact(int32_t fd, uint8_t* dst, int64_t nbytes) {
    if (fd < 0 || !dst || nbytes < 0) return -1;
    int64_t got = 0;
    while (got < nbytes) {
        if (g_stolas_stop) return (got == 0) ? -2 : got;
        size_t chunk = (size_t)(nbytes - got);
        if (chunk > (size_t)(16 * 1024 * 1024)) chunk = (size_t)(16 * 1024 * 1024);
        ssize_t n = read((int)fd, dst + got, chunk);
        if (n > 0) got += (int64_t)n;
        else if (n == 0) return got;
        else if (errno == EINTR) { if (g_stolas_stop) return -2; continue; }
        else return -1;
    }
    return got;
}

void stolas_stream_close_read(int32_t fd) {
    if (fd > 2) close((int)fd);
}

#else /* _WIN32 */

int32_t stolas_file_read_open(const char* path, uint8_t** out_data, uint64_t* out_size, uint32_t* out_is_mmap) {
    if (!path || !out_data || !out_size || !out_is_mmap) return STOLAS_ERR_INVALID;
    *out_data = NULL; *out_size = 0u; *out_is_mmap = 0u;
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return STOLAS_ERR_IO;
    LARGE_INTEGER li;
    if (!GetFileSizeEx(h, &li) || li.QuadPart < 0) { CloseHandle(h); return STOLAS_ERR_IO; }
    uint64_t sz = (uint64_t)li.QuadPart;
    if (sz == 0u) { CloseHandle(h); return STOLAS_OK; }
    uint8_t* buf = (uint8_t*)malloc((size_t)sz);
    if (!buf) { CloseHandle(h); return STOLAS_ERR_ALLOC; }
    uint64_t got = 0u;
    while (got < sz) {
        DWORD chunk = (sz - got > 0x10000000ULL) ? 0x10000000u : (DWORD)(sz - got);
        DWORD rd = 0u;
        if (!ReadFile(h, buf + got, chunk, &rd, NULL) || rd == 0u) { free(buf); CloseHandle(h); return STOLAS_ERR_IO; }
        got += (uint64_t)rd;
    }
    CloseHandle(h);
    *out_data = buf; *out_size = sz; *out_is_mmap = 0u;
    return STOLAS_OK;
}

void stolas_file_read_close(uint8_t* data, uint64_t size, uint32_t is_mmap) {
    (void)size; (void)is_mmap;
    free(data);
}

int32_t stolas_file_write_all(const char* path, const uint8_t* data, uint64_t size) {
    if (!path || (!data && size > 0u)) return STOLAS_ERR_INVALID;
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0u, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return STOLAS_ERR_IO;
    uint64_t off = 0u;
    while (off < size) {
        DWORD chunk = (size - off > STOLAS_WRITE_CHUNK_BYTES) ? STOLAS_WRITE_CHUNK_BYTES : (DWORD)(size - off);
        DWORD wr = 0u;
        if (!WriteFile(h, data + off, chunk, &wr, NULL) || wr == 0u) { CloseHandle(h); return STOLAS_ERR_IO; }
        off += (uint64_t)wr;
    }
    CloseHandle(h);
    return STOLAS_OK;
}

void*   stolas_writer_open(const char* path) { (void)path; return NULL; }
int32_t stolas_writer_write(void* w, const uint8_t* d, uint64_t l) { (void)w; (void)d; (void)l; return STOLAS_ERR_INVALID; }
int32_t stolas_writer_flush(void* w) { (void)w; return STOLAS_ERR_INVALID; }
int32_t stolas_writer_close(void* w) { (void)w; return STOLAS_ERR_INVALID; }
void*   stolas_thread_spawn(StolasThreadFn fn, void* ctx) { (void)fn; (void)ctx; return NULL; }
void    stolas_thread_join(void* th) { (void)th; }
void*   stolas_queue_create(uint32_t cap) { (void)cap; return NULL; }
int32_t stolas_queue_push(void* q, void* item) { (void)q; (void)item; return STOLAS_ERR_INVALID; }
int32_t stolas_queue_pop(void* q, void** out) { (void)q; (void)out; return STOLAS_ERR_INVALID; }
void    stolas_queue_close(void* q) { (void)q; }
void    stolas_queue_destroy(void* q) { (void)q; }
void    stolas_install_signal_handlers(void) {}
int32_t stolas_signal_stop_requested(void) { return 0; }
void    stolas_signal_reset(void) {}
int32_t stolas_stream_open_read(const char* p, int32_t* fd) { (void)p; if (fd) *fd = -1; return STOLAS_ERR_INVALID; }
int64_t stolas_stream_read_exact(int32_t fd, uint8_t* d, int64_t n) { (void)fd; (void)d; (void)n; return -1; }
void    stolas_stream_close_read(int32_t fd) { (void)fd; }

#endif
