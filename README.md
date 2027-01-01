# Stolas

Stolas provides the C platform code used by [Phoenix](https://github.com/calinrus-dev/phoenix) and [Malphas](https://github.com/calinrus-dev/malphas). Applications can compile individual modules for jobs, memory, I/O or windowing. The [Mojo UI library](src/ui/) is a separate package.

## A job pool regression

A small dispatch can leave some workers idle. When the next dispatch uses the full pool, no worker may run a job from an earlier generation. The [regression test](tests/test_stolas_pal.c#L788-L804) alternates 32 and 1,024 items for 600 dispatches, checking the result after each one.

From the repository root, run `pixi run test-pal` with [Pixi](https://pixi.sh/) to exercise the C layer. The [dispatch code](pal/stolas_jobs.c#L271-L330) shows where the mutex and the generation barrier are used.

## What Stolas Provides

| Component | Path | Language | What It Provides |
| :--- | :--- | :---: | :--- |
| **C11 ABI & DLPack v1.0** | [`pal/stolas_abi.h`](pal/stolas_abi.h) | C11 | Fixed-width `<stdint.h>` ABI (`StolasInputEvent` `16 B`, `StolasUIPrimitive` `64 B`, `StolasUIPushGPU` `32 B`), normalized keys/modifiers/cursors, 4-arg & 5-arg job callbacks, official DLPack v1.0 C structs (`kDLCPU`, `kDLCUDA`, `kDLVulkan`). |
| **OS, CoW Buffers, DLPack & Async Queues** | [`pal/stolas_os.h`](pal/stolas_os.h), [`pal/stolas_os.c`](pal/stolas_os.c) | C11 | 64B+ aligned alloc, monotonic clock/RSS, atomic refcounted CoW buffers, zero-copy DLPack v1.0 export, safe `mmap`/pipe reader, 4 MiB chunked & streaming writers, stage threads, bounded MPMC ring queue, async-signal-safe pipe reader (POSIX + Win32). |
| **Job pool** | [`pal/stolas_jobs.h`](pal/stolas_jobs.h), [`pal/stolas_jobs.c`](pal/stolas_jobs.c) | C11 | Persistent workers and a participating caller. A mutex serializes dispatch. A dispatch wakes and waits for only the workers it uses. |
| **Native Windowing & Input** | [`pal/stolas_wayland.h`](pal/stolas_wayland.h), [`pal/stolas_xcb.h`](pal/stolas_xcb.h), [`pal/stolas_macos.h`](pal/stolas_macos.h), [`pal/stolas_macos.m`](pal/stolas_macos.m), [`pal/stolas_keys.h`](pal/stolas_keys.h), [`pal/stolas_xkbcommon.h`](pal/stolas_xkbcommon.h), [`pal/stolas_pointer.h`](pal/stolas_pointer.h) | C11 / ObjC ARC | Linux runtime `dlopen` Wayland (`wl_display`, `xdg_wm_base`, `wp_cursor_shape_manager_v1`, blocking `epoll` wait) + XCB fallback + unified evdev key/modifier mapping + focus loss events; macOS native Cocoa `NSWindow` + `CAMetalLayer` + Retina HiDPI + `NSCursor` + idle wait with `NSDate distantFuture` + cancellable close requests. All three report ASCII and Latin-1 text by the keyboard layout of the user, dead keys included, and have pointer capture, which hides the cursor and reports relative motion, and fullscreen. |
| **Gamepads** | [`pal/stolas_gamepad.h`](pal/stolas_gamepad.h), [`pal/stolas_gamepad.c`](pal/stolas_gamepad.c) | C11 | Linux evdev and Windows XInput polling into normalized button, axis and connection events. Changes that do not fit in the caller's buffer come first in the next poll. `X` is the left face button and `Y` the top one on Xbox, PlayStation and Nintendo pads. |
| **TLSF GPU VRAM Sub-Allocator** | [`pal/stolas_vk_alloc.h`](pal/stolas_vk_alloc.h), [`pal/stolas_vk_alloc.c`](pal/stolas_vk_alloc.c) | C11 | Pure C11 Two-Level Segregated Fit sub-allocator separating linear device, linear host, optimal image, and transient aliased pools (`0` C++ / VMA deps, verified `0` leaks over 50 churn cycles). |
| **Freestanding Mojo Runtime Shim** | [`pal/stolas_kgen_shim.c`](pal/stolas_kgen_shim.c) | C11 | Zero-CRT `/NOENTRY` Win64 COFF shim (`memcpy`/`memmove`/`memset`/`__chkstk`/`_fltused` plus freestanding `sinf`/`cosf`/`sin`/`cos`/`sincos` trig shims) and POSIX/Win32 `KGEN_CompilerRT_AlignedAlloc`/`Free`. |
| **GPU-Agnostic SDF UI Library (`ui`)** | [`src/ui/`](src/ui/) | Mojo 1.3 | Zero-dependency standalone Mojo library: `64 B` instanced SDF primitives (`BACKDROP_BLUR`, `HOVER_REVEAL`), `MUIA0001` `1024x1024` baked SDF font/icon atlas (`UiFontMetrics` + `512x512` embedded fallback with ASCII and Latin-1), UTF-8 labels and text fields, 58 technical icons, Obsidian Dark & Alabaster Light themes, flex Row/Col layout, 16-level clip stack, scroll, splitters, bounded scrubbers, tactile sliders (`ui_slider_f32`), progress bars, critically damped settle-to-idle easing (`ui_ease_towards`), `#RRGGBB`+HSV color picker, deferred Z-overlays. |
| **UI Shaders & Baked Atlas** | [`shaders/`](shaders/), [`assets/ui_atlas.mui`](assets/ui_atlas.mui) | Slang / `MUIA0001` | `3` `spirv-val`-verified SPIR-V 1.5 shaders (`ui_sdf.{vert,frag}`, `ui_blur.comp` 1/4-res GPU Kawase backdrop blur) + `1.0 MiB` R8 `FiraSans-Medium` + 58-icon Euclidean SDF atlas ([`scripts/bake_ui_atlas.py`](scripts/bake_ui_atlas.py)). |

---

## Quick Start

Requires [`pixi`](https://pixi.sh/) (provisions Mojo 1.3, Clang, LLD, LLVM, Slang, and Python 3.11+).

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
# (stolas_os.c, stolas_jobs.c, stolas_gamepad.c, stolas_wayland.c, stolas_xcb.c, stolas_vk_alloc.c, stolas_kgen_shim.c)
```

---

## Documentation & License

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — ABI contracts, memory & threading model, TLSF pools, and SDF UI pipeline.
- [`CONTRIBUTING.md`](CONTRIBUTING.md) & [`AGENTS.md`](AGENTS.md) — Maintainer rules and testing gates.

Dual-licensed under either **MIT** ([`LICENSE-MIT`](LICENSE-MIT)) or **Apache-2.0** ([`LICENSE-APACHE`](LICENSE-APACHE)), at your option. The glyphs of the baked atlas come from Fira Sans Medium, under the SIL Open Font License 1.1 ([`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)).
