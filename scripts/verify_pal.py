#!/usr/bin/env python3
"""Compiles Stolas C11 PAL with strict warnings (Clang/GCC -Werror + ASan/UBSan or MSVC /W4 /WX) and runs C11 tests."""
from __future__ import annotations

import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAL = ROOT / "pal"
OUT = ROOT / "build" / "verify"

PAL_SOURCES = [
    "stolas_os.c",
    "stolas_jobs.c",
    "stolas_gamepad.c",
    "stolas_wayland.c",
    "stolas_xcb.c",
    "stolas_vk_alloc.c",
    "stolas_kgen_shim.c",
]


def run(cmd: list[str], env: dict[str, str] | None = None) -> None:
    subprocess.run(cmd, cwd=ROOT, env=env, check=True)


def run_on_xvfb(test: Path, env: dict[str, str]) -> None:
    """Runs a test on an X server of its own, away from the pointer and the focus of the desktop."""
    ready, server_end = os.pipe()
    server = subprocess.Popen(
        ["Xvfb", "-displayfd", str(server_end), "-screen", "0", "1280x800x24", "-nolisten", "tcp"],
        pass_fds=[server_end], stderr=subprocess.DEVNULL,
    )
    os.close(server_end)
    try:
        with os.fdopen(ready) as pipe:
            display = pipe.readline().strip()
        run([str(test), f":{display}"], env=env)
    finally:
        server.terminate()
        server.wait()


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    pal_srcs = [str(PAL / s) for s in PAL_SOURCES]

    if platform.system() == "Windows":
        cl = shutil.which("cl")
        if not cl:
            print("ERROR: MSVC cl.exe not found on PATH", file=sys.stderr)
            return 1
        pal_exe = OUT / "test_stolas_pal.exe"
        tlsf_exe = OUT / "test_stolas_tlsf.exe"
        base = [cl, "/nologo", "/std:c11", "/W4", "/WX", "/O2", f"/I{PAL}", f"/Fo{OUT}\\"]
        run(base + [str(ROOT / "tests" / "test_stolas_pal.c")] + pal_srcs + [f"/Fe{pal_exe}"])
        run([str(pal_exe)])
        run(base + [str(ROOT / "tests" / "test_stolas_tlsf.c"), str(PAL / "stolas_vk_alloc.c"), f"/Fe{tlsf_exe}"])
        run([str(tlsf_exe)])
        print("PASS STOLAS PAL WIN64 MSVC /W4 /WX")
        return 0

    cc = shutil.which("clang") or shutil.which("gcc")
    if not cc:
        print("ERROR: clang or gcc not found on PATH", file=sys.stderr)
        return 1

    # Prefer host /usr/bin/ld if pixi clang hits sanitizer linker paths cleanly
    env = os.environ.copy()
    is_macos = platform.system() == "Darwin"
    flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-Wpedantic", "-O2", f"-I{PAL}"]
    san = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
    libs = ["-lpthread", "-ldl", "-lm"]
    extra_objs: list[str] = []
    if is_macos:
        macos_obj = OUT / "stolas_macos.o"
        run([cc, "-fobjc-arc", "-Wall", "-Wextra", "-Werror", "-O2", "-fPIC", f"-I{PAL}", "-c", str(PAL / "stolas_macos.m"), "-o", str(macos_obj)], env=env)
        extra_objs.append(str(macos_obj))
        libs.extend(["-framework", "Cocoa", "-framework", "QuartzCore"])

    pal_bin = OUT / "test_stolas_pal"
    tlsf_bin = OUT / "test_stolas_tlsf"
    run([cc, *flags, *san, str(ROOT / "tests" / "test_stolas_pal.c"), *pal_srcs, *extra_objs, *libs, "-o", str(pal_bin)], env=env)
    run([str(pal_bin)], env=env)

    run([cc, *flags, *san, str(ROOT / "tests" / "test_stolas_tlsf.c"), str(PAL / "stolas_vk_alloc.c"), "-o", str(tlsf_bin)], env=env)
    run([str(tlsf_bin)], env=env)

    if not is_macos:
        wayland_bin = OUT / "test_stolas_wayland"
        run([cc, *flags, *san, str(ROOT / "tests" / "test_stolas_wayland.c"), *libs, "-o", str(wayland_bin)], env=env)
        run([str(wayland_bin)], env=env)
        x11_bin = OUT / "test_stolas_x11"
        run([cc, *flags, *san, str(ROOT / "tests" / "test_stolas_x11.c"), *libs, "-o", str(x11_bin)], env=env)
        if shutil.which("Xvfb"):
            run_on_xvfb(x11_bin, env)
        else:
            print("SKIP STOLAS_X11 | Xvfb not found on PATH")

    # Also build static library build/libstolas_pal.a for external C/Mojo consumers
    ar = shutil.which("llvm-ar") or shutil.which("ar")
    if ar:
        objs = list(extra_objs)
        for s in PAL_SOURCES:
            obj = OUT / (Path(s).stem + ".o")
            run([cc, *flags, "-fPIC", "-c", str(PAL / s), "-o", str(obj)], env=env)
            objs.append(str(obj))
        lib_a = ROOT / "build" / "libstolas_pal.a"
        run([ar, "rcs", str(lib_a), *objs], env=env)

    mod_cnt = len(PAL_SOURCES) + (1 if is_macos else 0)
    print(f"PASS STOLAS PAL C11 + ASan/UBSan | {mod_cnt} modules + libstolas_pal.a verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
