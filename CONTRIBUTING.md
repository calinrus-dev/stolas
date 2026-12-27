# Contributing to Stolas

1. Keep diffs minimal and focused on one clear goal.
2. Preserve strict C11 portability (`-Werror` on Linux/macOS, `/W4 /WX` on Windows) and freestanding zero-dependency Mojo in `src/ui/`.
3. Keep all documentation (`README.md`, `docs/ARCHITECTURE.md`, `AGENTS.md`, `CONTRIBUTING.md`) synchronized in the same PR whenever APIs, modules, shaders, or gates change.
4. Verify `pixi run test` and `pixi run dist` pass cleanly before opening a PR. On Linux, install `Xvfb` and `libxkbcommon`: the X11 tests run on a server of their own, the Wayland text test compiles a keymap, and without those packages they are skipped.

Dual-licensed under `MIT OR Apache-2.0` ([LICENSE-MIT](LICENSE-MIT), [LICENSE-APACHE](LICENSE-APACHE)).
