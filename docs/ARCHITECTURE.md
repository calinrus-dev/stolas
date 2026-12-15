# Stolas Technical Architecture

Stolas provides a modular, zero-bloat foundation for native Mojo 1.2 and C11 applications. Consumers include only the C11 translation units and Mojo/Slang artifacts they need.

## 1. C11 PAL Layer (`pal/`)

- **Single Strict ABI Header (`pal/stolas_abi.h`):** Fixed-width `<stdint.h>` types only (`0` `long`, `bool`, `wchar_t`, raw `enum`, or bitfields). Guarantees `StolasInputEvent == 16 B`, `StolasUIPrimitive == 64 B` (`alignas(64)`), `StolasUIPushGPU == 32 B`, and official DLPack v1.0 C ABI binary compatibility (`StolasDLManagedTensorVersioned`).
- **Modular OS Services (`pal/stolas_os.{h,c}`):** Aligned allocation (`>= 64 B`), atomic refcounted CoW buffers, DLPack v1.0 zero-copy export (`deleter` decrements refcount), safe `mmap`/pipe reader, 4 MiB chunked atomic and streaming writers, stage threads, bounded MPMC ring queues, and async-signal-safe pipe streaming. Compiles cleanly on Linux/POSIX (`-std=c11 -Wall -Wextra -Werror -Wpedantic`) and Windows (`MSVC /std:c11 /W4 /WX`).
- **Lock-Free Dekker `JobPool` (`pal/stolas_jobs.{h,c}`):** Up to `64` threads (`63` background workers + calling thread = worker `0`). Broadcast, `sleeping`, `next_item`, and `active_workers` live on separate `64 B` cache lines (`_Static_assert` enforced). Uses `memory_order_seq_cst` Dekker spin-then-park for `0.0%` idle CPU and `_Thread_local` reentrancy guards so nested dispatches run inline without deadlocking. Exposes both 4-arg (`stolas_job_pool_dispatch`) and 5-arg (`stolas_work_pool_dispatch`) entrypoints.
- **Native Windowing (`pal/stolas_wayland.{h,c}`, `pal/stolas_xcb.{h,c}`, `pal/stolas_keys.h`):** Zero link-time GUI library dependencies (`dlopen` of `libwayland-client.so.0`, `libwayland-cursor.so.0`, `libxcb.so.1`). Normalized cross-platform keycodes, ASCII text events, scroll, modifier bitmasks, and cursor shapes (`wp_cursor_shape_manager_v1` with cursor-theme fallback).
- **TLSF GPU VRAM Sub-Allocator (`pal/stolas_vk_alloc.{h,c}`):** Pure C11 Two-Level Segregated Fit sub-allocator (`256 B` min block, `32` second-level subdivisions, up to `128 GiB`) partitioning linear device, linear host, optimal tiling, and transient aliased heaps behind an opaque `StolasVkMemBackend` callback table.
- **Freestanding Mojo Runtime Shim (`pal/stolas_kgen_shim.c`):** Supplies zero-CRT Win64 `/NOENTRY` intrinsics (`_fltused`, `memcpy`, `memmove`, `memset`, `__chkstk`, plus freestanding `sinf`/`cosf`/`sin`/`cos`/`sincos` trig shims) under `-DSTOLAS_WIN64_FREESTANDING_DLL` and POSIX/Win32 `KGEN_CompilerRT_AlignedAlloc`/`Free` otherwise.

## 2. Standalone GPU-Agnostic SDF UI (`src/ui/`, `shaders/`, `assets/`)

- **Zero Internal Dependencies:** `src/ui/` imports only `std.*` and `ui.*`. Compiles cleanly under `mojo precompile --Werror` into `dist/packages/ui.mojoc` and zero-CRT freestanding targets.
- **Single-Draw Instanced GPU Pipeline (`shaders/ui_sdf.slang`, `shaders/ui_blur.slang`):**
  - Renders rounded panels, borders, shadows, Euclidean SDF text/icons, lines, and image rects in a single instanced draw call from a BDA array of `64 B` `UIPrimitive` structs.
  - Supports 1/4-res GPU Kawase backdrop blur (`UI_FLAG_BACKDROP_BLUR`, sampling `g_ui_backdrop`) and cursor-tracking GPU hover proximity reveal lighting (`UI_FLAG_HOVER_REVEAL`, driven by `UIPushGPU.mouse_xy`).
- **Dual Atlas Support (`assets/ui_atlas.mui` + Embedded Fallback):** Loads compact `1.0 MiB` R8 `MUIA0001` `1024x1024` Euclidean SDF font (`FiraSans-Medium` proportional text + tabular digits) & 58 uniform-stroke technical icons via caller-supplied I/O, falling back automatically to the zero-dependency analytic `512x512` embedded SDF atlas (`ui_build_embedded_sdf_atlas`).
