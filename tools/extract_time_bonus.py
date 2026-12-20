#!/usr/bin/env python3
"""
extract_time_bonus.py - Extract the SA1 Act Clear time bonus tier table directly
from the verified SA1 Europe GBA ROM (CreateStageResults, 0x08057520..0x080575CF).

Decodes the Thumb comparison + literal-pool ladder in the ROM binary and emits
src/core/sn_time_bonus_table.h with source SHA-256 provenance headers.
"""

from __future__ import annotations

import hashlib
import pathlib
import struct
import sys
from typing import List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import provenance

SA1_EU_ROM = (
    REPO_ROOT
    / "reference"
    / "sonic_advance"
    / "roms"
    / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
)
OUT_HEADER = REPO_ROOT / "src" / "core" / "sn_time_bonus_table.h"

# CreateStageResults time-bonus ladder inside SA1 Europe (ASOP) ROM
LADDER_START = 0x057520
LADDER_END = 0x0575BA
FRAMES_PER_SEC = 60


def _read_u16(rom: bytes, off: int) -> int:
    return struct.unpack_from("<H", rom, off)[0]


def _read_u32(rom: bytes, off: int) -> int:
    return struct.unpack_from("<I", rom, off)[0]


def _decode_thumb_ldr_pc(rom: bytes, pc: int) -> Tuple[int, int, int]:
    """Decode Thumb `ldr Rd, [pc, #imm8*4]` at file offset `pc`. Returns (rd, pool_off, val)."""
    hw = _read_u16(rom, pc)
    if (hw & 0xF800) != 0x4800:
        raise ValueError(f"Expected Thumb PC-relative ldr at 0x{pc:06X}, got 0x{hw:04X}")
    rd = (hw >> 8) & 0x7
    imm8 = hw & 0xFF
    pool_off = ((pc + 4) & ~3) + (imm8 * 4)
    return rd, pool_off, _read_u32(rom, pool_off)


def extract_time_bonus_tiers(rom: bytes) -> Tuple[List[Tuple[int, int, int, int]], int]:
    """
    Walk the Thumb instruction ladder at 0x057520..0x0575BA in SA1 Europe ROM.
    Returns:
      tiers: list of (min_secs, bonus_points, threshold_frames, pool_off) descending by min_secs
      default_bonus: bonus when courseTime < smallest threshold (under 0:30)
    """
    tiers: List[Tuple[int, int, int, int]] = []
    pc = LADDER_START

    # First 8 tiers follow the pattern:
    #   ldr r0, [pc, #imm]   ; threshold_frames - 1
    #   cmp r4, r0           ; 0x4284
    #   bls next_tier        ; 0xD9xx
    #   <load r6 = bonus>    ; either movs r6,#imm [+ lsls r6,#sh] OR ldr r6,[pc,#imm]
    #   b done               ; 0xE0xx
    while pc < 0x0575B0:
        rd0, pool_off, raw_thr = _decode_thumb_ldr_pc(rom, pc)
        if rd0 != 0:
            raise ValueError(f"Expected ldr r0 at 0x{pc:06X}, got r{rd0}")
        cmp_hw = _read_u16(rom, pc + 2)
        bls_hw = _read_u16(rom, pc + 4)
        if cmp_hw != 0x4284 or (bls_hw & 0xFF00) != 0xD900:
            raise ValueError(
                f"Unexpected cmp/bls at 0x{pc+2:06X}: 0x{cmp_hw:04X} 0x{bls_hw:04X}"
            )
        next_pc = (pc + 4) + 4 + ((bls_hw & 0xFF) * 2)

        # Decode bonus value loaded into r6 at pc + 6
        b_pc = pc + 6
        hw0 = _read_u16(rom, b_pc)
        if (hw0 & 0xFF00) == 0x2600:
            # movs r6, #imm8
            bonus = hw0 & 0xFF
            hw1 = _read_u16(rom, b_pc + 2)
            if (hw1 & 0xF83F) == 0x0036:
                # lsls r6, r6, #imm5
                shift = (hw1 >> 6) & 0x1F
                bonus <<= shift
        elif (hw0 & 0xFF00) == 0x4E00:
            # ldr r6, [pc, #imm8*4]
            rd6, _bpool, bonus = _decode_thumb_ldr_pc(rom, b_pc)
            if rd6 != 6:
                raise ValueError(f"Expected ldr r6 at 0x{b_pc:06X}, got r{rd6}")
        else:
            raise ValueError(f"Unsupported bonus load opcode at 0x{b_pc:06X}: 0x{hw0:04X}")

        thr_frames = raw_thr + 1
        if thr_frames % FRAMES_PER_SEC != 0:
            raise ValueError(f"Threshold {thr_frames} frames at 0x{pool_off:06X} not divisible by 60")
        tiers.append((thr_frames // FRAMES_PER_SEC, bonus, thr_frames, pool_off))
        pc = next_pc

    # Final tier at 0x0575B0:
    #   0x0575B0: ldr r0, [pc, #imm]  ; TIME(0,30) - 1
    #   0x0575B2: ldr r6, [pc, #imm]  ; default bonus (< 0:30)
    #   0x0575B4: cmp r4, r0          ; 0x4284
    #   0x0575B6: bls done            ; 0xD900
    #   0x0575B8: ldr r6, [pc, #imm]  ; bonus for >= 0:30
    rd0, pool_off, raw_thr = _decode_thumb_ldr_pc(rom, 0x0575B0)
    rd6_def, _def_pool, default_bonus = _decode_thumb_ldr_pc(rom, 0x0575B2)
    cmp_hw = _read_u16(rom, 0x0575B4)
    bls_hw = _read_u16(rom, 0x0575B6)
    rd6_ge, _ge_pool, ge_bonus = _decode_thumb_ldr_pc(rom, 0x0575B8)
    if rd0 != 0 or rd6_def != 6 or rd6_ge != 6 or cmp_hw != 0x4284 or bls_hw != 0xD900:
        raise ValueError("Final time-bonus tier at 0x0575B0 did not match expected Thumb sequence")

    thr_frames = raw_thr + 1
    if thr_frames % FRAMES_PER_SEC != 0:
        raise ValueError(f"Final threshold {thr_frames} frames not divisible by 60")
    tiers.append((thr_frames // FRAMES_PER_SEC, ge_bonus, thr_frames, pool_off))

    return tiers, default_bonus


def main() -> int:
    eu_bytes, eu_sha256 = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    eu_sha1 = hashlib.sha1(eu_bytes).hexdigest()

    tiers, default_bonus = extract_time_bonus_tiers(eu_bytes)

    # Sanity-check monotonic descending thresholds and ascending bonuses
    for i in range(1, len(tiers)):
        if not (tiers[i - 1][0] > tiers[i][0]):
            raise ValueError(f"Non-descending thresholds at index {i}: {tiers}")
        if not (tiers[i - 1][1] < tiers[i][1]):
            raise ValueError(f"Non-ascending bonuses at index {i}: {tiers}")
    if default_bonus <= tiers[-1][1]:
        raise ValueError(f"Default bonus {default_bonus} not greater than last tier {tiers[-1][1]}")

    secs_rows = []
    pts_rows = []
    for min_secs, bonus, thr_frames, pool_off in tiers:
        mins = min_secs // 60
        secs = min_secs % 60
        secs_rows.append(
            f"    {min_secs:3d}u  /* >= {mins}:{secs:02d} ({thr_frames:5d}f, pool 0x{pool_off:06X}) */"
        )
        pts_rows.append(
            f"    {bonus:5d}UL  /* >= {mins}:{secs:02d} */"
        )
    secs_str = ",\n".join(secs_rows)
    pts_str = ",\n".join(pts_rows)

    header = f"""#ifndef SN_TIME_BONUS_TABLE_H
#define SN_TIME_BONUS_TABLE_H

/*
 * Auto-generated by tools/extract_time_bonus.py. Do NOT edit by hand.
 *
 * Extracted from SA1 Europe ROM (ASOP) CreateStageResults (0x08057520..0x080575CF):
 *   sha1={eu_sha1}
 *   sha256={eu_sha256}
 */

#include "sn_types.h"

#define SN_TIME_BONUS_TIER_COUNT {len(tiers)}u
#define SN_TIME_BONUS_DEFAULT    {default_bonus}UL

/* Descending by min_secs: first tier with timer_secs >= min_secs wins. */
static const sn_u16 k_sn_time_bonus_min_secs[SN_TIME_BONUS_TIER_COUNT] = {{
{secs_str}
}};

static const sn_u32 k_sn_time_bonus_points[SN_TIME_BONUS_TIER_COUNT] = {{
{pts_str}
}};

#endif /* SN_TIME_BONUS_TABLE_H */
"""
    OUT_HEADER.write_text(header, encoding="utf-8", newline="\n")
    provenance.stamp(
        OUT_HEADER,
        [(SA1_EU_ROM, eu_sha256)],
        generator="tools/extract_time_bonus.py",
        notes=[
            f"SA1 Europe CreateStageResults 0x{LADDER_START:06X}..0x{LADDER_END:06X}: "
            f"{len(tiers)} tiers + default {default_bonus}"
        ],
    )
    print(f"[PASS] Wrote {OUT_HEADER.relative_to(REPO_ROOT)} ({len(tiers)} tiers, default={default_bonus})")
    for min_secs, bonus, thr_frames, pool_off in tiers:
        print(f"  >= {min_secs:3d}s ({thr_frames:5d}f @ 0x{pool_off:06X}) -> {bonus}")
    print(f"  <  {tiers[-1][0]:3d}s (default)              -> {default_bonus}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
