#!/usr/bin/env python3
"""
gen_status.py - Generate docs/REIMPL_STATUS.md strictly from live sonicnhost.exe
--ab-verify run output and static module scans (never from hand-typed prose claims).

Usage:
  python tools/gen_status.py                  # runs sonicnhost.exe --ab-verify
  python tools/gen_status.py --log FILE       # parses an existing --ab-verify log
"""

from __future__ import annotations

import argparse
import pathlib
import re
import subprocess
import sys
from typing import Dict, List, Set, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
REIMPL_DIR = REPO_ROOT / "src" / "reimpl"
CORE_DIR = REPO_ROOT / "src" / "core"
OUT_PATH = REPO_ROOT / "docs" / "REIMPL_STATUS.md"
HOST_EXE = REPO_ROOT / "build" / "sonicnhost.exe"
REPLAY_PATH = REPO_ROOT / "build" / "p1_nghz_letterbox.snrec"
SAVE_DIR = REPO_ROOT / "build" / "p1_det_save"


def scan_module_map() -> Dict[int, str]:
    """Map retail VA -> src/reimpl/<file>.c from @va annotations."""
    va_to_mod: Dict[int, str] = {}
    if REIMPL_DIR.is_dir():
        for p in sorted(REIMPL_DIR.glob("*.c")):
            txt = p.read_text(encoding="utf-8", errors="replace")
            for m in re.finditer(r"@va\s+(0x[0-9A-Fa-f]+)", txt):
                va_to_mod[int(m.group(1), 16)] = f"src/reimpl/{p.name}"
    return va_to_mod


def scan_core_coverage(
    rows: List[Tuple[int, str, int, int, int]],
    va_to_mod: Dict[int, str],
) -> List[Tuple[str, str, str, str]]:
    """
    Build strictly data-driven oracle gate coverage rows for every src/core/*.c module.
    Checks:
      - sonicnhost A/B: whether any src/reimpl/*.c includes ../core/<stem>.h
      - GBA Trace Gate: whether tests/trace/pc_trace.c and tools/trace_diff.py exist
      - NGPC Device Gate: whether tools/device_trace.ps1 exists
    """
    stem_to_reimpl: Dict[str, Set[str]] = {}
    if REIMPL_DIR.is_dir():
        for p in sorted(REIMPL_DIR.glob("*.c")):
            txt = p.read_text(encoding="utf-8", errors="replace")
            rel = f"src/reimpl/{p.name}"
            for m in re.finditer(r'#\s*include\s+"\.\./core/([A-Za-z0-9_]+)\.h"', txt):
                stem_to_reimpl.setdefault(m.group(1), set()).add(rel)

    mod_stats: Dict[str, Tuple[int, int, int]] = {}
    for va, _name, _calls, ab_c, mism in rows:
        mod = va_to_mod.get(va, "src/reimpl/")
        p, u, f = mod_stats.get(mod, (0, 0, 0))
        if mism > 0:
            f += 1
        elif ab_c > 0:
            p += 1
        else:
            u += 1
        mod_stats[mod] = (p, u, f)

    has_gba_gate = (REPO_ROOT / "tests" / "trace" / "pc_trace.c").is_file() and (
        REPO_ROOT / "tools" / "trace_diff.py"
    ).is_file()
    has_dev_gate = (REPO_ROOT / "tools" / "device_trace.ps1").is_file()
    gba_col = "PRESENT (check trace run)" if has_gba_gate else "NONE"
    dev_col = "PRESENT (check device run)" if has_dev_gate else "NONE"

    coverage_rows: List[Tuple[str, str, str, str]] = []
    if CORE_DIR.is_dir():
        for cp in sorted(CORE_DIR.glob("*.c")):
            reimpl_mods = sorted(stem_to_reimpl.get(cp.stem, set()))
            if not reimpl_mods:
                ab_col = "NONE"
            else:
                tp = sum(mod_stats.get(m, (0, 0, 0))[0] for m in reimpl_mods)
                tu = sum(mod_stats.get(m, (0, 0, 0))[1] for m in reimpl_mods)
                tf = sum(mod_stats.get(m, (0, 0, 0))[2] for m in reimpl_mods)
                total = tp + tu + tf
                if tf > 0:
                    ab_col = f"MISMATCH ({tp}/{total} pass, {tf} fail via {', '.join(reimpl_mods)})"
                elif tp > 0:
                    ab_col = f"PARTIAL ({tp}/{total} exercised via {', '.join(reimpl_mods)})"
                else:
                    ab_col = f"UNEXERCISED (0/{total} via {', '.join(reimpl_mods)})"
            coverage_rows.append((f"src/core/{cp.name}", ab_col, gba_col, dev_col))
    return coverage_rows


def run_ab_verify() -> str:
    if not HOST_EXE.is_file():
        raise FileNotFoundError(f"Missing {HOST_EXE}; run tools/build_host.ps1 first.")
    if not REPLAY_PATH.is_file():
        raise FileNotFoundError(f"Missing {REPLAY_PATH}; run tools/test_p1_determinism.ps1 first.")
    cmd = [
        str(HOST_EXE),
        "--headless",
        "--deterministic",
        "--ab-verify",
        "--save-dir",
        str(SAVE_DIR),
        "--replay",
        str(REPLAY_PATH),
    ]
    res = subprocess.run(cmd, cwd=str(REPO_ROOT), capture_output=True, text=True)
    combined = res.stdout + "\n" + res.stderr
    if res.returncode != 0:
        raise RuntimeError(f"sonicnhost.exe --ab-verify failed (rc={res.returncode}):\n{combined[-1200:]}")
    return combined


def parse_ab_log(text: str) -> Tuple[int, int, List[Tuple[int, str, int, int, int]]]:
    m_hdr = re.search(
        r"\[ab\]\s+Registered functions:\s+(\d+)\s+\|\s+total A/B checks:\s+(\d+)\s+\|\s+total mismatches:\s+(\d+)",
        text,
    )
    if not m_hdr:
        raise RuntimeError("Could not find [ab] summary header in sonicnhost output.")
    total_checks = int(m_hdr.group(2))
    total_mism = int(m_hdr.group(3))

    rows: List[Tuple[int, str, int, int, int]] = []
    for m in re.finditer(
        r"^\s*(0x[0-9A-Fa-f]+)\s+(\S+)\s+calls=(\d+)\s+ab=(\d+)\s+mism=(\d+)\s*$",
        text,
        re.MULTILINE,
    ):
        rows.append((int(m.group(1), 16), m.group(2), int(m.group(3)), int(m.group(4)), int(m.group(5))))
    rows.sort(key=lambda r: r[0])
    return total_checks, total_mism, rows


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate docs/REIMPL_STATUS.md from live A/B verification output.")
    ap.add_argument("--log", type=pathlib.Path, default=None, help="Parse an existing --ab-verify log file")
    args = ap.parse_args()

    va_to_mod = scan_module_map()
    ab_text = args.log.read_text(encoding="utf-8", errors="replace") if args.log else run_ab_verify()
    total_checks, total_mism, rows = parse_ab_log(ab_text)

    passed_direct = sum(1 for r in rows if r[3] > 0 and r[4] == 0)
    unexercised = sum(1 for r in rows if r[3] == 0)

    core_rows = scan_core_coverage(rows, va_to_mod)
    core_no_oracle = sum(1 for _m, ab_c, gba_c, dev_c in core_rows if ab_c == "NONE" and gba_c == "NONE" and dev_c == "NONE")

    lines = [
        "# Oracle Verification Status",
        "",
        "Generated strictly by `tools/gen_status.py` from live `sonicnhost.exe --ab-verify` execution output against `build/p1_nghz_letterbox.snrec` and directory scans (never from hand-typed comments).",
        "",
        "Primary simulation oracle (re-baselined 2026-12-20): GBA Sonic Advance (Europe `ASOP`). `sonicnhost.exe` is retained as a per-call A/B cross-check.",
        "",
        f"- **Registered `sonicnhost` functions:** {len(rows)}",
        f"- **Directly A/B-exercised (0 mismatches):** {passed_direct} ({total_checks:,d} per-call A/B checks, {total_mism} mismatches)",
        f"- **Registered, not hit in current replay corpus:** {unexercised}",
        f"- **`src/core/` modules with NO oracle gate:** {core_no_oracle}/{len(core_rows)}",
        "",
        "## `sonicnhost.exe` Per-Call A/B Cross-Check",
        "",
        "| Retail VA | Function | Module | Live A/B Result |",
        "|---|---|---|---|",
    ]
    for va, name, calls, ab_c, mism in rows:
        mod = va_to_mod.get(va, "src/reimpl/")
        if mism > 0:
            st = f"ORACLE_AB_MISMATCH calls={calls} ab={ab_c} mism={mism}"
        elif ab_c > 0:
            st = f"ORACLE_AB_PASS calls={calls} ab={ab_c} mism=0"
        else:
            st = "UNEXERCISED_IN_REPLAY calls=0"
        lines.append(f"| `0x{va:08X}` | `{name}` | `{mod}` | `{st}` |")
    lines.append("")
    lines.append("## `src/core/` Oracle Gate Coverage")
    lines.append("")
    lines.append("| Core Module | `sonicnhost` A/B | GBA Trace Gate | NGPC Device Gate |")
    lines.append("|---|---|---|---|")
    for mod_path, ab_col, gba_col, dev_col in core_rows:
        lines.append(f"| `{mod_path}` | {ab_col} | {gba_col} | {dev_col} |")
    lines.append("")

    OUT_PATH.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"[gen_status] Wrote {OUT_PATH} ({len(rows)} functions, {total_checks} checks, {total_mism} mismatches, {core_no_oracle}/{len(core_rows)} core modules without oracle gate)")
    return 1 if total_mism > 0 else 0


if __name__ == "__main__":
    sys.exit(main())
