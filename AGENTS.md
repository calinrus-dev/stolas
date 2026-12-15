# Agent Guidelines (`AGENTS.md`)

1. **Zero Bloat & Modularity:** Keep `src/ui/` strictly zero-dependency (only `std.*` + `ui.*`), zero Python/OS/parallelize inside `src/`, and every source file `<= 800` lines (`850` hard cap).
2. **Strict C11 ABI (`pal/`):** `<stdint.h>` fixed-width types only in `pal/stolas_abi.h`; zero `bool`, `wchar_t`, raw `enum`, or bitfields. Zero warnings under Clang/GCC `-std=c11 -Wall -Wextra -Werror -Wpedantic` (with ASan/UBSan) and MSVC `/std:c11 /W4 /WX`.
3. **Consumer Neutrality:** Stolas must never reference downstream consumer names (`Malphas`, `Phoenix`, `Agares`) in code, headers, or env vars.
4. **Verification Gate:** Run `pixi run test` and `pixi run dist` before committing.
