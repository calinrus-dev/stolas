#ifndef STOLAS_OS_H
#define STOLAS_OS_H

#include "stolas_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Universal C11 OS, Memory, Refcounted CoW Buffer, DLPack v1.0, File/Stream I/O,
 * Async Stage Thread & Bounded MPMC Queue layer shared across Stolas consumers.
 */

/* 64-byte+ aligned allocation */
void*    stolas_alloc_aligned(uint64_t byte_size, uint64_t alignment);
void*    stolas_alloc_zeroed(uint64_t byte_size, uint64_t alignment);
void     stolas_free_aligned(void* ptr);

/* Monotonic clock, CPU count, peak RSS (KiB), stderr & clean exit */
uint64_t stolas_time_ns(void);
uint32_t stolas_cpu_count(void);
uint64_t stolas_peak_rss_kb(void);
void     stolas_write_stderr(const uint8_t* data, uint64_t len);
void     stolas_exit(int32_t code);

/* Atomic refcounted 64B-aligned CoW buffer handle (opaque StolasBufferBlock*) */
void*    stolas_buf_alloc(uint64_t byte_size, uint64_t alignment, uint32_t zero_init);
void     stolas_buf_retain(void* handle);
void     stolas_buf_release(void* handle);
int64_t  stolas_buf_refcount(void* handle);
uint8_t* stolas_buf_data(void* handle);
uint64_t stolas_buf_size(void* handle);

/* Official DLPack v1.0 zero-copy managed tensor export */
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
);
void stolas_dlpack_consume_and_release(StolasDLManagedTensorVersioned* tensor);

/* Safe zero-copy mmap reader (falls back to buffered read on pipes/empty files) */
int32_t  stolas_file_read_open(
    const char* path,
    uint8_t**   out_data,
    uint64_t*   out_size,
    uint32_t*   out_is_mmap
);
void     stolas_file_read_close(uint8_t* data, uint64_t size, uint32_t is_mmap);

/* Atomic one-shot 4 MiB chunked file write & streaming 4 MiB buffered file writer */
int32_t  stolas_file_write_all(const char* path, const uint8_t* data, uint64_t size);
void*    stolas_writer_open(const char* path);
int32_t  stolas_writer_write(void* writer, const uint8_t* data, uint64_t len);
int32_t  stolas_writer_flush(void* writer);
int32_t  stolas_writer_close(void* writer);

/* Dedicated async pipeline stage thread & bounded MPMC ring queue */
void*    stolas_thread_spawn(StolasThreadFn fn, void* ctx);
void     stolas_thread_join(void* thread_handle);

void*    stolas_queue_create(uint32_t capacity);
int32_t  stolas_queue_push(void* queue, void* item);
int32_t  stolas_queue_pop(void* queue, void** out_item);
void     stolas_queue_close(void* queue);
void     stolas_queue_destroy(void* queue);

/* Streaming pipe / stdin reader & async-signal-safe stop */
void     stolas_install_signal_handlers(void);
int32_t  stolas_signal_stop_requested(void);
void     stolas_signal_reset(void);
int32_t  stolas_stream_open_read(const char* path, int32_t* out_fd);
int64_t  stolas_stream_read_exact(int32_t fd, uint8_t* dst, int64_t nbytes);
void     stolas_stream_close_read(int32_t fd);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_OS_H */
