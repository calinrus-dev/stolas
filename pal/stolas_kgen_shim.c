#if defined(STOLAS_WIN64_FREESTANDING_DLL) || defined(MALPHAS_WIN64_FREESTANDING_DLL)

#include <stddef.h>
#include <stdint.h>

/*
 * Freestanding Win64 COFF runtime shim for cross-linked Mojo shared libraries
 * (/NOENTRY, zero CRT/ucrtbase dependency, zero Windows SDK headers required).
 */
int _fltused = 0;

void* memcpy(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    for (size_t i = 0u; i < n; ++i) d[i] = s[i];
    return dst;
}

void* memmove(void* dst, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    if (d < s) {
        for (size_t i = 0u; i < n; ++i) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0u; --i) d[i - 1u] = s[i - 1u];
    }
    return dst;
}

void* memset(void* dst, int c, size_t n) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t v = (uint8_t)c;
    for (size_t i = 0u; i < n; ++i) d[i] = v;
    return dst;
}

/* Freestanding double/float trig shims (Cody-Waite range reduction + Taylor/Horner on [-pi/4, pi/4]) */
static void stolas_sincos_f64(double x, double* out_s, double* out_c) {
    if (x != x) { *out_s = x; *out_c = x; return; }
    const double inv_half_pi = 0.63661977236758134308;
    const double k_d = x * inv_half_pi + (x >= 0.0 ? 0.5 : -0.5);
    const int64_t k = (int64_t)k_d;
    const double kf = (double)k;
    const double r = (x - kf * 1.57079632673412561417) - kf * 6.07710050650619224932e-11;
    const double r2 = r * r;
    const double s = r * (1.0 + r2 * (-1.66666666666666657415e-1
        + r2 * (8.33333333333333321769e-3
        + r2 * (-1.98412698412698412698e-4
        + r2 * (2.75573192239858925126e-6
        + r2 * (-2.50521083854417202252e-8
        + r2 * 1.60590438368216133405e-10))))));
    const double c = 1.0 + r2 * (-0.5
        + r2 * (4.16666666666666643537e-2
        + r2 * (-1.38888888888888894193e-3
        + r2 * (2.48015873015873015873e-5
        + r2 * (-2.75573192239858883043e-7
        + r2 * (2.08767569878680998635e-9
        - r2 * 1.14707455977297245364e-11))))));
    const uint32_t q = (uint32_t)(k & 3);
    if (q == 0u)      { *out_s =  s; *out_c =  c; }
    else if (q == 1u) { *out_s =  c; *out_c = -s; }
    else if (q == 2u) { *out_s = -s; *out_c = -c; }
    else              { *out_s = -c; *out_c =  s; }
}

double sin(double x)  { double s, c; stolas_sincos_f64(x, &s, &c); return s; }
double cos(double x)  { double s, c; stolas_sincos_f64(x, &s, &c); return c; }
void   sincos(double x, double* s, double* c) { stolas_sincos_f64(x, s, c); }
float  sinf(float x)  { double s, c; stolas_sincos_f64((double)x, &s, &c); return (float)s; }
float  cosf(float x)  { double s, c; stolas_sincos_f64((double)x, &s, &c); return (float)c; }
void   sincosf(float x, float* s, float* c) { double sd, cd; stolas_sincos_f64((double)x, &sd, &cd); *s = (float)sd; *c = (float)cd; }

/* Windows x64 ABI __chkstk: probes stack guard pages in 4 KiB steps without clobbering RAX/flags */
__attribute__((naked)) void __chkstk(void) {
    __asm__ volatile(
        "subq  $0x10, %rsp\n"
        "movq  %r10, (%rsp)\n"
        "movq  %r11, 8(%rsp)\n"
        "xorq  %r11, %r11\n"
        "leaq  0x18(%rsp), %r10\n"
        "subq  %rax, %r10\n"
        "cmovbq %r11, %r10\n"
        "movq  %gs:0x10, %r11\n"
        "cmpq  %r11, %r10\n"
        "jae   2f\n"
        "andq  $-4096, %r10\n"
        "1:\n"
        "leaq  -4096(%r11), %r11\n"
        "testb $0, (%r11)\n"
        "cmpq  %r10, %r11\n"
        "jne   1b\n"
        "2:\n"
        "movq  (%rsp), %r10\n"
        "movq  8(%rsp), %r11\n"
        "addq  $0x10, %rsp\n"
        "retq\n"
    );
}

#else

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif

#include "stolas_abi.h"
#include <stdlib.h>

#if defined(_WIN32)
  #include <malloc.h>
#endif

/*
 * Satisfies residual aligned heap hooks emitted by freestanding Mojo stdlib
 * containers without requiring libKGENCompilerRTShared on Win64 or Android.
 */
STOLAS_EXPORT void* KGEN_CompilerRT_AlignedAlloc(size_t alignment, size_t size) {
    const size_t eff_align = alignment < 64u ? 64u : alignment;
    const size_t eff_size  = size == 0u ? 64u : ((size + eff_align - 1u) & ~(eff_align - 1u));
#if defined(_WIN32)
    return _aligned_malloc(eff_size, eff_align);
#else
    void* ptr = NULL;
    if (posix_memalign(&ptr, eff_align, eff_size) != 0) {
        return NULL;
    }
    return ptr;
#endif
}

STOLAS_EXPORT void KGEN_CompilerRT_AlignedFree(void* ptr) {
    if (!ptr) {
        return;
    }
#if defined(_WIN32)
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}

#endif /* STOLAS_WIN64_FREESTANDING_DLL */
