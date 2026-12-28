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


ODD_LDA_RE = re.compile(r"^lda\s+(X[A-Z]{2}),\s*XSP\+0x([0-9a-fA-F]+)$")
STACK_RMW16_RE = re.compile(
    r"^(add|sub)\s+\(XSP(?:\+0x([0-9a-fA-F]+))?\),\s*(WA|BC|DE|HL|IX|IY|IZ)$"
)
STACK_LD16_ZERO_RE = re.compile(
    r"^ld\s+\(XSP(?:\+0x0)?\),\s*(WA|BC|DE|HL|IX|IY|IZ)$"
)


def scan_odd_stack_ptr_args(txt: str, filename: str) -> List[Tuple[str, str, str]]:
    """Detect TD-04: odd stack-pointer out-arg (lda X*, XSP+odd immediately followed by push X*)."""
    findings: List[Tuple[str, str, str]] = []
    parts = re.split(r"\n(_[A-Za-z0-9_]+:)\n", txt)
    for i in range(1, len(parts), 2):
        fname = parts[i].rstrip(":")
        lines = [ln.strip() for ln in parts[i + 1].splitlines() if ln.strip() and not ln.strip().startswith(";")]
        # Collect byte-typed odd stack offsets initialized via ldb (XSP+odd) (e.g. u8 rots[2])
        byte_odd_offs = set()
        for s in lines:
            mb = re.match(r"^ldb\s+\(XSP\+0x([0-9a-fA-F]+)\),", s)
            if mb:
                bo = int(mb.group(1), 16)
                if bo & 1:
                    byte_odd_offs.add(bo)
        for idx, s in enumerate(lines[:-1]):
            m = ODD_LDA_RE.match(s)
            if not m:
                continue
            off = int(m.group(2), 16)
            if (off & 1) == 0:
                continue
            reg = m.group(1)
            nxt = lines[idx + 1]
            if not re.match(rf"^push\s+{reg}\b", nxt):
                continue
            # Allow legitimate &u8_arr[1] when immediately preceded by pushw shifting a known ldb odd slot
            if (off - 2) in byte_odd_offs and idx > 0 and lines[idx - 1].startswith("pushw"):
                continue
            findings.append((fname, filename, f"odd stack-pointer arg (TD-04): {s} ; {nxt}"))
    return findings


def scan_narrow_stack_writes(txt: str, filename: str) -> List[Tuple[str, str, str]]:
    """Detect TD-08: 16-bit partial writes/adds onto 32-bit stack struct slots."""
    findings: List[Tuple[str, str, str]] = []
    parts = re.split(r"\n(_[A-Za-z0-9_]+:)\n", txt)
    for i in range(1, len(parts), 2):
        fname = parts[i].rstrip(":")
        body = parts[i + 1]
        lines = [ln.strip() for ln in body.splitlines() if ln.strip() and not ln.strip().startswith(";")]
        has_probe_box = ("_fill_probe_box" in body) or ("_sn_player_probe_" in body)
        for idx, s in enumerate(lines):
            # Pattern A: add/sub (XSP+off), <reg16> preceded by a 32-bit ld X<reg16>, ...
            m1 = STACK_RMW16_RE.match(s)
            if m1:
                reg16 = m1.group(3)
                win_start = max(0, idx - 8)
                if any(re.match(rf"^ld\s+X{reg16},", lines[k]) for k in range(win_start, idx)):
                    findings.append((fname, filename, f"16-bit RMW on 32-bit stack slot (TD-08): {s}"))
                continue
            # Pattern B: ld (XSP), <reg16> on stack SnPlayerProbeBox or truncated pointer copy to &stack_struct
            m2 = STACK_LD16_ZERO_RE.match(s)
            if m2:
                if has_probe_box:
                    findings.append((fname, filename, f"16-bit partial write to stack struct slot 0 (TD-08): {s}"))
                elif idx >= 2:
                    r16 = m2.group(1)
                    if (
                        re.match(rf"^ld\s+{r16},\s*\(X{r16}\)$", lines[idx - 1])
                        and re.match(rf"^ld\s+X{r16},", lines[idx - 2])
                        and any(re.match(r"^lda\s+X[A-Z]{2},\s*XSP$", ln) for ln in lines[idx + 1 : min(len(lines), idx + 25)])
                    ):
                        findings.append((fname, filename, f"16-bit truncated pointer write to stack struct slot 0: {s}"))
    return findings


def scan_struct_copy_xsp_clobber(txt: str, filename: str) -> List[Tuple[str, str, str]]:
    """Detect NgpCraft 0.1.0-alpha struct-to-local copy bug: push XIX/XIY followed by ld XIX/XIY, XSP + ldir/ldirw."""
    findings: List[Tuple[str, str, str]] = []
    parts = re.split(r"\n(_[A-Za-z0-9_]+:)\n", txt)
    for i in range(1, len(parts), 2):
        fname = parts[i].rstrip(":")
        lines = [ln.strip() for ln in parts[i + 1].splitlines() if ln.strip() and not ln.strip().startswith(";")]
        for idx, s in enumerate(lines):
            if not s.startswith("ldir"):
                continue
            win = lines[max(0, idx - 6) : idx]
            has_push = any(re.match(r"^push\s+XI[XY]\b", w) for w in win)
            has_xsp = any(re.match(r"^ld\s+XI[XY],\s*XSP\b", w) for w in win)
            if has_push and has_xsp:
                findings.append((fname, filename, f"struct-copy XSP clobber before {s} (saved XIX/XIY overwritten)"))
    return findings


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit compiled TLCS-900/H ASM for NgpCraft codegen bugs.")
    ap.add_argument("--asm-dir", type=pathlib.Path, default=None, help="Directory of .asm files to scan")
    ap.add_argument("--latest", type=int, default=120, help="Number of most recent .asm files to scan from cache")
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

    # Deduplicate by module (newest .asm per C translation unit) and by function symbol
    seen_modules = set()
    seen_funcs = set()
    scanned_units = 0
    all_findings: List[Tuple[str, str, str]] = []
    for a in asms:
        txt = a.read_text(errors="ignore")
        mod_m = re.search(r"^\s*module\s+(\S+)", txt, re.M)
        if mod_m:
            mod_name = mod_m.group(1)
            if mod_name in seen_modules:
                continue
            seen_modules.add(mod_name)
        scanned_units += 1
        for fname, fn, ln in scan_asm_text(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for fname, fn, ln in scan_dropped_returns(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for fname, fn, ln in scan_odd_stack_ptr_args(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for fname, fn, ln in scan_narrow_stack_writes(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for fname, fn, ln in scan_struct_copy_xsp_clobber(txt, a.name):
            if fname not in seen_funcs:
                all_findings.append((fname, fn, ln))
        for m in re.finditer(r"\n(_[A-Za-z0-9_]+:)\n", txt):
            seen_funcs.add(m.group(1).rstrip(":"))

    if all_findings:
        print(f"FAIL: Found {len(all_findings)} TLCS-900/H codegen anomaly(ies):")
        for fname, fn, ln in all_findings:
            print(f"  {fname} ({fn}): {ln}")
        return 1

    print(f"PASS: Scanned {scanned_units} compiled TLCS-900/H ASM units ({len(seen_funcs)} functions), 0 codegen anomalies.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
