#include "stolas_vk_alloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct MockVkBackend {
    uint64_t next_handle;
    uint32_t live_blocks;
    uint64_t live_bytes;
} MockVkBackend;

static int32_t mock_alloc(void* ctx, uint32_t mem_type, uint64_t sz, uint32_t bda, uint64_t* out_h) {
    (void)mem_type; (void)bda;
    MockVkBackend* m = (MockVkBackend*)ctx;
    void* mem = calloc(1u, (size_t)sz);
    if (!mem) return -1;
    m->next_handle++;
    m->live_blocks++;
    m->live_bytes += sz;
    *out_h = (uint64_t)(uintptr_t)mem;
    return 0;
}

static void mock_free(void* ctx, uint64_t h) {
    MockVkBackend* m = (MockVkBackend*)ctx;
    if (h) {
        free((void*)(uintptr_t)h);
        if (m->live_blocks > 0u) m->live_blocks--;
    }
}

static int32_t mock_map(void* ctx, uint64_t h, uint64_t sz, void** out_ptr) {
    (void)ctx; (void)sz;
    *out_ptr = (void*)(uintptr_t)h;
    return 0;
}

static void mock_unmap(void* ctx, uint64_t h) { (void)ctx; (void)h; }

static uint32_t xorshift32(uint32_t* s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

int main(void) {
    MockVkBackend mock = { 0u, 0u, 0u };
    StolasVkMemBackend bk = { mock_alloc, mock_free, mock_map, mock_unmap, &mock };
    StolasVramAllocator alloc;
    if (stolas_vram_init(&alloc, &bk, 4ULL * 1024ULL * 1024ULL, 2ULL * 1024ULL * 1024ULL) != 0) {
        fprintf(stderr, "FAIL: stolas_vram_init\n");
        return 1;
    }

    uint32_t rng = 0x5701A501u;
    StolasVramAlloc live[128];
    uint32_t live_cnt = 0u;
    uint32_t total_allocs = 0u, total_frees = 0u;

    for (uint32_t cyc = 0u; cyc < 50u; ++cyc) {
        for (uint32_t i = 0u; i < 128u; ++i) {
            uint64_t sz = 256ULL + (uint64_t)(xorshift32(&rng) % (64u * 1024u));
            uint64_t align = 256ULL << (xorshift32(&rng) % 5u);
            uint32_t cls = xorshift32(&rng) % STOLAS_VRAM_CLASS_COUNT;
            uint32_t fl = (cls == STOLAS_VRAM_CLASS_LINEAR_HOST) ? STOLAS_VRAM_ALLOC_FLAG_HOST_VIS : STOLAS_VRAM_ALLOC_FLAG_BDA;
            if (stolas_vram_alloc(&alloc, 0u, cls, sz, align, fl, &live[live_cnt]) != 0) {
                fprintf(stderr, "FAIL: alloc cyc=%u i=%u\n", cyc, i);
                return 1;
            }
            if ((live[live_cnt].offset & (align - 1ULL)) != 0ULL) {
                fprintf(stderr, "FAIL: alignment mismatch\n");
                return 1;
            }
            live_cnt++;
            total_allocs++;
        }
        if (stolas_vram_validate(&alloc) != 0) {
            fprintf(stderr, "FAIL: validate mid-cycle %u\n", cyc);
            return 1;
        }
        while (live_cnt > 0u) {
            uint32_t idx = xorshift32(&rng) % live_cnt;
            stolas_vram_free(&alloc, &live[idx]);
            live[idx] = live[--live_cnt];
            total_frees++;
        }
        (void)stolas_vram_trim(&alloc);
    }

    uint64_t tr_mem = 0ULL;
    if (stolas_vram_transient_ensure(&alloc, 0u, 512ULL * 1024ULL, 0u, &tr_mem) != 0 || tr_mem == 0ULL) {
        fprintf(stderr, "FAIL: transient_ensure\n");
        return 1;
    }
    stolas_vram_transient_release(&alloc);

    StolasVramStats st;
    stolas_vram_get_stats(&alloc, &st);
    stolas_vram_destroy(&alloc);

    if (st.active_allocations != 0u || mock.live_blocks != 0u) {
        fprintf(stderr, "FAIL: leaks active=%u blocks=%u\n", st.active_allocations, mock.live_blocks);
        return 1;
    }
    printf("PASS STOLAS_TLSF | 50-cycle churn verified | allocs=%u frees=%u peak=%.2f MiB | 0 leaks\n",
           total_allocs, total_frees, (double)st.peak_used_bytes / (1024.0 * 1024.0));
    return 0;
}
