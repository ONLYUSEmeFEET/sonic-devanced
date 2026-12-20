#!/usr/bin/env python3
"""
check_budget.py - ROM, RAM, and TCG 512 KB slice budget gate for NgpCraft builds.

Parses NgpCraft linker .map and/or .ngdbg files and fails (exit 1) if:
  - Chip-1 ROM end collides with the 2-bank flash save area (0x1F8000 on 2M/4M,
    0x078000 on 512K standalone TCG).
  - BSS + minimum stack reserve exceeds NGPC user RAM (0x6C00).
  - TCG code/data slice exceeds its 512 KB total or 64 KB chip-1 code budget.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Dict, List, Optional, Tuple


DEFAULT_LIMITS = {
    "ram_start": 0x004000,
    "ram_top": 0x006C00,
    "min_stack": 0x0400,          # 1 KiB minimum stack reserve
    "cart_base": 0x200000,
    "chip1_save_start_2m": 0x3F8000,   # 0x200000 + 0x1F8000 (2M/4M Bank B)
    "chip1_save_start_512k": 0x278000, # 0x200000 + 0x078000 (512K Bank B)
    "tcg_total_max": 512 * 1024,
    "tcg_code_chip1_max": 64 * 1024,
}


def parse_map(map_path: pathlib.Path) -> Tuple[Dict[str, int], List[Tuple[str, int]]]:
    linker_syms: Dict[str, int] = {}
    pub_syms: List[Tuple[str, int]] = []
    section = ""
    for line in map_path.read_text(encoding="utf-8", errors="replace").splitlines():
        s = line.strip()
        if s.startswith("=== Linker symbols"):
            section = "linker"
            continue
        if s.startswith("=== Public symbols"):
            section = "public"
            continue
        m = re.match(r"^(\S+)\s+0x([0-9A-Fa-f]+)$", s)
        if not m:
            continue
        name, addr = m.group(1), int(m.group(2), 16)
        if section == "linker":
            linker_syms[name] = addr
        elif section == "public":
            pub_syms.append((name, addr))
    return linker_syms, pub_syms


def measure_rom_end(rom_path: pathlib.Path) -> int:
    data = rom_path.read_bytes()
    end = len(data)
    while end > 0 and data[end - 1] in (0xFF, 0x00):
        end -= 1
    return end


def compute_tcg_slice_from_ngdbg(ngdbg_path: pathlib.Path, rom_end_abs: int) -> Tuple[int, int]:
    """Return (tcg_total_bytes, tcg_code_chip1_bytes) from .ngdbg symbols."""
    d = json.loads(ngdbg_path.read_text(encoding="utf-8"))
    files = d.get("fichiers", [])
    syms = [s for s in d.get("symboles", []) if s.get("adresse", 0) >= 0x200000]
    syms.sort(key=lambda s: s["adresse"])
    tcg_total = 0
    tcg_code = 0
    for i, s in enumerate(syms):
        addr = s["adresse"]
        nxt = syms[i + 1]["adresse"] if i + 1 < len(syms) else rom_end_abs
        if nxt < addr:
            continue
        sz = nxt - addr
        fidx = s.get("fichier")
        fname = files[fidx] if (isinstance(fidx, int) and 0 <= fidx < len(files)) else ""
        if "tcg_" in fname or "/tcg/" in fname.replace("\\", "/"):
            tcg_total += sz
            if "assets" not in fname and addr < 0x400000:
                tcg_code += sz
    return tcg_total, tcg_code


def main() -> int:
    ap = argparse.ArgumentParser(description="Check NGPC ROM, RAM, and TCG budget limits.")
    ap.add_argument("--map", required=True, type=pathlib.Path, help="Path to NgpCraft linker .map")
    ap.add_argument("--rom", required=True, type=pathlib.Path, help="Path to .bin or .ngc image")
    ap.add_argument("--ngdbg", type=pathlib.Path, default=None, help="Optional .ngdbg for per-file breakdown")
    ap.add_argument("--mode", choices=["devanced", "tcg-standalone"], default="devanced")
    args = ap.parse_args()

    if not args.map.is_file():
        print(f"[FAIL] Map file not found: {args.map}", file=sys.stderr)
        return 1
    if not args.rom.is_file():
        print(f"[FAIL] ROM/bin file not found: {args.rom}", file=sys.stderr)
        return 1

    linker_syms, _ = parse_map(args.map)
    bss_start = linker_syms.get("_Bss_START", DEFAULT_LIMITS["ram_start"])
    bss_end = linker_syms.get("_Bss_END", bss_start)
    bss_size = bss_end - bss_start
    stack_top = linker_syms.get("_StackTop", 0x006000)
    stack_avail = stack_top - bss_end

    rom_used = measure_rom_end(args.rom)
    rom_end_abs = DEFAULT_LIMITS["cart_base"] + rom_used

    save_start = (
        DEFAULT_LIMITS["chip1_save_start_512k"]
        if args.mode == "tcg-standalone"
        else DEFAULT_LIMITS["chip1_save_start_2m"]
    )
    rom_headroom = save_start - rom_end_abs

    failures: List[str] = []

    print(f"=== Budget Gate ({args.mode}) ===")
    print(f"  ROM used:       {rom_used:9,d} B (end 0x{rom_end_abs:06X}, save Bank B at 0x{save_start:06X}, headroom {rom_headroom:,d} B)")
    print(f"  RAM BSS:        {bss_size:9,d} B (0x{bss_start:04X}..0x{bss_end:04X}, stack top 0x{stack_top:04X}, free stack {stack_avail:,d} B)")

    if rom_end_abs >= save_start:
        failures.append(f"ROM end 0x{rom_end_abs:06X} collides with flash save area 0x{save_start:06X}")
    if bss_end >= DEFAULT_LIMITS["ram_top"]:
        failures.append(f"BSS end 0x{bss_end:04X} exceeds NGPC RAM top 0x{DEFAULT_LIMITS['ram_top']:04X}")
    if stack_avail < DEFAULT_LIMITS["min_stack"]:
        failures.append(f"Free stack {stack_avail} B is below minimum {DEFAULT_LIMITS['min_stack']} B")

    if args.mode == "tcg-standalone":
        if rom_used > DEFAULT_LIMITS["tcg_total_max"]:
            failures.append(f"TCG standalone image {rom_used} B exceeds 512 KB cap ({DEFAULT_LIMITS['tcg_total_max']} B)")
        else:
            pct = (rom_used / DEFAULT_LIMITS["tcg_total_max"]) * 100.0
            print(f"  TCG 512KB cap:  {rom_used:9,d} / {DEFAULT_LIMITS['tcg_total_max']:,d} B ({pct:.1f}%)")
    elif args.ngdbg and args.ngdbg.is_file():
        tcg_total, tcg_code = compute_tcg_slice_from_ngdbg(args.ngdbg, rom_end_abs)
        print(f"  TCG slice:      {tcg_total:9,d} / {DEFAULT_LIMITS['tcg_total_max']:,d} B total, {tcg_code:,d} / {DEFAULT_LIMITS['tcg_code_chip1_max']:,d} B chip-1 code")
        if tcg_total > DEFAULT_LIMITS["tcg_total_max"]:
            failures.append(f"TCG slice {tcg_total} B exceeds 512 KB cap")
        if tcg_code > DEFAULT_LIMITS["tcg_code_chip1_max"]:
            failures.append(f"TCG chip-1 code {tcg_code} B exceeds 64 KB cap")

    if failures:
        for f in failures:
            print(f"[FAIL] {f}", file=sys.stderr)
        return 1

    print("[PASS] All ROM, RAM, and TCG budget checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
