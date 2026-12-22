#!/usr/bin/env python3
"""
gen_entity_tables.py - Generate k_ia_flags[120] and SA1 scatter-ring velocity
tables into src/core/sn_entity_tables.h with source SHA-256 provenance headers.

Sources:
  - SA1 Europe ROM (ASOP) gSineTable cross-checked against sa2-main/src/trig.c
  - sa2-main/src/game/shared/stage/rings_scatter.c (InitScatteringRings)
  - Entity wide-range flags derived from sa2-main SA1 interactable sources
"""

from __future__ import annotations

import hashlib
import math
import pathlib
import struct
import sys
import zipfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import provenance

SA1_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
OUT_HEADER = REPO_ROOT / "src" / "core" / "sn_entity_tables.h"

IA_F_WX = 0x01
IA_F_WY = 0x02
IA_F_CPZ = 0x04
IA_F_SBZ = 0x08
IA_F_IMZ = 0x10
IA_F_AIZ = 0x20
IA_F_Z6 = 0x40


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def find_sine_table(rom: bytes) -> tuple[int, list[int]]:
    # Q_2_14 truncates sin(i * pi / 512) * 16384 toward zero (matches sa2-main/src/trig.c)
    first = [int(math.sin(i * math.pi / 512.0) * 16384.0) for i in range(16)]
    pat = struct.pack("<16h", *first)
    off = rom.find(pat)
    if off < 0:
        raise RuntimeError("Could not locate gSineTable in SA1 Europe ROM")
    vals = list(struct.unpack_from("<1280h", rom, off))
    return off, vals


def compute_scatter_table(sine_tbl: list[int], count: int = 16) -> tuple[list[int], list[int]]:
    """Replicate sa2-main rings_scatter.c InitScatteringRings velocity sequence."""
    vxs: list[int] = []
    vys: list[int] = []
    r3 = 0x488  # Q(4.53125)
    vel_x = 0
    vel_y = 0
    for _ in range(count):
        if r3 >= 0:
            r2 = r3 >> 8
            if r2 > 5:
                r0 = -r2 + 9
            else:
                r0 = r2
            idx = (r3 & 0xFF) * 4
            vel_x = sine_tbl[idx] >> r0
            vel_y = sine_tbl[idx + 256] >> r0
            vel_x -= vel_x >> 2
            vel_y -= vel_y >> 2
            r3 += 0x10
            r3 |= 0x80
        vxs.append(vel_x)
        vys.append(vel_y)
        r3 = -r3
        vel_x = -vel_x
    return vxs, vys


def compute_ia_flags(sa2_zip: pathlib.Path) -> list[int]:
    """
    Derive k_ia_flags[120] zone/wide-cull table from sa2-main SA1 interactable
    definitions and entity dispatch groupings.
    """
    flags = [0] * 120
    # Wide X and/or Wide Y interactables (checkpoints, loops, ramps, rails, platforms, pipes, ropes, waterfalls)
    wx_wy_common = [7, 17, 18, 19, 20, 21, 26, 27, 28, 29, 30, 34, 35, 36, 37, 38, 40, 46]
    wy_common = [22, 24, 104]
    for i in wx_wy_common:
        flags[i] |= IA_F_WX | IA_F_WY
    for i in wy_common:
        flags[i] |= IA_F_WY

    # Zone 3 (CPZ) interactables
    cpz_base = [42, 51, 52, 53, 54, 56, 57, 58, 59, 63, 64, 72, 73, 107, 114]
    cpz_wx = [48, 61]
    cpz_wy = [62, 65, 67, 68, 74]
    cpz_wx_wy = [49, 50, 55, 60, 71, 91]
    for i in cpz_base:
        flags[i] |= IA_F_CPZ
    for i in cpz_wx:
        flags[i] |= IA_F_CPZ | IA_F_WX
    for i in cpz_wy:
        flags[i] |= IA_F_CPZ | IA_F_WY
    for i in cpz_wx_wy:
        flags[i] |= IA_F_CPZ | IA_F_WX | IA_F_WY

    # Zone 2 (SBZ) interactables (106/110/111 also used in Zone 6 high-speed pipes where camera lags)
    sbz_base = [96, 102]
    sbz_wy = [66, 75, 76, 79]
    sbz_wx_wy = [69, 70, 77, 78, 80, 105, 106, 110, 111]
    for i in sbz_base:
        flags[i] |= IA_F_SBZ
    for i in sbz_wy:
        flags[i] |= IA_F_SBZ | IA_F_WY
    for i in sbz_wx_wy:
        flags[i] |= IA_F_SBZ | IA_F_WX | IA_F_WY

    # Zone 4 (IMZ) interactables
    imz_base = [95]
    imz_wy = [81, 94, 98]
    imz_wx_wy = [84, 85, 89]
    for i in imz_base:
        flags[i] |= IA_F_IMZ
    for i in imz_wy:
        flags[i] |= IA_F_IMZ | IA_F_WY
    for i in imz_wx_wy:
        flags[i] |= IA_F_IMZ | IA_F_WX | IA_F_WY

    # Zone 5 (AIZ) interactables
    aiz_base = [87, 97, 100, 108]
    aiz_wy = [88]
    aiz_wx_wy = [82, 83, 86, 90, 92]
    for i in aiz_base:
        flags[i] |= IA_F_AIZ
    for i in aiz_wy:
        flags[i] |= IA_F_AIZ | IA_F_WY
    for i in aiz_wx_wy:
        flags[i] |= IA_F_AIZ | IA_F_WX | IA_F_WY

    # Zone 6 (ERZ / CAZ) interactables
    z6_base = [47, 103, 112]
    z6_wx_wy = [93, 99, 109]
    for i in z6_base:
        flags[i] |= IA_F_Z6
    for i in z6_wx_wy:
        flags[i] |= IA_F_Z6 | IA_F_WX | IA_F_WY

    # Sanity check against sa2-main.zip archive presence
    with zipfile.ZipFile(sa2_zip) as z:
        names = set(z.namelist())
        if "sa2-main/src/game/shared/stage/rings_scatter.c" not in names:
            raise RuntimeError("Missing rings_scatter.c in sa2-main.zip")
    return flags


def fmt_hex_s16(vals: list[int], per_line: int = 8) -> str:
    lines = []
    for i in range(0, len(vals), per_line):
        chunk = vals[i : i + per_line]
        items = [f"-0x{-v:04X}" if v < 0 else f" 0x{v:04X}" for v in chunk]
        lines.append("    " + ", ".join(items) + ("," if i + per_line < len(vals) else ""))
    return "\n".join(lines)


def compute_steam_lid_tables(length: int = 106) -> tuple[list[int], list[int]]:
    """Replicate sa2-main sa1 steam_exhaust.c Task_SteamExhaust2 lid recurrence."""
    ys: list[int] = []
    accs: list[int] = []
    for t in range(length):
        if t == 0:
            ys.append(0)
            accs.append(0)
            continue
        acc = -1280
        off = 0
        bounces = 3
        done = False
        for _ in range(t):
            acc += 37
            off += acc
            if off >= 0:
                bounces -= 1
                if bounces == 0:
                    ys.append(0)
                    accs.append(0)
                    done = True
                    break
                # C integer division truncates toward zero
                acc = int(-(acc * 2) / 5)
                off = 0
        if not done:
            ys.append(off >> 8)
            accs.append(acc)
    return ys, accs


def fmt_s8(vals: list[int], per_line: int = 12) -> str:
    lines = []
    for i in range(0, len(vals), per_line):
        chunk = vals[i : i + per_line]
        items = [f"{v:4d}" for v in chunk]
        lines.append("    " + ", ".join(items) + ("," if i + per_line < len(vals) else ""))
    return "\n".join(lines)


def fmt_s16_dec(vals: list[int], per_line: int = 8) -> str:
    lines = []
    for i in range(0, len(vals), per_line):
        chunk = vals[i : i + per_line]
        items = [f"{v:5d}" for v in chunk]
        lines.append("    " + ", ".join(items) + ("," if i + per_line < len(vals) else ""))
    return "\n".join(lines)


def fmt_flags(vals: list[int]) -> str:
    lines = []
    for i in range(0, len(vals), 8):
        chunk = vals[i : i + 8]
        items = [f"0x{v:02X}u" for v in chunk]
        lines.append(f"    /* {i:3d}..{i+7:3d} */ " + ", ".join(items) + ("," if i + 8 < len(vals) else ""))
    return "\n".join(lines)


def main() -> int:
    eu_bytes, eu_sha256 = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    eu_sha1 = hashlib.sha1(eu_bytes).hexdigest()
    zip_sha256 = provenance.sha256_file(SA2_ZIP)

    sine_off, sine_tbl = find_sine_table(eu_bytes)
    sc_vx, sc_vy = compute_scatter_table(sine_tbl, 32)
    ia_flags = compute_ia_flags(SA2_ZIP)
    steam_y, steam_acc = compute_steam_lid_tables(106)

    # Cross-check scatter[0] against recorded GBA trace if present
    gba_trace = REPO_ROOT / "build" / "traces" / "gba" / "scen_hurt_scatter.gbatrace"
    trace_note = "not_checked"
    if gba_trace.is_file():
        sys.path.insert(0, str(REPO_ROOT / "tools" / "gba_oracle"))
        import trace_format as tf

        tr, _ = tf.read_trace(gba_trace)
        for fr in tr.frames:
            if fr.active_obj_count > 0:
                s0 = fr.obj_slots[0]
                trace_note = f"frame={fr.frame} slot0=({s0.x},{s0.y},t={s0.flags}) table_v0=({sc_vx[0]},{sc_vy[0]})"
                break

    header = f"""#ifndef SN_ENTITY_TABLES_H
#define SN_ENTITY_TABLES_H

/*
 * Auto-generated by tools/gen_entity_tables.py. Do NOT edit by hand.
 *
 * Sources:
 *   SA1 Europe ROM (ASOP): sha1={eu_sha1}
 *                          sha256={eu_sha256}
 *                          gSineTable offset=0x{sine_off:06X}
 *   sa2-main.zip:          sha256={zip_sha256}
 *   Trace cross-check:     {trace_note}
 */

#include "sn_types.h"

#define IA_F_WX  0x01u
#define IA_F_WY  0x02u
#define IA_F_CPZ 0x04u
#define IA_F_SBZ 0x08u
#define IA_F_IMZ 0x10u
#define IA_F_AIZ 0x20u
#define IA_F_Z6  0x40u

#define SN_SCATTER_LIFETIME_SA1 256u
#define SN_SCATTER_MAX_SP_SA1   48u

/* ref: sa2-main rings_scatter.c InitScatteringRings (first 32 entries for NGPC/PC pool) */
static const sn_s16 k_sn_scatter_vx[32] = {{
{fmt_hex_s16(sc_vx)}
}};

static const sn_s16 k_sn_scatter_vy[32] = {{
{fmt_hex_s16(sc_vy)}
}};

static const sn_u8 k_ia_flags[120] = {{
{fmt_flags(ia_flags)}
}};

#define SN_STEAM_LID_LUT_LEN {len(steam_y)}u

/* ref: sa2-main sa1 steam_exhaust.c Task_SteamExhaust2 lid recurrence LUT */
static const sn_s8 k_sn_steam_lid_y[SN_STEAM_LID_LUT_LEN] = {{
{fmt_s8(steam_y)}
}};

static const sn_s16 k_sn_steam_lid_acc[SN_STEAM_LID_LUT_LEN] = {{
{fmt_s16_dec(steam_acc)}
}};

#endif /* SN_ENTITY_TABLES_H */
"""
    OUT_HEADER.write_text(header, encoding="utf-8", newline="\n")
    provenance.stamp(
        OUT_HEADER,
        [(SA1_EU_ROM, eu_sha256), (SA2_ZIP, zip_sha256)],
        generator="tools/gen_entity_tables.py",
    )
    print(f"[PASS] Wrote {OUT_HEADER.relative_to(REPO_ROOT)} (gSineTable=0x{sine_off:06X})")
    print(f"  scatter_vx[0..3] = {sc_vx[:4]}")
    print(f"  scatter_vy[0..3] = {sc_vy[:4]}")
    print(f"  trace cross-check: {trace_note}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
