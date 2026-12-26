#!/usr/bin/env python3
"""
check_tlcs900_asm.py - Automated NgpCraft 0.1.0-alpha TLCS-900/H codegen auditor.

Scans compiled .asm units for known NgpCraft 0.1.0-alpha codegen bugs,
specifically functions that read an uninitialized caller-saved register
(XWA/WA, XBC/BC, XDE/DE) at function entry instead of loading a stack argument
(the exact bug that broke _sn_player_add_score32).

Usage:
    python tools/check_tlcs900_asm.py
    python tools/check_tlcs900_asm.py --since-minutes 10
"""

from __future__ import annotations

import argparse
import os
import pathlib
import re
import sys
import time
from typing import List, Tuple

REG_GROUP = {
    "XWA": "WA", "WA": "WA", "A": "WA", "W": "WA",
    "XBC": "BC", "BC": "BC", "B": "BC", "C": "BC",
    "XDE": "DE", "DE": "DE", "D": "DE", "E": "DE",
}

SRC_RE = re.compile(
    r"^\s*(?:add|sub|adc|sbc|cp|and|or|xor|mul|muls|div|divs|ld)\s+([^,]+),\s*(XWA|WA|XBC|BC|XDE|DE)\b"
)
DST_RE = re.compile(
    r"^\s*(?:ld|lda|ldb|ldw|extz|exts|pop|inc|dec)\s+(XWA|WA|A|W|XBC|BC|B|C|XDE|DE|D|E)\b"
)
PUSH_REG_RE = re.compile(r"^\s*push\s+(XWA|WA|XBC|BC|XDE|DE)\b")
MEM_USE_RE = re.compile(r"\((XWA|XBC|XDE)(?:[+-][^)]+)?\)")


def scan_asm_text(txt: str, filename: str) -> List[Tuple[str, str, str]]:
    """Return list of (func_name, filename, offending_line) for uninitialized register reads."""
    findings: List[Tuple[str, str, str]] = []
    parts = re.split(r"\n(_[A-Za-z0-9_]+:)\n", txt)
    for i in range(1, len(parts), 2):
        fname = parts[i].rstrip(":")
        body = parts[i + 1]
        code_idx = body.find("f_code section code")
        if code_idx != -1:
            body = body[code_idx:]
        lines = [
            ln.strip()
            for ln in body.splitlines()
            if ln.strip()
            and not ln.strip().startswith(";")
            and not ln.strip().startswith("f_")
            and not ln.strip().startswith("db ")
            and not ln.strip().startswith("dw ")
            and not ln.strip().startswith("dd ")
        ]
        # Track registers written anywhere BEFORE first use across the function
        # (conservatively: once a register is written or a call returns into XHL, mark it written;
        # this catches NgpCraft's bug where a function NEVER loads XWA/XBC/XDE yet reads it in an
        # arithmetic/memory op like `add XHL, XWA` in a later basic block!)
        written = set()
        for ln in lines:
            if ln.startswith("public "):
                break
            if ln.endswith(":"):
                continue
            if ln.startswith("cal "):
                # Calls may clobber/define return reg XHL, not XWA/XBC/XDE
                continue
            if ln.startswith("j ") or ln.startswith("jr ") or ln == "ret":
                continue
            # Check memory indirect via XWA/XBC/XDE before write
            for mm in MEM_USE_RE.finditer(ln):
                grp = REG_GROUP[mm.group(1)]
                if grp not in written:
                    findings.append((fname, filename, ln))
                    written.add(grp)
                    break
            else:
                ms = SRC_RE.match(ln)
                if ms:
                    dst_op = ms.group(1).strip()
                    src_reg = ms.group(2)
                    grp = REG_GROUP[src_reg]
                    if grp not in written and not dst_op.startswith("XSP"):
                        findings.append((fname, filename, ln))
                        written.add(grp)
            # Record destination write
            md = DST_RE.match(ln)
            if md:
                written.add(REG_GROUP[md.group(1)])
    return findings


def scan_dropped_returns(txt: str, filename: str) -> List[Tuple[str, str, str]]:
    """Detect NgpCraft 0.1.0-alpha dropped-return fallthroughs at the end of if/else-if/else chains."""
    findings: List[Tuple[str, str, str]] = []
    parts = re.split(r"\n(_[A-Za-z0-9_]+:)\n", txt)
    for i in range(1, len(parts), 2):
        fname = parts[i].rstrip(":")
        body = parts[i + 1]
        ep_matches = re.findall(r"^(L5\d+):", body, re.M)
        if not ep_matches:
            continue
        ep = ep_matches[-1]
        raw_lines = [
            ln.strip()
            for ln in body.splitlines()
            if ln.strip() and not ln.strip().startswith(";")
        ]
        blocks = []
        cur_lbl = None
        cur_ins = []
        for idx, ln in enumerate(raw_lines):
            m = re.match(r"^(L\d+):", ln)
            if m:
                if cur_lbl is not None or cur_ins:
                    blocks.append((cur_lbl, cur_ins))
                cur_lbl = m.group(1)
                cur_ins = []
            else:
                cur_ins.append((idx, ln))
        if cur_lbl is not None or cur_ins:
            blocks.append((cur_lbl, cur_ins))

        def ends_ep(bi: int) -> bool:
            if bi < 0 or bi >= len(blocks):
                return False
            ins = blocks[bi][1]
            return bool(ins) and bool(re.match(rf"^j\s+{ep}\b", ins[-1][1]))

        for j in range(2, len(blocks) - 1):
            if not (ends_ep(j - 1) and (ends_ep(j - 2) or (j >= 3 and ends_ep(j - 3)))):
                continue
            lbl_else, ins_else = blocks[j]
            if not lbl_else or lbl_else == ep or not ins_else:
                continue
            start_prev = blocks[j - 1][1][0][0]
            k = j
            while k < len(blocks) - 1:
                ins_k = blocks[k][1]
                if ins_k and re.match(r"^(j|jr|ret)\b", ins_k[-1][1]):
                    break
                next_lbl = blocks[k + 1][0]
                if not next_lbl or next_lbl == ep:
                    break
                targeted_before = any(
                    re.search(rf"\b{next_lbl}\b", raw_lines[pi]) for pi in range(0, start_prev)
                )
                if targeted_before:
                    findings.append(
                        (fname, filename, f"dropped return: {lbl_else} falls into {next_lbl} (missing j {ep})")
                    )
                    break
                k += 1
    return findings


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit compiled TLCS-900/H ASM for NgpCraft codegen bugs.")
    ap.add_argument("--asm-dir", type=pathlib.Path, default=None, help="Directory of .asm files to scan")
    ap.add_argument("--latest", type=int, default=45, help="Number of most recent .asm files to scan from cache")
    ap.add_argument("--since-minutes", type=float, default=0.0, help="Only scan .asm files modified within N minutes")
    args = ap.parse_args()

    if args.asm_dir is not None:
        asm_dir = args.asm_dir
    else:
        local_app = os.environ.get("LOCALAPPDATA", "")
        asm_dir = pathlib.Path(local_app) / "NgpCraft" / "cache" / "0.1.0-alpha" / "asm"

    if not asm_dir.exists():
        print(f"SKIP: ASM directory not found: {asm_dir}")
        return 0

    asms = sorted(asm_dir.glob("*.asm"), key=lambda p: p.stat().st_mtime, reverse=True)
    if args.since_minutes > 0.0:
        cutoff = time.time() - args.since_minutes * 60.0
        asms = [p for p in asms if p.stat().st_mtime >= cutoff]
    else:
        asms = asms[: args.latest]

    # Deduplicate by function symbol: keep newest occurrence per symbol
    seen_funcs = set()
    all_findings: List[Tuple[str, str, str]] = []
    for a in asms:
        txt = a.read_text(errors="ignore")
        for fname, fn, ln in scan_asm_text(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for fname, fn, ln in scan_dropped_returns(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for m in re.finditer(r"\n(_[A-Za-z0-9_]+:)\n", txt):
            seen_funcs.add(m.group(1).rstrip(":"))

    if all_findings:
        print(f"FAIL: Found {len(all_findings)} TLCS-900/H codegen anomaly(ies):")
        for fname, fn, ln in all_findings:
            print(f"  {fname} ({fn}): {ln}")
        return 1

    print(f"PASS: Scanned {len(asms)} compiled TLCS-900/H ASM units ({len(seen_funcs)} functions), 0 codegen anomalies.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
