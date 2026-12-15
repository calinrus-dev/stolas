#ifndef STOLAS_VK_ALLOC_H
#define STOLAS_VK_ALLOC_H

/*
 * Two-Level Segregated Fit (TLSF) GPU VRAM sub-allocator in strict C11.
 * Zero C++ / VMA dependencies; portable across Linux, macOS, Win64, Android.
 * Separates linear buffers, optimal-tiling images, and Render Graph transient
 * aliased heaps into disjoint pools to uphold Vulkan bufferImageGranularity.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STOLAS_VRAM_CLASS_LINEAR_DEV  0u
#define STOLAS_VRAM_CLASS_LINEAR_HOST 1u
#define STOLAS_VRAM_CLASS_OPTIMAL     2u
#define STOLAS_VRAM_CLASS_COUNT       3u

#define STOLAS_VRAM_MAX_MEM_TYPES   32u
#define STOLAS_VRAM_MAX_POOLS       (STOLAS_VRAM_MAX_MEM_TYPES * STOLAS_VRAM_CLASS_COUNT)

#define STOLAS_TLSF_ALIGN_SHIFT     8u
#define STOLAS_TLSF_MIN_BLOCK       (1ULL << STOLAS_TLSF_ALIGN_SHIFT) /* 256 B */
#define STOLAS_TLSF_SL_BITS         5u
#define STOLAS_TLSF_SL_COUNT        (1u << STOLAS_TLSF_SL_BITS)      /* 32    */
#define STOLAS_TLSF_FL_MAX          26u                               /* up to 128 GiB */

#define STOLAS_VRAM_ALLOC_FLAG_DEDICATED 1u
#define STOLAS_VRAM_ALLOC_FLAG_HOST_VIS  2u
#define STOLAS_VRAM_ALLOC_FLAG_BDA       4u

#define STOLAS_VRAM_DEFAULT_DEVICE_BLOCK (64ULL * 1024ULL * 1024ULL)
#define STOLAS_VRAM_DEFAULT_HOST_BLOCK   (32ULL * 1024ULL * 1024ULL)

typedef int32_t (*StolasVkMemAllocFn)(
    void*     ctx,
    uint32_t  mem_type,
    uint64_t  size_bytes,
    uint32_t  bda_enabled,
    uint64_t* out_mem_handle
);

typedef void (*StolasVkMemFreeFn)(void* ctx, uint64_t mem_handle);

typedef int32_t (*StolasVkMemMapFn)(
    void*    ctx,
    uint64_t mem_handle,
    uint64_t size_bytes,
    void**   out_mapped
);

typedef void (*StolasVkMemUnmapFn)(void* ctx, uint64_t mem_handle);

typedef struct StolasVkMemBackend {
    StolasVkMemAllocFn alloc_mem;
    StolasVkMemFreeFn  free_mem;
    StolasVkMemMapFn   map_mem;
    StolasVkMemUnmapFn unmap_mem;
    void*               ctx;
} StolasVkMemBackend;

typedef struct StolasVramAlloc {
    uint64_t device_memory;
    uint64_t offset;
    uint64_t size;
    void*    mapped;
    uint32_t pool_index;
    uint32_t block_index;
    uint32_t node_index;
    uint32_t flags;
} StolasVramAlloc;

typedef struct StolasVramStats {
    uint64_t reserved_bytes;
    uint64_t used_bytes;
    uint64_t peak_used_bytes;
    uint64_t largest_free_bytes;
    uint32_t active_allocations;
    uint32_t active_blocks;
    uint32_t free_block_count;
    uint32_t total_alloc_calls;
    uint32_t total_free_calls;
    uint32_t dedicated_allocs;
    float    fragmentation_ratio;
    uint32_t pad0;
} StolasVramStats;

typedef struct StolasVramTransientHeap {
    uint64_t device_memory;
    uint64_t capacity_bytes;
    uint32_t mem_type;
    uint32_t bda_enabled;
} StolasVramTransientHeap;

typedef struct StolasVramPool StolasVramPool;

typedef struct StolasVramAllocator {
    StolasVkMemBackend      backend;
    uint64_t                 default_device_block_bytes;
    uint64_t                 default_host_block_bytes;
    uint64_t                 peak_used_bytes;
    uint64_t                 current_used_bytes;
    uint32_t                 total_alloc_calls;
    uint32_t                 total_free_calls;
    uint32_t                 dedicated_allocs;
    uint32_t                 pad0;
    StolasVramPool*         pools[STOLAS_VRAM_MAX_POOLS];
    StolasVramTransientHeap transient;
} StolasVramAllocator;

int32_t stolas_vram_init(
    StolasVramAllocator*      alloc,
    const StolasVkMemBackend* backend,
    uint64_t                   device_block_bytes,
    uint64_t                   host_block_bytes
);

void stolas_vram_destroy(StolasVramAllocator* alloc);

int32_t stolas_vram_alloc(
    StolasVramAllocator* alloc,
    uint32_t              mem_type,
    uint32_t              resource_class,
    uint64_t              size_bytes,
    uint64_t              alignment,
    uint32_t              alloc_flags,
    StolasVramAlloc*     out
);

void stolas_vram_free(StolasVramAllocator* alloc, StolasVramAlloc* allocation);

/* Releases any super-blocks with zero active allocations back to Vulkan. */
uint32_t stolas_vram_trim(StolasVramAllocator* alloc);

/* Dedicated grow-only aliased backing heap for Render Graph transient resources. */
int32_t stolas_vram_transient_ensure(
    StolasVramAllocator* alloc,
    uint32_t              mem_type,
    uint64_t              required_bytes,
    uint32_t              bda_enabled,
    uint64_t*             out_device_memory
);

void stolas_vram_transient_release(StolasVramAllocator* alloc);

void stolas_vram_get_stats(const StolasVramAllocator* alloc, StolasVramStats* out);

/* Debug/test invariant verifier: returns 0 iff every TLSF bitmap & physical chain is consistent. */
int32_t stolas_vram_validate(const StolasVramAllocator* alloc);

#ifdef __cplusplus
}
#endif

#endif /* STOLAS_VK_ALLOC_H */
