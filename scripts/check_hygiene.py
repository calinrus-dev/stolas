#!/usr/bin/env python3
"""Static hygiene, line-budget, freestanding Mojo, C11 ABI header, and link checks for Stolas."""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LINE_WARN = 800
LINE_FAIL = 850
FORBIDDEN_MOJO = (
    (re.compile(r"\bfrom\s+python\b|\bimport\s+python\b|\bPython\."), "Python interop forbidden in src/"),
    (re.compile(r"\bfrom\s+algorithm\s+import\s+.*\bparallelize\b"), "Coroutine parallelize forbidden in src/"),
    (re.compile(r"\bfrom\s+os\s+import\b|\bimport\s+os\b"), "OS stdlib I/O forbidden in src/"),
)
FORBIDDEN_ABI_TYPES = re.compile(r"\b(bool|_Bool|wchar_t|enum)\b")


def strip_c_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    return text


def main() -> int:
    fails = 0
    warns = 0

    src_files = sorted(list((ROOT / "src").rglob("*.mojo")) + list((ROOT / "pal").glob("*.[chm]")))
    for f in src_files:
        n = len(f.read_text(encoding="utf-8").splitlines())
        rel = f.relative_to(ROOT)
        if n > LINE_FAIL:
            print(f"FAIL [size]: {rel} has {n} lines (> {LINE_FAIL})", file=sys.stderr)
            fails += 1
        elif n > LINE_WARN:
            print(f"WARN [size]: {rel} has {n} lines (> {LINE_WARN})")
            warns += 1

    for mf in sorted((ROOT / "src").rglob("*.mojo")):
        txt = mf.read_text(encoding="utf-8")
        for rx, msg in FORBIDDEN_MOJO:
            if rx.search(txt):
                print(f"FAIL [freestanding]: {mf.relative_to(ROOT)}: {msg}", file=sys.stderr)
                fails += 1

    for hdr_name in ("stolas_abi.h", "stolas_macos.h"):
        abi_h = ROOT / "pal" / hdr_name
        if not abi_h.exists():
            continue
        cleaned = strip_c_comments(abi_h.read_text(encoding="utf-8"))
        if FORBIDDEN_ABI_TYPES.search(cleaned):
            print(f"FAIL [abi]: pal/{hdr_name} contains forbidden C type (bool/wchar_t/enum)", file=sys.stderr)
            fails += 1

    md_files = [ROOT / "README.md", ROOT / "AGENTS.md", ROOT / "CONTRIBUTING.md"] + sorted((ROOT / "docs").glob("*.md"))
    link_re = re.compile(r"\[[^\]]+\]\(([^)]+)\)")
    checked_links = 0
    for md in md_files:
        if not md.exists():
            continue
        for m in link_re.finditer(md.read_text(encoding="utf-8")):
            href = m.group(1).strip()
            if href.startswith(("http://", "https://", "mailto:", "#")):
                continue
            target = (md.parent / href.split("#", 1)[0]).resolve()
            checked_links += 1
            if not target.exists():
                print(f"FAIL [link]: {md.relative_to(ROOT)} -> broken link '{href}'", file=sys.stderr)
                fails += 1

    if fails:
        return 1
    print(
        f"PASS STOLAS HYGIENE | files={len(src_files)} links={checked_links} "
        f"fails={fails} warnings={warns}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
