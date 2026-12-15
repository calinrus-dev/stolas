#!/usr/bin/env python3
"""Compiles Stolas UI Slang shaders to validated SPIR-V 1.5 modules."""
from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHADERS_DIR = ROOT / "shaders"
OUT_DIR = ROOT / "build" / "shaders"

SHADER_TARGETS = [
    ("ui_sdf.slang", "vs_ui", "vertex", "ui_sdf.vert.spv"),
    ("ui_sdf.slang", "fs_ui", "fragment", "ui_sdf.frag.spv"),
    ("ui_blur.slang", "cs_ui_backdrop_blur", "compute", "ui_blur.comp.spv"),
]


def main() -> int:
    slangc = shutil.which("slangc")
    if not slangc:
        print("ERROR: slangc not found on PATH (run via pixi run build-shaders)", file=sys.stderr)
        return 1
    spirv_opt = shutil.which("spirv-opt")
    spirv_val = shutil.which("spirv-val")
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    for src_name, entry, stage, out_name in SHADER_TARGETS:
        src = SHADERS_DIR / src_name
        dst = OUT_DIR / out_name
        cmd = [
            slangc, str(src),
            "-target", "spirv",
            "-profile", "spirv_1_5",
            "-capability", "spvGroupNonUniform+spvGroupNonUniformBallot",
            "-emit-spirv-directly",
            "-fvk-use-scalar-layout",
            "-O0",
            "-entry", entry,
            "-stage", stage,
            "-o", str(dst),
        ]
        subprocess.run(cmd, check=True)
        if spirv_opt:
            subprocess.run([spirv_opt, "-O", "--target-env=vulkan1.3", "--scalar-block-layout", str(dst), "-o", str(dst)], check=True)
        if spirv_val:
            subprocess.run([spirv_val, "--target-env", "vulkan1.3", "--scalar-block-layout", str(dst)], check=True)

    print(f"PASS STOLAS SHADERS | compiled {len(SHADER_TARGETS)} SPIR-V 1.5 modules into build/shaders")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
