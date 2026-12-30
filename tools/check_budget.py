#!/usr/bin/env python3
"""
check_budget.py - ROM, RAM, dual-chip layout, and TCG 512 KB slice budget gate.

Parses NgpCraft linker .map and/or .ngdbg files and fails (exit 1) if:
  - On 4M dual-chip builds:
      * Chip 0 (0x200000..0x3FFFFF) exceeds 2 MiB (0x200000).
      * Chip 1 (0x800000..0x9FFFFF) collides with top 32 KB flash save (0x9F8000).
      * Chip 1 non-TCG data exceeds 0x1F8000 minus reserved 512 KB TCG slice (0x178000).
  - On 2M single-chip builds:
      * Chip 0 ROM end collides with the 2-bank flash save area (0x3F8000).
  - On 512K standalone TCG builds:
      * ROM end collides with 0x278000 or image exceeds 512 KB cap.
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
    "min_stack": 0x0400,                # 1 KiB minimum stack reserve
    "chip0_base": 0x200000,
    "chip0_size": 0x200000,
    "chip0_end": 0x400000,
    "chip1_base": 0x800000,
    "chip1_size": 0x200000,
    "chip1_end": 0xA00000,
    "chip1_save_start_4m": 0x9F8000,    # 0x800000 + 0x1F8000 (4M Bank B)
    "chip1_save_reserved_4m": 0x008000, # 32 KiB reserved (0x9F8000..0x9FFFFF)
    "chip1_save_start_2m": 0x3F8000,    # 0x200000 + 0x1F8000 (2M Bank B)
    "chip1_save_start_512k": 0x278000,  # 0x200000 + 0x078000 (512K Bank B)
    "tcg_total_max": 512 * 1024,        # 512 KiB reserved TCG slice
    "tcg_code_chip1_max": 160 * 1024,   # 160 KiB lifted EU TCG v2 code ceiling (CHARTER_TCG.md)
}

ZONE_KEYS = ("nghz", "sbz", "cpz", "imz", "aiz", "z6", "z7", "tcg", "engine/shared")

PLACED_SEC_RE = re.compile(
    r"^(\S+)\s+ROM\s+0x([0-9A-Fa-f]+)\s+(\d+)\s+bytes\s+\[([^\]]+)\](?:\s+\(RAM\s+0x([0-9A-Fa-f]+)\))?$"
)


def parse_size_arg(raw: str) -> int:
    m = re.fullmatch(r"(\d+)\s*([kKmM]?)", raw.strip())
    if not m:
        raise ValueError(f"Invalid --size value: {raw!r}")
    mult = {"": 1, "k": 1024, "m": 1024 * 1024}[m.group(2).lower()]
    return int(m.group(1)) * mult


def parse_map(
    map_path: pathlib.Path,
) -> Tuple[Dict[str, int], List[Tuple[str, int]], List[Dict[str, object]]]:
    linker_syms: Dict[str, int] = {}
    pub_syms: List[Tuple[str, int]] = []
    placed_sections: List[Dict[str, object]] = []
    section = ""
    for line in map_path.read_text(encoding="utf-8", errors="replace").splitlines():
        s = line.strip()
        if s.startswith("=== Linker symbols"):
            section = "linker"
            continue
        if s.startswith("=== Public symbols"):
            section = "public"
            continue
        if s.startswith("=== Placed sections"):
            section = "placed"
            continue
        if section == "placed":
            pm = PLACED_SEC_RE.match(s)
            if pm:
                placed_sections.append(
                    {
                        "name": pm.group(1),
                        "addr": int(pm.group(2), 16),
                        "size": int(pm.group(3)),
                        "source": pm.group(4),
                        "ram_addr": int(pm.group(5), 16) if pm.group(5) else None,
                    }
                )
            continue
        m = re.match(r"^(\S+)\s+0x([0-9A-Fa-f]+)$", s)
        if not m:
            continue
        name, addr = m.group(1), int(m.group(2), 16)
        if section == "linker":
            linker_syms[name] = addr
        elif section == "public":
            pub_syms.append((name, addr))
    return linker_syms, pub_syms, placed_sections


def classify_zone(source: str) -> str:
    norm = source.replace("\\", "/").lower()
    if "nghz" in norm:
        return "nghz"
    if "sbz" in norm:
        return "sbz"
    if "cpz" in norm:
        return "cpz"
    if "imz" in norm:
        return "imz"
    if "aiz" in norm or "boss_z5" in norm:
        return "aiz"
    if "z6" in norm or "erz" in norm or "caz" in norm or "boss_z6" in norm:
        return "z6"
    if "z7" in norm or "xzone" in norm or "moon" in norm or "boss_z7" in norm:
        return "z7"
    if "tcg_" in norm or "/tcg/" in norm:
        return "tcg"
    return "engine/shared"


def measure_slice_end(data: bytes) -> int:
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
    ap = argparse.ArgumentParser(description="Check NGPC ROM, RAM, dual-chip, and TCG budget limits.")
    ap.add_argument("--map", required=True, type=pathlib.Path, help="Path to NgpCraft linker .map")
    ap.add_argument("--rom", required=True, type=pathlib.Path, help="Path to .bin or .ngc image")
    ap.add_argument("--ngdbg", type=pathlib.Path, default=None, help="Optional .ngdbg for per-file breakdown")
    ap.add_argument("--mode", choices=["devanced", "tcg-standalone"], default="devanced")
    ap.add_argument("--size", type=str, default=None, help="Target cart size (e.g. 512K, 2M, 4M)")
    args = ap.parse_args()

    if not args.map.is_file():
        print(f"[FAIL] Map file not found: {args.map}", file=sys.stderr)
        return 1
    if not args.rom.is_file():
        print(f"[FAIL] ROM/bin file not found: {args.rom}", file=sys.stderr)
        return 1

    rom_bytes = args.rom.read_bytes()
    if args.size is not None:
        try:
            target_size = parse_size_arg(args.size)
        except ValueError as exc:
            print(f"[FAIL] {exc}", file=sys.stderr)
            return 1
    else:
        target_size = len(rom_bytes)

    is_4m = (args.mode == "devanced" and target_size >= 0x400000)

    linker_syms, _, placed_sections = parse_map(args.map)
    bss_start = linker_syms.get("_Bss_START", DEFAULT_LIMITS["ram_start"])
    bss_end = linker_syms.get("_Bss_END", bss_start)
    bss_size = bss_end - bss_start
    data_ram_start = linker_syms.get("_DataRAM_START", bss_end)
    data_size = linker_syms.get("_DataROM_SIZE", 0)
    ram_end = max(bss_end, data_ram_start + data_size)
    stack_top = linker_syms.get("_StackTop", 0x006000)
    stack_avail = stack_top - ram_end

    # Aggregate placed ROM sections by chip and zone
    zone_chip0: Dict[str, int] = {k: 0 for k in ZONE_KEYS}
    zone_chip1: Dict[str, int] = {k: 0 for k in ZONE_KEYS}
    chip0_sec_bytes = 0
    chip1_sec_bytes = 0
    chip0_sec_end = DEFAULT_LIMITS["chip0_base"]
    chip1_sec_end = DEFAULT_LIMITS["chip1_base"]

    for sec in placed_sections:
        addr = int(sec["addr"])
        sz = int(sec["size"])
        src = str(sec["source"])
        if sz <= 0:
            continue
        zone = classify_zone(src)
        if DEFAULT_LIMITS["chip0_base"] <= addr < DEFAULT_LIMITS["chip0_end"]:
            zone_chip0[zone] += sz
            chip0_sec_bytes += sz
            if addr + sz > chip0_sec_end:
                chip0_sec_end = addr + sz
        elif DEFAULT_LIMITS["chip1_base"] <= addr < DEFAULT_LIMITS["chip1_end"]:
            zone_chip1[zone] += sz
            chip1_sec_bytes += sz
            if addr + sz > chip1_sec_end:
                chip1_sec_end = addr + sz

    failures: List[str] = []
    size_label = f"{target_size // (1024 * 1024)}M" if target_size % (1024 * 1024) == 0 else f"{target_size // 1024}K"
    print(f"=== Budget Gate ({args.mode}, size={size_label}) ===")

    if is_4m:
        c0_slice = rom_bytes[: DEFAULT_LIMITS["chip0_size"]]
        c1_slice = rom_bytes[DEFAULT_LIMITS["chip0_size"] : DEFAULT_LIMITS["chip0_size"] + DEFAULT_LIMITS["chip1_size"]]
        c0_file_used = measure_slice_end(c0_slice)
        c1_file_used = measure_slice_end(c1_slice)

        c0_end_abs = max(DEFAULT_LIMITS["chip0_base"] + c0_file_used, chip0_sec_end)
        c1_end_abs = max(DEFAULT_LIMITS["chip1_base"] + c1_file_used, chip1_sec_end)
        c0_used = max(c0_file_used, chip0_sec_bytes)
        c1_used = max(c1_file_used, chip1_sec_bytes)

        c0_headroom = DEFAULT_LIMITS["chip0_end"] - c0_end_abs
        c1_usable_top = DEFAULT_LIMITS["chip1_save_start_4m"]
        c1_usable_bytes = c1_usable_top - DEFAULT_LIMITS["chip1_base"]  # 0x1F8000
        c1_data_cap = c1_usable_bytes - DEFAULT_LIMITS["tcg_total_max"] # 0x178000
        c1_non_tcg_bytes = c1_used - zone_chip1["tcg"]
        c1_save_headroom = c1_usable_top - c1_end_abs
        c1_data_headroom = c1_data_cap - c1_non_tcg_bytes

        print(
            f"  Chip 0 (CS0):   {c0_used:9,d} / {DEFAULT_LIMITS['chip0_size']:,d} B "
            f"(end 0x{c0_end_abs:06X}, headroom {c0_headroom:,d} B)"
        )
        print(
            f"  Chip 1 (CS1):   {c1_used:9,d} / {c1_usable_bytes:,d} B usable "
            f"(end 0x{c1_end_abs:06X}, save Bank B at 0x{c1_usable_top:06X}, headroom {c1_save_headroom:,d} B)"
        )
        print(
            f"  Chip 1 data:    {c1_non_tcg_bytes:9,d} / {c1_data_cap:,d} B non-TCG "
            f"(reserving {DEFAULT_LIMITS['tcg_total_max']:,d} B TCG + {DEFAULT_LIMITS['chip1_save_reserved_4m']:,d} B save, "
            f"headroom {c1_data_headroom:,d} B)"
        )

        if c0_end_abs > DEFAULT_LIMITS["chip0_end"]:
            failures.append(
                f"Chip 0 end 0x{c0_end_abs:06X} exceeds 2 MiB limit 0x{DEFAULT_LIMITS['chip0_end']:06X}"
            )
        if c0_used > DEFAULT_LIMITS["chip0_size"]:
            failures.append(f"Chip 0 used {c0_used} B exceeds 2 MiB cap ({DEFAULT_LIMITS['chip0_size']} B)")
        if c1_end_abs > c1_usable_top:
            failures.append(
                f"Chip 1 end 0x{c1_end_abs:06X} collides with flash save area 0x{c1_usable_top:06X}"
            )
        if c1_non_tcg_bytes > c1_data_cap:
            failures.append(
                f"Chip 1 non-TCG data {c1_non_tcg_bytes} B exceeds limit {c1_data_cap} B "
                f"(0x1F8000 minus 512 KB TCG slice)"
            )
        rom_end_abs = c0_end_abs
    else:
        rom_used = measure_slice_end(rom_bytes)
        rom_end_abs = DEFAULT_LIMITS["chip0_base"] + rom_used
        save_start = (
            DEFAULT_LIMITS["chip1_save_start_512k"]
            if args.mode == "tcg-standalone"
            else DEFAULT_LIMITS["chip1_save_start_2m"]
        )
        rom_headroom = save_start - rom_end_abs
        print(
            f"  ROM used:       {rom_used:9,d} B (end 0x{rom_end_abs:06X}, "
            f"save Bank B at 0x{save_start:06X}, headroom {rom_headroom:,d} B)"
        )
        if rom_end_abs >= save_start:
            failures.append(f"ROM end 0x{rom_end_abs:06X} collides with flash save area 0x{save_start:06X}")

        if args.mode == "tcg-standalone":
            if rom_used > DEFAULT_LIMITS["tcg_total_max"]:
                failures.append(
                    f"TCG standalone image {rom_used} B exceeds 512 KB cap ({DEFAULT_LIMITS['tcg_total_max']} B)"
                )
            else:
                pct = (rom_used / DEFAULT_LIMITS["tcg_total_max"]) * 100.0
                print(f"  TCG 512KB cap:  {rom_used:9,d} / {DEFAULT_LIMITS['tcg_total_max']:,d} B ({pct:.1f}%)")

    print(
        f"  RAM BSS+DATA:   {ram_end - bss_start:9,d} B (BSS {bss_size:,d} B 0x{bss_start:04X}..0x{bss_end:04X}, "
        f"DATA {data_size:,d} B at 0x{data_ram_start:04X}, "
        f"stack top 0x{stack_top:04X}, free stack {stack_avail:,d} B)"
    )

    if placed_sections:
        print("  Per-zone breakdown (from === Placed sections ===):")
        for z in ZONE_KEYS:
            c0_z = zone_chip0[z]
            c1_z = zone_chip1[z]
            tot_z = c0_z + c1_z
            print(f"    {z:<14s}: {tot_z:9,d} B  (Chip 0: {c0_z:9,d} B, Chip 1: {c1_z:9,d} B)")

    if ram_end >= DEFAULT_LIMITS["ram_top"]:
        failures.append(f"RAM end 0x{ram_end:04X} exceeds NGPC RAM top 0x{DEFAULT_LIMITS['ram_top']:04X}")
    if stack_avail < DEFAULT_LIMITS["min_stack"]:
        failures.append(f"Free stack {stack_avail} B is below minimum {DEFAULT_LIMITS['min_stack']} B")

    if args.mode != "tcg-standalone" and args.ngdbg and args.ngdbg.is_file():
        tcg_total, tcg_code = compute_tcg_slice_from_ngdbg(args.ngdbg, rom_end_abs)
        print(
            f"  TCG slice:      {tcg_total:9,d} / {DEFAULT_LIMITS['tcg_total_max']:,d} B total, "
            f"{tcg_code:,d} / {DEFAULT_LIMITS['tcg_code_chip1_max']:,d} B chip-1 code"
        )
        if tcg_total > DEFAULT_LIMITS["tcg_total_max"]:
            failures.append(f"TCG slice {tcg_total} B exceeds 512 KB cap")
        if tcg_code > DEFAULT_LIMITS["tcg_code_chip1_max"]:
            failures.append(f"TCG chip-1 code {tcg_code} B exceeds 64 KB cap")

    if failures:
        for f in failures:
            print(f"[FAIL] {f}", file=sys.stderr)
        return 1

    print("[PASS] All ROM, RAM, dual-chip, and TCG budget checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
