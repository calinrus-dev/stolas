# Stolas

[![License: MIT OR Apache-2.0](https://img.shields.io/badge/license-MIT%20OR%20Apache--2.0-10B981.svg)](LICENSE-MIT)
[![CI](https://github.com/calinrus-dev/stolas/actions/workflows/ci.yml/badge.svg)](https://github.com/calinrus-dev/stolas/actions/workflows/ci.yml)
![Mojo 1.2.0](https://img.shields.io/badge/Mojo-1.2.0-11141A.svg)
![C11 PAL](https://img.shields.io/badge/PAL-Strict%20C11%20ASan%2FUBSan-11141A.svg)

Universal **C11 Platform Abstraction Layer (PAL)**, **TLSF GPU VRAM sub-allocator**, and **standalone GPU-agnostic SDF UI library** written in **Mojo 1.2** and strict **C11** — with zero SDL, GLFW, Qt, ImGui, VMA, or Python runtime dependencies.

Stolas serves as the shared native foundation for the Mojo 1.2 systems ecosystem (**Malphas Engine**, **Phoenix**, **Agares**, and standalone desktop/GUI tools).

---

## What Stolas Provides

| Component | Path | Language | What It Provides |
| :--- | :--- | :---: | :--- |
| **Universal C11 ABI & DLPack v1.0** | [`pal/stolas_abi.h`](pal/stolas_abi.h) | C11 | Fixed-width `<stdint.h>` ABI (`StolasInputEvent` `16 B`, `StolasUIPrimitive` `64 B`, `StolasUIPushGPU` `32 B`), normalized keys/modifiers/cursors, 4-arg & 5-arg job callbacks, official DLPack v1.0 C structs (`kDLCPU`, `kDLCUDA`, `kDLVulkan`). |
| **OS, CoW Buffers, DLPack & Async Queues** | [`pal/stolas_os.h`](pal/stolas_os.h), [`pal/stolas_os.c`](pal/stolas_os.c) | C11 | 64B+ aligned alloc, monotonic clock/RSS, atomic refcounted CoW buffers, zero-copy DLPack v1.0 export, safe `mmap`/pipe reader, 4 MiB chunked & streaming writers, stage threads, bounded MPMC ring queue, async-signal-safe pipe reader (POSIX + Win32). |
| **Lock-Free Dekker `JobPool`** | [`pal/stolas_jobs.h`](pal/stolas_jobs.h), [`pal/stolas_jobs.c`](pal/stolas_jobs.c) | C11 | Up to 64 threads (`63` workers + caller = worker `0`) on Linux, macOS, and Android ARM64, 64B-isolated cache lines, spin-then-park Dekker wakeup (`0.0%` idle CPU), recursive-safe nested dispatch, supporting both 4-arg (`stolas_job_pool_dispatch`) and 5-arg (`stolas_work_pool_dispatch`) signatures. |
| **Native Windowing & Input** | [`pal/stolas_wayland.h`](pal/stolas_wayland.h), [`pal/stolas_xcb.h`](pal/stolas_xcb.h), [`pal/stolas_macos.h`](pal/stolas_macos.h), [`pal/stolas_macos.m`](pal/stolas_macos.m), [`pal/stolas_keys.h`](pal/stolas_keys.h) | C11 / ObjC ARC | Linux runtime `dlopen` Wayland (`wl_display`, `xdg_wm_base`, `wp_cursor_shape_manager_v1`, `0.0%` `epoll` idle) + XCB fallback + unified evdev key/ASCII/modifier mapping; macOS native Cocoa `NSWindow` + `CAMetalLayer` + Retina HiDPI + `NSCursor` + `0.0%` `NSDate distantFuture` idle wait. |
| **TLSF GPU VRAM Sub-Allocator** | [`pal/stolas_vk_alloc.h`](pal/stolas_vk_alloc.h), [`pal/stolas_vk_alloc.c`](pal/stolas_vk_alloc.c) | C11 | Pure C11 Two-Level Segregated Fit sub-allocator separating linear device, linear host, optimal image, and transient aliased pools (`0` C++ / VMA deps, verified `0` leaks over 50 churn cycles). |
| **Freestanding Mojo Runtime Shim** | [`pal/stolas_kgen_shim.c`](pal/stolas_kgen_shim.c) | C11 | Zero-CRT `/NOENTRY` Win64 COFF shim (`memcpy`/`memmove`/`memset`/`__chkstk`/`_fltused` plus freestanding `sinf`/`cosf`/`sin`/`cos`/`sincos` trig shims) and POSIX/Win32 `KGEN_CompilerRT_AlignedAlloc`/`Free`. |
| **GPU-Agnostic SDF UI Library (`ui`)** | [`src/ui/`](src/ui/) | Mojo 1.2 | Zero-dependency standalone Mojo library: `64 B` instanced SDF primitives (`BACKDROP_BLUR`, `HOVER_REVEAL`), `MUIA0001` `1024x1024` baked SDF font/icon atlas (`UiFontMetrics` + `512x512` embedded fallback), 58 technical icons, Obsidian Dark & Alabaster Light themes, flex Row/Col layout, 16-level clip stack, scroll, splitters, bounded scrubbers, tactile sliders (`ui_slider_f32`), progress bars, critically damped settle-to-idle easing (`ui_ease_towards`), `#RRGGBB`+HSV color picker, deferred Z-overlays. |
| **UI Shaders & Baked Atlas** | [`shaders/`](shaders/), [`assets/ui_atlas.mui`](assets/ui_atlas.mui) | Slang / `MUIA0001` | `3` `spirv-val`-verified SPIR-V 1.5 shaders (`ui_sdf.{vert,frag}`, `ui_blur.comp` 1/4-res GPU Kawase backdrop blur) + `1.0 MiB` R8 `FiraSans-Medium` + 58-icon Euclidean SDF atlas ([`scripts/bake_ui_atlas.py`](scripts/bake_ui_atlas.py)). |

---

## Quick Start

Requires [`pixi`](https://pixi.sh/) (provisions Mojo 1.2, Clang, LLD, LLVM, Slang, and Python 3.11+).

```bash
# Run all verification gates (hygiene, C11 PAL + ASan/UBSan + TLSF, 3 SPIR-V shaders, Mojo UI tests)
pixi run test

# Precompile standalone dist/packages/ui.mojoc + C11 SDK + release tarball + out-of-tree consumer test
pixi run dist
```

### Consuming Stolas From Another Repo

```bash
# Add as a pinned Git submodule
git submodule add https://github.com/calinrus-dev/stolas.git deps/stolas

# Mojo consumers: add -I deps/stolas/src (imports `from ui import ...`)
mojo run -I deps/stolas/src -I src my_app.mojo

# C11 consumers: add -I deps/stolas/pal and compile only the .c modules you need
# (stolas_os.c, stolas_jobs.c, stolas_wayland.c, stolas_xcb.c, stolas_vk_alloc.c, stolas_kgen_shim.c)
```

---

## Documentation & License

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — ABI contracts, memory & threading model, TLSF pools, and SDF UI pipeline.
- [`CONTRIBUTING.md`](CONTRIBUTING.md) & [`AGENTS.md`](AGENTS.md) — Maintainer rules and testing gates.

Dual-licensed under either **MIT** ([`LICENSE-MIT`](LICENSE-MIT)) or **Apache-2.0** ([`LICENSE-APACHE`](LICENSE-APACHE)), at your option.
