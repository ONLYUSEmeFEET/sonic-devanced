#!/usr/bin/env python3
"""
lint_claims.py - Fail if active source files contain unverified parity claims.

Scans src/**/*.{c,h,asm}, tests/harness/*.c, and tools/*.py (excluding
tools/ngpcraft/, tools/deferred/, tools/lint_claims.py, and tools/gen_status.py).

Exemptions:
  - Lines explicitly tagged with `lint-claims: oracle-verified` inside
    src/reimpl/ or src/host/ab_verify.c
  - Mode 1/2/3 display-scaler `1:1` comments inside src/reimpl/reimpl_ppu.c
    (ORACLE_AB_PASS in sonicnhost.exe)

Usage:
  python tools/lint_claims.py
  python tools/lint_claims.py --paths src/core/sn_player.c
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
from typing import Iterable, List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent

CLAIM_PATTERNS: List[Tuple[str, re.Pattern[str]]] = [
    ("exact retail", re.compile(r"\bexact\s+retail\b", re.I)),
    ("bit-exact", re.compile(r"\bbit[- ]exact\b", re.I)),
    ("byte-exact", re.compile(r"\bbyte[- ]exact\b", re.I)),
    ("exact parity", re.compile(r"\bexact\s+parity\b", re.I)),
    ("exact <source>", re.compile(r"\bexact\s+(?:sonicn|sa1|gba|sa2-main)\b", re.I)),
    ("exact <va>", re.compile(r"\bexact\s+0x[0-9a-f]+\b", re.I)),
    ("retail-exact", re.compile(r"\bretail[- ]exact\b", re.I)),
    ("A/B-verified", re.compile(r"\bA/B[- ]verified\b", re.I)),
    ("ORACLE_AB_CORE_TRANSITIVE", re.compile(r"\bORACLE_AB_CORE_TRANSITIVE\b")),
    ("1:1", re.compile(r"\b1:1\b")),
]


def iter_default_files() -> Iterable[pathlib.Path]:
    src_dir = REPO_ROOT / "src"
    if src_dir.is_dir():
        for p in sorted(src_dir.rglob("*")):
            if p.is_file() and p.suffix.lower() in (".c", ".h", ".asm"):
                yield p

    harness_dir = REPO_ROOT / "tests" / "harness"
    if harness_dir.is_dir():
        for p in sorted(harness_dir.glob("*.c")):
            yield p

    tools_dir = REPO_ROOT / "tools"
    if tools_dir.is_dir():
        for p in sorted(tools_dir.glob("*.py")):
            if p.name in ("lint_claims.py", "gen_status.py"):
                continue
            yield p


def is_exempt_line(rel_posix: str, rule: str, line: str) -> bool:
    if (
        (rel_posix.startswith("src/reimpl/") or rel_posix == "src/host/ab_verify.c")
        and "lint-claims: oracle-verified" in line
    ):
        return True
    if rel_posix == "src/reimpl/reimpl_ppu.c" and rule == "1:1" and "Mode " in line:
        return True
    return False


def scan_file(path: pathlib.Path) -> List[Tuple[str, int, str, str]]:
    try:
        rel_posix = path.resolve().relative_to(REPO_ROOT).as_posix()
    except ValueError:
        rel_posix = path.as_posix()

    hits: List[Tuple[str, int, str, str]] = []
    text = path.read_text(encoding="utf-8", errors="replace")
    for idx, line in enumerate(text.splitlines(), 1):
        for rule, pat in CLAIM_PATTERNS:
            m = pat.search(line)
            if m and not is_exempt_line(rel_posix, rule, line):
                hits.append((rel_posix, idx, m.group(0), line.strip()))
    return hits


def main() -> int:
    ap = argparse.ArgumentParser(description="Lint active sources for unverified parity claims.")
    ap.add_argument("--paths", nargs="*", default=None, help="Optional list of files to scan")
    args = ap.parse_args()

    if args.paths:
        files: List[pathlib.Path] = [pathlib.Path(p) for p in args.paths]
    else:
        files = list(iter_default_files())

    all_hits: List[Tuple[str, int, str, str]] = []
    for f in files:
        if f.is_file():
            all_hits.extend(scan_file(f))

    if all_hits:
        for rel, ln, matched, txt in all_hits:
            print(f"{rel}:{ln}: [{matched}] {txt[:120]}")
        print(f"\n[FAIL] lint_claims: {len(all_hits)} unverified parity claim(s) found.")
        return 1

    print(f"[PASS] lint_claims: 0 violations across {len(files)} active file(s).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
