# Agent Guidelines (`AGENTS.md`)

1. **Zero Bloat & Modularity:** Keep `src/ui/` strictly zero-dependency (only `std.*` + `ui.*`), zero Python/OS/parallelize inside `src/`, and every source file `<= 800` lines (`850` hard cap).
2. **Strict C11 ABI (`pal/`):** `<stdint.h>` fixed-width types only in `pal/stolas_abi.h`; zero `bool`, `wchar_t`, raw `enum`, or bitfields. Zero warnings under Clang/GCC `-std=c11 -Wall -Wextra -Werror -Wpedantic` (with ASan/UBSan) and MSVC `/std:c11 /W4 /WX`.
3. **Consumer Neutrality:** Stolas must never reference downstream consumer names (`Malphas`, `Phoenix`, `Agares`) in code, headers, or env vars.
4. **Documentation Parity (Mandatory on Every Change & PR):** Update `README.md`, `docs/ARCHITECTURE.md`, `AGENTS.md`, and `CONTRIBUTING.md` in the same commit/PR whenever adding, removing, or changing ABI structs, PAL modules, shaders, build targets, or gates. Never merge with stale docs.
5. **Verification Gate:** Run `pixi run test` and `pixi run dist` before committing. `SKIP STOLAS_X11` means that the pointer capture, fullscreen and text tests on a live server did not run: install `Xvfb`. `SKIP STOLAS_WAYLAND keymap` asks for `libxkbcommon.so.0`.
