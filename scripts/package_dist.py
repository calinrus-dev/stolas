#!/usr/bin/env python3
"""Packages Stolas standalone Mojo UI (.mojoc), source archive, C11 PAL SDK, shaders, atlas, and SHA256SUMS."""
from __future__ import annotations

import argparse
import hashlib
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DIST = ROOT / "dist"
VERSION = "0.1.0"

CONSUMER_TEST_MOJO = """\"\"\"Out-of-tree external consumer test for Stolas ui.mojoc.\"\"\"
from std.testing import assert_true, assert_equal, TestSuite
from ui import (
    UI_ATLAS_W, UI_ATLAS_H, UI_ATLAS_BYTES, UIPrimitive, UiContext, UiRect,
    ui_begin_frame, ui_end_frame, ui_panel, ui_label, ui_build_embedded_sdf_atlas,
)


def test_external_ui_consumer() raises:
    var prims = List[UIPrimitive](capacity=128)
    for _ in range(128):
        prims.append(UIPrimitive.panel(0.0, 0.0, 0.0, 0.0, 0, 0, 0, 0))
    var ctx = UiContext()
    var p_ptr = Pointer[UIPrimitive, MutUntrackedOrigin](unsafe_from_address=Int(prims.unsafe_ptr()))
    ui_begin_frame(ctx, 1280.0, 720.0, 1.0, p_ptr, 128, None, 0, 0.0, 0)
    ui_panel(ctx, UiRect(10.0, 10.0, 300.0, 120.0))
    ui_label(ctx, UiRect(20.0, 20.0, 260.0, 24.0), String("Stolas External OK"))
    var count = ui_end_frame(ctx)
    assert_true(count > 10)
    assert_equal(UI_ATLAS_W, 512)
    assert_equal(UI_ATLAS_H, 512)
    var atlas = List[UInt8](length=UI_ATLAS_BYTES, fill=0)
    var ap = Pointer[UInt8, MutUntrackedOrigin](unsafe_from_address=Int(atlas.unsafe_ptr()))
    var ok = ui_build_embedded_sdf_atlas(ap, UI_ATLAS_W, UI_ATLAS_H)
    assert_equal(ok, 0)


def main() raises:
    TestSuite.discover_tests[__functions_in_module()]().run()
"""


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--packages-only", action="store_true")
    args = ap.parse_args()

    mojo = shutil.which("mojo")
    if not mojo:
        print("ERROR: mojo not found on PATH", file=sys.stderr)
        return 1

    pkg_dir = DIST / "packages"
    pkg_dir.mkdir(parents=True, exist_ok=True)
    ui_mojoc = pkg_dir / "ui.mojoc"

    # Precompile standalone ui package in a clean isolated include directory
    with tempfile.TemporaryDirectory(prefix="stolas_pkg_ui_") as td:
        iso = Path(td) / "ui"
        shutil.copytree(ROOT / "src" / "ui", iso)
        subprocess.run([mojo, "precompile", "--Werror", "-I", td, str(iso), "-o", str(ui_mojoc)], check=True)

    # Out-of-tree consumer verification against ui.mojoc
    with tempfile.TemporaryDirectory(prefix="stolas_consumer_") as td:
        ctest = Path(td) / "consumer.mojo"
        ctest.write_text(CONSUMER_TEST_MOJO, encoding="utf-8")
        subprocess.run([mojo, "run", "-I", str(pkg_dir), str(ctest)], check=True)
    print(f"PASS STOLAS PACKAGES | precompiled {ui_mojoc.relative_to(ROOT)} + external consumer OK")

    if args.packages_only:
        return 0

    src_tar = DIST / f"stolas-libs-src-{VERSION}.tar.gz"
    with tarfile.open(src_tar, "w:gz") as tf:
        tf.add(ROOT / "src" / "ui", arcname="stolas-libs/ui")

    stage_name = f"stolas-{VERSION}-linux-x86_64"
    bundle_tar = DIST / f"{stage_name}.tar.gz"
    with tempfile.TemporaryDirectory(prefix="stolas_bundle_") as td:
        st = Path(td) / stage_name
        (st / "include" / "stolas").mkdir(parents=True)
        (st / "lib" / "pkgconfig").mkdir(parents=True)
        (st / "packages").mkdir(parents=True)
        (st / "share" / "stolas" / "shaders").mkdir(parents=True)
        (st / "share" / "stolas" / "assets").mkdir(parents=True)

        for hdr in sorted((ROOT / "pal").glob("*.h")):
            shutil.copy2(hdr, st / "include" / "stolas" / hdr.name)
        lib_a = ROOT / "build" / "libstolas_pal.a"
        if lib_a.exists():
            shutil.copy2(lib_a, st / "lib" / lib_a.name)
        shutil.copy2(ui_mojoc, st / "packages" / ui_mojoc.name)
        for spv in sorted((ROOT / "build" / "shaders").glob("*.spv")):
            shutil.copy2(spv, st / "share" / "stolas" / "shaders" / spv.name)
        shutil.copy2(ROOT / "assets" / "ui_atlas.mui", st / "share" / "stolas" / "assets" / "ui_atlas.mui")
        for lic in ("LICENSE-MIT", "LICENSE-APACHE", "THIRD_PARTY_NOTICES.md", "README.md"):
            if (ROOT / lic).exists():
                shutil.copy2(ROOT / lic, st / lic)

        pc = (
            "prefix=${pcfiledir}/../..\n"
            "libdir=${prefix}/lib\n"
            "includedir=${prefix}/include/stolas\n\n"
            "Name: stolas-pal\n"
            "Description: Stolas C11 PAL (Wayland/XCB, JobPool, OS/DLPack, TLSF VRAM) & GPU SDF UI\n"
            f"Version: {VERSION}\n"
            "Libs: -L${libdir} -lstolas_pal -lpthread -ldl\n"
            "Cflags: -I${includedir}\n"
        )
        (st / "lib" / "pkgconfig" / "stolas-pal.pc").write_text(pc, encoding="utf-8")

        with tarfile.open(bundle_tar, "w:gz") as tf:
            tf.add(st, arcname=stage_name)

    sums = []
    for art in (ui_mojoc, src_tar, bundle_tar):
        sums.append(f"{sha256_file(art)}  {art.relative_to(DIST)}")
    (DIST / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")
    print(f"PASS STOLAS DIST | {bundle_tar.relative_to(ROOT)} ({bundle_tar.stat().st_size // 1024} KiB) + SHA256SUMS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
