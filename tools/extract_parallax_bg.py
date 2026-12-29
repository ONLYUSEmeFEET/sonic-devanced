#!/usr/bin/env python3
"""
extract_parallax_bg.py - Extract GBA Sonic Advance (Europe ASOP) Zone 1-7 BG layers
directly from the hash-verified ROM into K2GE 2bpp VRAM tiles (slots 256..319, max 64
tiles/zone) and full 32x32 hardware SCR2 tilemaps using SCR2 palettes 4..11, paired with
retail GBA scroll modes (stage-proportional non-wrapping vistas vs 2D repeating interior walls).

All procedural programmer art has been removed; all zones extract GBA SA1 BG layers.
Zone 5 (Angel Island Zone), Zone 6 (Egg Rocket / Cosmic Angel), and Zone 7 (X-Zone /
The Moon Zone) arrays are placed in Chip 1 (f_const2).
Downsampling and tile pruning (to <= 64 VRAM tiles/zone) are logged in docs/divergences.md.
"""

from __future__ import annotations

import pathlib
import struct
import sys
from typing import Dict, List, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import k2ge_palette_from_gba as kpal
import provenance

SA1_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

VRAM_BG_BASE = 256
VRAM_BG_END = 320
VRAM_BG_MAX_TILES = 64
SCR2_PAL_BASE = 4  # Palettes 4..11 (8 palettes); 0..2 reserved for ui_overlay
BG_MAP_W = 32
BG_MAP_H = 32      # Full 256x256 px hardware SCR2 tilemap
ALPHA_MISMATCH_PENALTY = 180
FLAT_SEAM_STEP_PENALTY = 45000  # Mach-band penalty when src_A == src_B across tile edge yet q_A != q_B

BG_MODE_PROP = 0      # Retail GBA proportional non-wrapping stage vista
BG_MODE_REPEAT = 1    # Retail GBA 2D repeating interior wall ((cam >> 2) & 0xFF)
BG_MODE_VERT_LOOP = 2 # Retail GBA vertical auto-scrolling ascent (Egg Rocket clouds / space)

# Per-zone SCR2 VRAM base (must sit strictly above max SCR1 FG + special SCR1 slots, ending <= 320).
ZONE_VRAM_BASE = {
    "z1_nghz":       144,  # NGHZ1/2 FG max=143 -> 176 tiles (144..319)
    "z2_sbz":        175,  # SBZ1 FG max=166 -> 145 tiles (lossless: 56)
    "z2_sbz2":       175,  # SBZ1/2 FG max=174 -> 145 tiles (lossless: 38)
    "z3_cpz":        203,  # CPZ1 FG max=198, CPZ2_BOSS3_PIPE 166..202 -> 117 tiles (203..319)
    "z4_imz":        255,  # IMZ1 FG max=254 -> 65 tiles (255..319)
    "z4_imz_cavern": 255,  # IMZ1 FG max=254 -> 65 tiles (255..319)
    "z5_aiz":        235,  # AIZ1 FG max=234 -> 85 tiles (235..319)
    "z6_erz_launch": 254,  # Z6A1 FG max=253 -> 66 tiles (254..319)
    "z6_erz_sunset": 254,  # Z6A1 FG max=253 -> 66 tiles (254..319)
    "z6_erz_clouds": 254,  # Z6A1 FG max=253 -> 66 tiles (254..319)
    "z6_erz_space":  254,  # Z6A1 FG max=253 -> 66 tiles (lossless: 9)
    "z6_caz":        121,  # Z6A2 FG max=120 -> 199 tiles (lossless: ~187)
    "z7_xzone":      107,  # Z7A1 FG max=100 + SN_Z7_FALL 101..106 -> 213 tiles (107..319)
    "z7_moon":       103,  # BOSS_XTRA_SCR1 1..102 -> 217 tiles (lossless: ~189)
}

# Verified act FG gfx files and special SCR1 slot ceilings per parallax background:
ZONE_SCR1_GUARD = {
    "z1_nghz":       (["nghz_act1_gfx.c", "nghz_act2_gfx.c"], 0),
    "z2_sbz":        (["sbz_act1_gfx.c"], 0),
    "z2_sbz2":       (["sbz_act1_gfx.c", "sbz_act2_gfx.c"], 0),
    "z3_cpz":        (["cpz_act1_gfx.c", "cpz_act2_gfx.c"], 202),  # CPZ2_BOSS3_PIPE relocated to 166..202
    "z4_imz":        (["imz_act1_gfx.c", "imz_act2_gfx.c"], 0),
    "z4_imz_cavern": (["imz_act1_gfx.c", "imz_act2_gfx.c"], 0),
    "z5_aiz":        (["aiz_act1_gfx.c", "aiz_act2_gfx.c"], 0),
    "z6_erz_launch": (["z6_act1_gfx.c"], 0),
    "z6_erz_sunset": (["z6_act1_gfx.c"], 0),
    "z6_erz_clouds": (["z6_act1_gfx.c"], 0),
    "z6_erz_space":  (["z6_act1_gfx.c"], 0),
    "z6_caz":        (["z6_act2_gfx.c"], 0),
    "z7_xzone":      (["z7_act1_gfx.c"], 106),                     # SN_Z7_FALL relocated to 101..106
    "z7_moon":       (["z7_act2_gfx.c"], 102),                     # BOSS_XTRA_SCR1 1..102
}

# Verified SA1 Europe (ASOP) ROM offsets for Zone 1-7 BG layers:
# (name, zone_key, tiles_off, tiles_bytes, tm_off, tm_w, tm_h, pal_off, row_start,
#  tile_period_cols, sky_key_dist2, mirror_half, col_start, chip1,
#  scroll_mode, base_x, span_x, base_y, span_y)
ZONE_ROM_SPECS = [
    ("z1_nghz",       "nghz",       0x634378,  6656, 0x635D78, 32,  32, 0x4AE574,  0, 32, 0, False,  0, False, BG_MODE_PROP,      0, 96,  0,  32),
    ("z2_sbz",        "sbz",        0x636594,  5120, 0x637994, 32,  64, 0x4DD5D4, 40, 32, 0, False,  0, False, BG_MODE_PROP,      0, 96, 32,  16),
    ("z3_cpz",        "cpz",        0x6389B0,  4608, 0x639BB0, 32,  32, 0x50E08C,  0, 32, 0, False,  0, False, BG_MODE_PROP,      0, 96,  0, 136),
    ("z4_imz",        "imz",        0x63A3CC, 16384, 0x63E3CC, 32,  64, 0x544840,  2, 32, 0, False,  0, False, BG_MODE_PROP,      0, 96,  0, 104),
    ("z5_aiz",        "aiz",        0x63F3E8,  9216, 0x6417E8, 30,  20, 0x57EF0C,  0, 32, 0, False,  0, True,  BG_MODE_PROP,      0, 80,  0,  40),
    ("z6_erz_launch", "erz",        0x641CB4, 20480, 0x646CB4, 32, 128, 0x5B8D24, 96, 32, 0, False,  0, True,  BG_MODE_PROP,      0, 48,  0,  24),
    ("z6_caz",        "caz",        0x648CD0, 10240, 0x64B4D0, 64,  29, 0x5D7114,  0, 32, 0, False, 16, True,  BG_MODE_PROP,      0, 96,  0, 112),
    ("z7_xzone",      "xzone",      0x64C36C, 20480, 0x65136C, 37,  23, 0x5F1574,  0, 32, 0, False,  5, True,  BG_MODE_PROP,      0, 96,  0,  56),
    ("z7_moon",       "moon",       0x651A30,  6656, 0x653430, 32,  20, 0x5F905C,  2, 32, 0, False,  0, True,  BG_MODE_PROP,     48,  0,  0,   0),
    ("z2_sbz2",       "sbz2",       0x636594,  5120, 0x637994, 32,  64, 0x4DD5D4,  0, 32, 0, False,  0, True,  BG_MODE_REPEAT,    0,  0,  0,   0),
    ("z4_imz_cavern", "imz_cavern", 0x63A3CC, 16384, 0x63E3CC, 32,  64, 0x544840, 32, 32, 0, False,  0, True,  BG_MODE_PROP,      0, 96,  0, 120),
    ("z6_erz_sunset", "erz",        0x641CB4, 20480, 0x646CB4, 32, 128, 0x5B8D24, 64, 32, 0, False,  0, True,  BG_MODE_VERT_LOOP, 0,  0,  0,   0),
    ("z6_erz_clouds", "erz",        0x641CB4, 20480, 0x646CB4, 32, 128, 0x5B8D24, 32, 32, 0, False,  0, True,  BG_MODE_PROP,      0, 48,  0, 104),
    ("z6_erz_space",  "erz",        0x641CB4, 20480, 0x646CB4, 32, 128, 0x5B8D24,  0, 32, 0, False,  0, True,  BG_MODE_VERT_LOOP, 0,  0,  0,   0),
]

# Per-zone layout and border-continuity-aware L1 pruning rules matching retail GBA scroll laws:
ZONE_EXTRACTION_TUNING = {
    "z1_nghz": {
        "bd_k": 0x0FC4,
        "row_map": list(range(0, 20)) + [18, 19] * 6,
        "seed_pals": [
            (0, 0xF90, 0xFA0, 0xFFF),
            (0, 0xFB0, 0xFC1, 0xFFF),
            (0, 0xFC1, 0xFEA, 0xFFF),
        ],
        "split_row": 11,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 3,
        "seam_w": 2,
        "pal_seam_w": 24,
        "weight_fn": lambda ty, tx: 10.0 if (ty <= 5) else (6.0 if (ty <= 10) else (3.0 if ty == 11 else 0.8)),
    },
    "z2_sbz": {
        "bd_k": 0x0211,
        "row_map": list(range(40, 60)) + [59] * 12,
        "seed_pals": [
            (0, 0x007, 0x653, 0x764),  # Red dome/rooftop lights over dithered slate sky
            (0, 0x432, 0x653, 0x764),  # Clean lower skyline gradient
        ],
        "same_pal_remap": True,
        "border_w": 3,
        "seam_w": 3,
        "pal_seam_w": 24,
        "weight_fn": lambda ty, tx: 3.0 if (10 <= ty <= 17) else 1.0,
    },
    "z2_sbz2": {
        # Retail StageBgUpdate_Zone2_Interior repeats rows 0..7 (64 px) vertically across BG3
        "row_map": list(range(0, 8)) * 4,
        "border_w": 4,
    },
    "z3_cpz": {
        "bd_k": 0x0301,
        "seed_pals": [
            (0, 0x724, 0x970, 0xAC7),  # Cyan Castle walls over mid-purple sky
            (0, 0x846, 0x970, 0xEF9),  # Bright cyan/gold Castle towers over light-purple sky
            (0, 0x03A, 0x07B, 0xEF9),  # Red/orange Castle roofs + gold spire highlight
            (0, 0x724, 0x846, 0xEF9),  # Dithered purple sky + golden stars/spires
        ],
        "split_row": 16,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 3,
        "pal_seam_w": 24,
        "weight_fn": lambda ty, tx: 6.0 if (4 <= ty <= 11 and 2 <= tx <= 9) else (2.5 if (0 <= ty <= 11) else (1.5 if ty >= 24 else 1.0)),
    },
    "z4_imz": {
        # Crisp alpine sky (bd_k=0x0FC4): full 32-col asymmetric clouds above; clean 16-col repeat peaks below
        "bd_k": 0x0FC4,
        "row_map": [0, 1, 2, 3, 4, 5, 6, 7, 1, 2, 10, 11] + list(range(12, 25)) + [27] * 7,
        "col_map_split_row": 12,
        "col_map_bot": list(range(16)) * 2,
        "seed_pals": [
            (0, 0xFD8, 0xFEA, 0xFED),  # Pure cloud puffs + snow highlights
            (0, 0xFA3, 0xFD8, 0xFED),  # Snow peaks + sky blue shadow + pure snow white
            (0, 0x360, 0x580, 0xFD8),  # Dark/mid pine forest + pale snow highlight
            (0, 0x360, 0x580, 0x7A1),  # Pure pine canopy shading
            (0, 0x580, 0xFA3, 0xFED),  # Pine-meets-snow mountain ridge
        ],
        "split_row": 12,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 3,
        "pal_seam_w": 24,
        "weight_fn": lambda ty, tx: 2.5 if ty < 12 else (4.0 if 12 <= ty <= 24 else 0.8),
    },
    "z5_aiz": {
        # Native unpadded 30x20 (240x160) GBA vista; off-range cols 30..31 & rows 20..31 left empty
        "bd_k": 0x0CFC,
        "col_map": list(range(0, 30)) + [-1, -1],
        "row_map": list(range(0, 20)) + [-1] * 12,
        "seed_pals": [
            (0, 0xFC6, 0xFE7, 0xFFF),  # Upper sky dither + pure white cloud puffs
            (0, 0xFE7, 0xEF8, 0xFFF),  # Mid sky dither + white clouds
            (0, 0x076, 0x486, 0x5A7),  # Stone temple edges over olive forest
        ],
        "split_row": 10,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 3,
        "seam_w": 3,
        "pal_seam_w": 24,
        "weight_fn": lambda ty, tx: 4.5 if (ty >= 10 and tx >= 22) else (3.5 if ty <= 6 else (2.5 if (ty >= 10 and tx <= 14) else 2.0)),
    },
    "z6_erz_launch": {
        # Phase 0 (boss_index == 0): Sunset Launchpad + Egg Rocket Tower (rows 96..115 + plum base)
        "bd_k": 0x0538,
        "row_map": list(range(96, 116)) + [115] * 12,
        "split_row": 13,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 4,
        "pal_seam_w": 28,
        "weight_fn": lambda ty, tx: 6.0 if (5 <= ty <= 11 and 4 <= tx <= 10) else (5.0 if (ty <= 12 and 21 <= tx <= 28) else (3.0 if 3 <= ty <= 12 else 1.0)),
    },
    "z6_erz_sunset": {
        # Phase 1 (boss_index == 1): Pure 4-color Orange Sunset Clouds (rows 64..95, vertical loop)
        "bd_k": 0x018F,
        "row_map": list(range(64, 96)),
        "border_w": 3,
        "seam_w": 3,
        "pal_seam_w": 20,
    },
    "z6_erz_clouds": {
        # Phase 2 (boss_index == 2): Upper Atmosphere Blue/White Cloud Deck (rows 33..58 + white base)
        "bd_k": 0x0FFF,
        "row_map": list(range(33, 59)) + [58] * 6,
        "split_row": 16,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 4,
        "pal_seam_w": 28,
        "weight_fn": lambda ty, tx: 3.0 if ty < 16 else 1.0,
    },
    "z6_erz_space": {
        # Phase 3 (boss_index == 3): Deep Space Starfield (rows 0..31, 9 unique tiles = 100% lossless!)
        "bd_k": 0x0410,
        "row_map": list(range(0, 32)),
        "border_w": 2,
        "seam_w": 1,
        "pal_seam_w": 0,
    },
    "z6_caz": {
        # Centered 32x29 Cosmic Angel dome + reactor belts (cols 16..47, rows 0..28, 100% lossless)
        "bd_k": 0x0323,
        "row_map": list(range(0, 29)) + [-1, -1, -1],
        "split_row": 12,
        "region_split": True,
        "border_w": 3,
        "pal_seam_w": 16,
        "weight_fn": lambda ty, tx: 2.0 if ty < 12 else 1.0,
    },
    "z4_imz_cavern": {
        "bd_k": 0x0E68,
        "col_map_split_row": 17,
        "col_map_bot": list(range(16)) * 2,
        "seed_pals": [
            (0, 0xBA7, 0xEC8, 0xEEB),  # Cool blue-grey shadow + cyan ice ledge over purple wall
            (0, 0xBA7, 0xDC9, 0xFFE),  # Crisp icy ledge highlights + cool shadow
            (0, 0xEC8, 0xEEB, 0xFFE),  # Pure snow/ice ledge body
        ],
        "split_row": 18,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 4,
        "pal_seam_w": 24,
        "weight_fn": lambda ty, tx: 6.0 if (18 <= ty <= 25) else (2.5 if (11 <= ty <= 16) else 1.0),
    },
    "z7_xzone": {
        # Unmirrored retail cols 5..36, rows 0..22: single Full Moon + orbital coastline (213 tiles!)
        "bd_k": 0x0410,
        "row_map": list(range(0, 23)) + [-1] * 9,
        "seed_pals": [
            (0, 0xEEC, 0xFEE, 0xFFF),  # Seamless white -> ice-blue upper orbital cloud deck
            (0, 0x996, 0xAA8, 0xFFF),  # White clouds overlapping sage-green continent
            (0, 0x996, 0xAA8, 0xCDB),  # Unified sage-green continent body
            (0, 0x6AC, 0x8CD, 0x9EE),  # Rich Full Moon craters over deep space backdrop
        ],
        "split_row": 8,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 3,
        "pal_seam_w": 28,
        "weight_fn": lambda ty, tx: 8.0 if (ty < 5 and tx >= 26) else (0.5 if (ty < 8) else (5.0 if (11 <= ty <= 18) else 3.5)),
    },
    "z7_moon": {
        "bd_k": 0x0000,
        "row_map": list(range(2, 20)) + [19] * 6 + [-1] * 8,
        "seed_pals": [
            (0, 0xD61, 0xFB6, 0xFFF),  # Earth upper: royal blue + sky blue + pure white clouds
            (0, 0x940, 0xD61, 0xFB6),  # Earth mid: deep blue + royal blue + sky blue
            (0, 0x420, 0x940, 0xD61),  # Earth limb: navy shadow + deep blue + royal blue
        ],
        "split_row": 9,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "seam_w": 3,
        "pal_seam_w": 28,
        "weight_fn": lambda ty, tx: 3.0 if (ty < 9 and 11 <= tx <= 20) else 1.0,
    },
}

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr * 2 + dg * dg * 4 + db * db * 3


def rgb_l1(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    return abs(a[0] - b[0]) * 2 + abs(a[1] - b[1]) * 4 + abs(a[2] - b[2]) * 3


def encode_k2ge_tile(idx64: Tuple[int, ...]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            px = idx64[y * 8 + x] & 3
            w |= px << (14 - x * 2)
        words.append(w)
    return words


def flip_idx64(idx64: Tuple[int, ...], hf: int, vf: int) -> Tuple[int, ...]:
    out = [0] * 64
    for y in range(8):
        sy = 7 - y if vf else y
        for x in range(8):
            sx = 7 - x if hf else x
            out[y * 8 + x] = idx64[sy * 8 + sx]
    return tuple(out)


def decode_4bpp_tile(buf: bytes, off: int) -> List[int]:
    px = [0] * 64
    for i in range(32):
        b = buf[off + i]
        px[i * 2] = b & 0x0F
        px[i * 2 + 1] = (b >> 4) & 0x0F
    return px


def build_8_palettes(
    cell_k2ges: List[List[int]],
    backdrop_k: int,
    cell_weights: List[float] | None = None,
    seed_pals: List[Tuple[int, int, int, int]] | None = None,
) -> List[Tuple[int, int, int, int]]:
    """Derive 8 K2GE 3-color+transparent palettes by greedy squared-RGB error minimization.

    Consumes exact 12-bit K2GE indices from cell_k2ges directly to avoid
    nibble-rounding drift (which shifted 0xFC0 -> 0xFD0 and polluted cloud palettes).
    """
    cand_set = set()
    freq: Dict[int, int] = {}
    tile_color_counts: List[Tuple[List[Tuple[int, int]], float]] = []
    for ci, tk2 in enumerate(cell_k2ges):
        counts: Dict[int, int] = {}
        for k in tk2:
            if k < 0 or k == backdrop_k:
                continue
            counts[k] = counts.get(k, 0) + 1
            freq[k] = freq.get(k, 0) + 1
        if counts:
            cw = float(cell_weights[ci]) if cell_weights is not None else 1.0
            items = sorted(counts.items(), key=lambda x: (-x[1], x[0]))
            tile_color_counts.append((items, cw))
            top3 = sorted([c for c, _ in items[:3]], key=kpal.k2ge_luma)
            while len(top3) < 3:
                top3.append(top3[-1])
            cand_set.add((0, top3[0], top3[1], top3[2]))
            if len(items) >= 4:
                alt = sorted([items[0][0], items[1][0], items[3][0]], key=kpal.k2ge_luma)
                cand_set.add((0, alt[0], alt[1], alt[2]))
                cand_set.add(kpal.reduce_color_hist_to_3(counts))
                # Preserve exact dominant background color + mid + brightest highlight (fixes cloud-over-sky halos)
                by_luma = sorted(counts.keys(), key=kpal.k2ge_luma)
                dom_c = items[0][0]
                hi_c = by_luma[-1]
                mid_c = by_luma[len(by_luma) // 2]
                if dom_c != hi_c:
                    tri = sorted({dom_c, mid_c, hi_c}, key=kpal.k2ge_luma)
                    while len(tri) < 3:
                        tri.append(tri[-1])
                    cand_set.add((0, tri[0], tri[1], tri[2]))

    if seed_pals:
        for sp in seed_pals:
            cand_set.add(sp)
            for c in sp[1:]:
                freq.setdefault(c, 1)

    candidates = sorted(cand_set)
    if not candidates:
        return [(0, 0, 0, 0)] * 8

    all_k = sorted(freq.keys())
    k_rgb = {k: kpal.k2ge_to_rgb8(k) for k in all_k}
    bd_rgb = kpal.k2ge_to_rgb8(backdrop_k)

    def tile_err_for_pal(items: List[Tuple[int, int]], cw: float, p: Tuple[int, int, int, int]) -> float:
        p1, p2, p3 = k_rgb[p[1]], k_rgb[p[2]], k_rgb[p[3]]
        tot = 0
        for ck, cnt in items:
            c = k_rgb[ck]
            m = rgb_dist2(c, bd_rgb)
            d1 = rgb_dist2(c, p1)
            if d1 < m:
                m = d1
            d2 = rgb_dist2(c, p2)
            if d2 < m:
                m = d2
            d3 = rgb_dist2(c, p3)
            if d3 < m:
                m = d3
            tot += m * cnt
        return float(tot) * cw

    cand_costs: List[List[float]] = [
        [tile_err_for_pal(items, cw, p) for items, cw in tile_color_counts]
        for p in candidates
    ]

    n_tiles = len(tile_color_counts)
    best_per_tile = [1e30] * n_tiles
    chosen: List[Tuple[int, int, int, int]] = []
    chosen_idx = set()

    if seed_pals:
        for sp in seed_pals:
            if len(chosen) >= 8:
                break
            ci = candidates.index(sp)
            if ci in chosen_idx:
                continue
            chosen_idx.add(ci)
            chosen.append(candidates[ci])
            costs = cand_costs[ci]
            for ti in range(n_tiles):
                if costs[ti] < best_per_tile[ti]:
                    best_per_tile[ti] = costs[ti]

    while len(chosen) < min(8, len(candidates)):
        best_ci = -1
        best_total = 1e32
        for ci in range(len(candidates)):
            if ci in chosen_idx:
                continue
            costs = cand_costs[ci]
            tot = 0.0
            for ti in range(n_tiles):
                c = costs[ti]
                b = best_per_tile[ti]
                tot += c if c < b else b
            if tot < best_total:
                best_total = tot
                best_ci = ci
        if best_ci < 0:
            break
        chosen_idx.add(best_ci)
        chosen.append(candidates[best_ci])
        costs = cand_costs[best_ci]
        for ti in range(n_tiles):
            if costs[ti] < best_per_tile[ti]:
                best_per_tile[ti] = costs[ti]

    top_global = [c for c, _ in sorted(freq.items(), key=lambda x: (-x[1], x[0]))]
    while len(chosen) < 8:
        c0 = top_global[0] if len(top_global) > 0 else 0x000
        c1 = top_global[1] if len(top_global) > 1 else c0
        c2 = top_global[2] if len(top_global) > 2 else c1
        chosen.append((0, c0, c1, c2))
    return chosen


def verify_zone_vram_budget(name: str, vram_base: int, max_tiles: int) -> None:
    """Hard-fail extraction if a zone's SCR2 VRAM range could collide with SCR1 FG or sprites."""
    import re
    if vram_base < 1 or vram_base + max_tiles > VRAM_BG_END:
        raise RuntimeError(
            f"[parallax] {name}: VRAM range {vram_base}..{vram_base + max_tiles - 1} exceeds 1..{VRAM_BG_END - 1}"
        )
    gfx_files, special_ceil = ZONE_SCR1_GUARD.get(name, ([], 255))
    max_used = special_ceil
    for fn in gfx_files:
        p = GEN_DIR / fn
        if not p.exists():
            continue
        txt = p.read_text(encoding="utf-8", errors="ignore")
        m = re.search(r"rom_to_slot\[\d+\]\s*=\s*\{([^}]+)\}", txt)
        if m:
            nums = [int(x.rstrip("uU"), 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", m.group(1))]
            if nums:
                max_used = max(max_used, max(nums))
    if vram_base <= max_used:
        raise RuntimeError(
            f"[parallax] {name}: VRAM base {vram_base} collides with SCR1 max slot {max_used}"
        )


def extract_zone_bg_from_rom(
    rom: bytes,
    name: str,
    zone_key: str,
    tiles_off: int,
    tiles_bytes: int,
    tm_off: int,
    tm_w: int,
    tm_h: int,
    pal_off: int,
    row_start: int,
    tile_period_cols: int = 32,
    sky_key_dist2: int = 0,
    mirror_half: bool = False,
    col_start: int = 0,
    chip1: bool = False,
    scroll_mode: int = BG_MODE_PROP,
    base_x: int = 0,
    span_x: int = 96,
    base_y: int = 0,
    span_y: int = 0,
) -> Tuple[str, int, List[int], List[int], List[int], int, bool, int, int, int, int, int, int, int]:
    """Extract a 32x32 SCR2 parallax tilemap directly from the SA1 Europe GBA ROM."""
    vram_base = int(ZONE_VRAM_BASE.get(name, VRAM_BG_BASE))
    max_tiles = VRAM_BG_END - vram_base
    verify_zone_vram_budget(name, vram_base, max_tiles)
    pal256_raw = struct.unpack_from("<256H", rom, pal_off)
    pal256_k2ge = [kpal.bgr555_to_k2ge(c) for c in pal256_raw]
    pal256_rgb = [kpal.k2ge_to_rgb8(k) for k in pal256_k2ge]
    bd_k = kpal.derive_backdrop_k2ge(pal256_k2ge, zone_key)

    n_src_tiles = tiles_bytes // 32
    tm = struct.unpack_from(f"<{tm_w * tm_h}H", rom, tm_off)

    # For opaque GBA BG layers (or Z2 exterior night city where pal256[0] is interior black 0x000
    # while exterior sky is 0x0211), derive the backdrop color accurately for clean transparency.
    if name == "z2_sbz":
        bd_k = 0x0211
    elif zone_key in ("caz", "xzone", "moon") and not kpal.get_override_map(zone_key, "backdrop"):
        opaque_counts: Dict[int, int] = {}
        has_trans = False
        tmp_cache: Dict[int, List[int]] = {}
        for e in tm:
            tid = e & 0x3FF
            sp = (e >> 12) & 0xF
            if tid >= n_src_tiles:
                has_trans = True
                break
            tpx = tmp_cache.get(tid)
            if tpx is None:
                tpx = decode_4bpp_tile(rom, tiles_off + tid * 32)
                tmp_cache[tid] = tpx
            for ci in tpx:
                if ci == 0:
                    has_trans = True
                else:
                    kc = pal256_k2ge[sp * 16 + ci]
                    opaque_counts[kc] = opaque_counts.get(kc, 0) + 1
        if not has_trans and opaque_counts:
            bd_k = max(opaque_counts.items(), key=lambda kv: (kv[1], -kv[0]))[0]

    tuning = ZONE_EXTRACTION_TUNING.get(name, {})
    if "bd_k" in tuning:
        bd_k = int(tuning["bd_k"])
    backdrop_rgb = kpal.k2ge_to_rgb8(bd_k)
    sky_key_max_row = int(tuning.get("sky_key_max_row", BG_MAP_H))
    split_row = int(tuning.get("split_row", BG_MAP_H))
    col_map_split_row = int(tuning.get("col_map_split_row", split_row))
    region_split = bool(tuning.get("region_split", False))
    col_map = tuning.get("col_map")
    row_map = tuning.get("row_map")
    col_map_top = tuning.get("col_map_top")
    col_map_bot = tuning.get("col_map_bot")
    cell_overrides = tuning.get("cell_overrides", {})
    border_w = int(tuning.get("border_w", 3))
    seam_w = int(tuning.get("seam_w", 2))
    pal_seam_w = int(tuning.get("pal_seam_w", 8))
    weight_fn = tuning.get("weight_fn")
    same_pal_remap = bool(tuning.get("same_pal_remap", False))
    px_w = [
        border_w if (x == 0 or x == 7 or y == 0 or y == 7) else 1
        for y in range(8)
        for x in range(8)
    ]

    # Decode 32x32 cell grid into RGB lists from native GBA 4bpp tiles
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    cell_k2ges: List[List[int]] = []
    tile_cache: Dict[int, List[int]] = {}
    for ty in range(BG_MAP_H):
        row_sky_d2 = sky_key_dist2 if ty < sky_key_max_row else 0
        mapped_row = row_map[ty] if row_map is not None else (row_start + ty)
        for tx in range(BG_MAP_W):
            mir = 0
            abs_row = mapped_row
            if (ty, tx) in cell_overrides:
                ov_ty, src_tx, mir = cell_overrides[(ty, tx)]
                abs_row = row_start + ov_ty
            elif col_map is not None:
                col_entry = col_map[tx]
                src_tx, mir = col_entry if isinstance(col_entry, tuple) else (col_entry, 0)
            elif col_map_top is not None and ty < col_map_split_row:
                col_entry = col_map_top[tx]
                src_tx, mir = col_entry if isinstance(col_entry, tuple) else (col_entry, 0)
            elif col_map_bot is not None and ty >= col_map_split_row:
                col_entry = col_map_bot[tx]
                src_tx, mir = col_entry if isinstance(col_entry, tuple) else (col_entry, 0)
            elif mirror_half and ((tx // tile_period_cols) & 1):
                src_tx = col_start + (tile_period_cols - 1) - (tx % tile_period_cols)
                mir = 1
            else:
                src_tx = col_start + (tx % tile_period_cols)
            if abs_row < 0 or abs_row >= tm_h or src_tx < 0:
                cell_rgbs.append([backdrop_rgb] * 64)
                cell_k2ges.append([-1] * 64)
                continue
            src_tx %= tm_w
            e = tm[abs_row * tm_w + src_tx]
            tid = e & 0x3FF
            hf = ((e >> 10) & 1) ^ mir
            vf = (e >> 11) & 1
            sp = (e >> 12) & 0xF
            if tid >= n_src_tiles:
                cell_rgbs.append([backdrop_rgb] * 64)
                cell_k2ges.append([-1] * 64)
                continue
            tpx = tile_cache.get(tid)
            if tpx is None:
                tpx = decode_4bpp_tile(rom, tiles_off + tid * 32)
                tile_cache[tid] = tpx
            trgb: List[Tuple[int, int, int]] = []
            tk2: List[int] = []
            for y in range(8):
                sy = 7 - y if vf else y
                for x in range(8):
                    sx = 7 - x if hf else x
                    ci = tpx[sy * 8 + sx]
                    if ci == 0:
                        trgb.append(backdrop_rgb)
                        tk2.append(-1)
                    else:
                        kc = pal256_k2ge[sp * 16 + ci]
                        rgb = pal256_rgb[sp * 16 + ci]
                        if kc == bd_k or (row_sky_d2 > 0 and rgb_dist2(rgb, backdrop_rgb) <= row_sky_d2):
                            trgb.append(backdrop_rgb)
                            tk2.append(-1)
                        else:
                            trgb.append(rgb)
                            tk2.append(kc)
            cell_rgbs.append(trgb)
            cell_k2ges.append(tk2)

    cell_weights = [
        float(weight_fn(ci // BG_MAP_W, ci % BG_MAP_W)) if weight_fn else 1.0
        for ci in range(BG_MAP_W * BG_MAP_H)
    ]
    seed_pals = tuning.get("seed_pals")
    pals = build_8_palettes(cell_k2ges, bd_k, cell_weights, seed_pals)
    pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    # Global color frequency so equal-error palette ties prefer the scene's dominant family
    global_k_freq: Dict[int, int] = {}
    for tk2 in cell_k2ges:
        for kc in tk2:
            if kc >= 0:
                global_k_freq[kc] = global_k_freq.get(kc, 0) + 1
    pal_fam_score = [sum(global_k_freq.get(p[c], 0) for c in (1, 2, 3)) for p in pals]

    # Precompute native GBA source border diffs (so real edges are never blurred)
    n_cells = BG_MAP_W * BG_MAP_H
    n_pals = len(pals)
    cell_is_empty = [all(k < 0 for k in tk2) for tk2 in cell_k2ges]
    wrap_v = scroll_mode in (BG_MODE_REPEAT, BG_MODE_VERT_LOOP)
    wrap_h = (scroll_mode == BG_MODE_REPEAT) or (span_x == 0 and tile_period_cols == 32)
    src_diff_l: List[List[int] | None] = [None] * n_cells
    src_diff_r: List[List[int] | None] = [None] * n_cells
    src_diff_t: List[List[int] | None] = [None] * n_cells
    src_diff_b: List[List[int] | None] = [None] * n_cells
    src_d2_l: List[List[int] | None] = [None] * n_cells
    src_d2_r: List[List[int] | None] = [None] * n_cells
    src_d2_t: List[List[int] | None] = [None] * n_cells
    src_d2_b: List[List[int] | None] = [None] * n_cells
    nbr_l: List[int] = [-1] * n_cells
    nbr_r: List[int] = [-1] * n_cells
    nbr_t: List[int] = [-1] * n_cells
    nbr_b: List[int] = [-1] * n_cells
    for ty in range(BG_MAP_H):
        for tx in range(BG_MAP_W):
            ci = ty * BG_MAP_W + tx
            s_c = cell_rgbs[ci]
            if wrap_h or tx > 0:
                ni = ty * BG_MAP_W + ((tx - 1) % BG_MAP_W)
                nbr_l[ci] = ni
                s_n = cell_rgbs[ni]
                src_diff_l[ci] = [rgb_l1(s_c[r * 8], s_n[r * 8 + 7]) for r in range(8)]
                src_d2_l[ci] = [rgb_dist2(s_c[r * 8], s_n[r * 8 + 7]) for r in range(8)]
            if wrap_h or tx + 1 < BG_MAP_W:
                ni = ty * BG_MAP_W + ((tx + 1) % BG_MAP_W)
                nbr_r[ci] = ni
                s_n = cell_rgbs[ni]
                src_diff_r[ci] = [rgb_l1(s_c[r * 8 + 7], s_n[r * 8]) for r in range(8)]
                src_d2_r[ci] = [rgb_dist2(s_c[r * 8 + 7], s_n[r * 8]) for r in range(8)]
            if wrap_v or ty > 0:
                ni = ((ty - 1) % BG_MAP_H) * BG_MAP_W + tx
                nbr_t[ci] = ni
                s_n = cell_rgbs[ni]
                src_diff_t[ci] = [rgb_l1(s_c[c], s_n[56 + c]) for c in range(8)]
                src_d2_t[ci] = [rgb_dist2(s_c[c], s_n[56 + c]) for c in range(8)]
            if wrap_v or ty + 1 < BG_MAP_H:
                ni = ((ty + 1) % BG_MAP_H) * BG_MAP_W + tx
                nbr_b[ci] = ni
                s_n = cell_rgbs[ni]
                src_diff_b[ci] = [rgb_l1(s_c[56 + c], s_n[c]) for c in range(8)]
                src_d2_b[ci] = [rgb_dist2(s_c[56 + c], s_n[c]) for c in range(8)]

    SMOOTH_EDGE_D2 = 12000
    empty_i_64 = tuple([0] * 64)
    empty_r_64 = [backdrop_rgb] * 64
    px_bw = [2 if px_w[k] > 1 else 1 for k in range(64)]

    def eval_single_pal_all_cells(
        p_tuple: Tuple[int, int, int, int],
    ) -> Tuple[List[int], List[Tuple[int, ...]], List[List[Tuple[int, int, int]]]]:
        p1 = kpal.k2ge_to_rgb8(p_tuple[1])
        p2 = kpal.k2ge_to_rgb8(p_tuple[2])
        p3 = kpal.k2ge_to_rgb8(p_tuple[3])
        errs: List[int] = [0] * n_cells
        idxs: List[Tuple[int, ...]] = [empty_i_64] * n_cells
        rgbs: List[List[Tuple[int, int, int]]] = [empty_r_64] * n_cells
        for ci in range(n_cells):
            if cell_is_empty[ci]:
                continue
            trgb = cell_rgbs[ci]
            tk2 = cell_k2ges[ci]
            err = 0
            ix = [0] * 64
            rr = [backdrop_rgb] * 64
            for k in range(64):
                if tk2[k] < 0:
                    continue
                rgb = trgb[k]
                m = rgb_dist2(rgb, backdrop_rgb)
                bi = 0
                d1 = rgb_dist2(rgb, p1)
                if d1 < m:
                    m, bi = d1, 1
                d2 = rgb_dist2(rgb, p2)
                if d2 < m:
                    m, bi = d2, 2
                d3 = rgb_dist2(rgb, p3)
                if d3 < m:
                    m, bi = d3, 3
                ix[k] = bi
                if bi == 1:
                    rr[k] = p1
                elif bi == 2:
                    rr[k] = p2
                elif bi == 3:
                    rr[k] = p3
                err += m * px_bw[k]
            errs[ci] = err
            idxs[ci] = tuple(ix)
            rgbs[ci] = rr
        return errs, idxs, rgbs

    def run_seam_icm(
        cur_pals: List[Tuple[int, int, int, int]],
        p_errs: List[List[int]],
        p_rgbs: List[List[List[Tuple[int, int, int]]]],
        sweeps: int = 4,
    ) -> Tuple[List[int], int]:
        cur_fam = [sum(global_k_freq.get(p[c], 0) for c in (1, 2, 3)) for p in cur_pals]
        c_pal: List[int] = [0] * n_cells
        c_exact: List[bool] = [False] * n_cells
        for ci in range(n_cells):
            if cell_is_empty[ci]:
                c_exact[ci] = True
                continue
            best_p = 0
            best_e = 1 << 60
            best_f = -1
            for pi in range(n_pals):
                e = p_errs[pi][ci]
                if e < best_e or (e == best_e and cur_fam[pi] > best_f):
                    best_e = e
                    best_f = cur_fam[pi]
                    best_p = pi
            c_pal[ci] = best_p
            if best_e == 0:
                c_exact[ci] = True

        if pal_seam_w > 0:
            for _sweep in range(sweeps):
                changed = False
                for ci in range(n_cells):
                    if c_exact[ci]:
                        continue
                    nl, nr, nt, nb = nbr_l[ci], nbr_r[ci], nbr_t[ci], nbr_b[ci]
                    rl = p_rgbs[c_pal[nl]][nl] if nl >= 0 else None
                    rr = p_rgbs[c_pal[nr]][nr] if nr >= 0 else None
                    rt = p_rgbs[c_pal[nt]][nt] if nt >= 0 else None
                    rb = p_rgbs[c_pal[nb]][nb] if nb >= 0 else None
                    sdl, sdr, sdt, sdb = src_d2_l[ci], src_d2_r[ci], src_d2_t[ci], src_d2_b[ci]
                    best_p = c_pal[ci]
                    best_tot = 1 << 62
                    for pi in range(n_pals):
                        self_e = p_errs[pi][ci]
                        if self_e >= best_tot:
                            continue
                        qrgb = p_rgbs[pi][ci]
                        exc = 0
                        if rl is not None:
                            for r in range(8):
                                sd = sdl[r]
                                if sd <= SMOOTH_EDGE_D2:
                                    qa, qb = qrgb[r * 8], rl[r * 8 + 7]
                                    if qa != qb:
                                        qd = rgb_dist2(qa, qb)
                                        if qd > sd:
                                            exc += pal_seam_w * (qd - sd)
                                        if sd == 0:
                                            exc += FLAT_SEAM_STEP_PENALTY
                        if rr is not None:
                            for r in range(8):
                                sd = sdr[r]
                                if sd <= SMOOTH_EDGE_D2:
                                    qa, qb = qrgb[r * 8 + 7], rr[r * 8]
                                    if qa != qb:
                                        qd = rgb_dist2(qa, qb)
                                        if qd > sd:
                                            exc += pal_seam_w * (qd - sd)
                                        if sd == 0:
                                            exc += FLAT_SEAM_STEP_PENALTY
                        if rt is not None:
                            for c in range(8):
                                sd = sdt[c]
                                if sd <= SMOOTH_EDGE_D2:
                                    qa, qb = qrgb[c], rt[56 + c]
                                    if qa != qb:
                                        qd = rgb_dist2(qa, qb)
                                        if qd > sd:
                                            exc += pal_seam_w * (qd - sd)
                                        if sd == 0:
                                            exc += FLAT_SEAM_STEP_PENALTY
                        if rb is not None:
                            for c in range(8):
                                sd = sdb[c]
                                if sd <= SMOOTH_EDGE_D2:
                                    qa, qb = qrgb[56 + c], rb[c]
                                    if qa != qb:
                                        qd = rgb_dist2(qa, qb)
                                        if qd > sd:
                                            exc += pal_seam_w * (qd - sd)
                                        if sd == 0:
                                            exc += FLAT_SEAM_STEP_PENALTY
                        tot = self_e + exc
                        if tot < best_tot:
                            best_tot = tot
                            best_p = pi
                    if best_p != c_pal[ci]:
                        c_pal[ci] = best_p
                        changed = True
                if not changed:
                    break

        total_score = 0
        for ci in range(n_cells):
            if cell_is_empty[ci]:
                continue
            cpi = c_pal[ci]
            total_score += p_errs[cpi][ci]
            if pal_seam_w > 0:
                qrgb = p_rgbs[cpi][ci]
                nr, nb = nbr_r[ci], nbr_b[ci]
                if nr >= 0:
                    rr = p_rgbs[c_pal[nr]][nr]
                    sdr = src_d2_r[ci]
                    for r in range(8):
                        sd = sdr[r]
                        if sd <= SMOOTH_EDGE_D2:
                            qa, qb = qrgb[r * 8 + 7], rr[r * 8]
                            if qa != qb:
                                qd = rgb_dist2(qa, qb)
                                if qd > sd:
                                    total_score += pal_seam_w * (qd - sd)
                                if sd == 0:
                                    total_score += FLAT_SEAM_STEP_PENALTY
                if nb >= 0:
                    rb = p_rgbs[c_pal[nb]][nb]
                    sdb = src_d2_b[ci]
                    for c in range(8):
                        sd = sdb[c]
                        if sd <= SMOOTH_EDGE_D2:
                            qa, qb = qrgb[56 + c], rb[c]
                            if qa != qb:
                                qd = rgb_dist2(qa, qb)
                                if qd > sd:
                                    total_score += pal_seam_w * (qd - sd)
                                if sd == 0:
                                    total_score += FLAT_SEAM_STEP_PENALTY
        return c_pal, total_score

    pal_errs_cache: List[List[int]] = []
    pal_idxs_cache: List[List[Tuple[int, ...]]] = []
    pal_rgbs_cache: List[List[List[Tuple[int, int, int]]]] = []
    for pi in range(n_pals):
        pe, px, pr = eval_single_pal_all_cells(pals[pi])
        pal_errs_cache.append(pe)
        pal_idxs_cache.append(px)
        pal_rgbs_cache.append(pr)

    chosen_pal, best_global_score = run_seam_icm(pals, pal_errs_cache, pal_rgbs_cache, sweeps=4)

    # Fast automatic cross-tile palette color polish: only re-evaluates the single modified
    # palette slot pi, and only tests colors genuinely present in pi's own cells or across
    # smooth (src_d2 <= SMOOTH_EDGE_D2) borders of pi's cells.
    if pal_seam_w > 0:
        n_seeded = len(seed_pals) if seed_pals else 0
        for _polish_pass in range(2):
            improved_any = False
            for pi in range(n_seeded, n_pals):
                cand_colors: Dict[int, int] = {}
                for ci in range(n_cells):
                    if cell_is_empty[ci] or chosen_pal[ci] != pi:
                        continue
                    for kc in cell_k2ges[ci]:
                        if kc >= 0 and kc != bd_k:
                            cand_colors[kc] = cand_colors.get(kc, 0) + 1
                    # Include neighbor colors ONLY where native border pixels are smooth
                    for ni, sd_arr, n_px_idx in (
                        (nbr_l[ci], src_d2_l[ci], [r * 8 + 7 for r in range(8)]),
                        (nbr_r[ci], src_d2_r[ci], [r * 8 for r in range(8)]),
                        (nbr_t[ci], src_d2_t[ci], [56 + c for c in range(8)]),
                        (nbr_b[ci], src_d2_b[ci], [c for c in range(8)]),
                    ):
                        if ni >= 0 and not cell_is_empty[ni] and chosen_pal[ni] != pi:
                            n_tk2 = cell_k2ges[ni]
                            for idx_e, k_n in enumerate(n_px_idx):
                                if sd_arr[idx_e] <= SMOOTH_EDGE_D2:
                                    nkc = n_tk2[k_n]
                                    if nkc >= 0 and nkc != bd_k:
                                        cand_colors[nkc] = cand_colors.get(nkc, 0) + 15
                if not cand_colors:
                    continue
                top_cands = [c for c, _ in sorted(cand_colors.items(), key=lambda x: (-x[1], x[0]))[:8]]
                best_p_tuple = pals[pi]
                for slot in (1, 2, 3):
                    for kc in top_cands:
                        if kc in best_p_tuple[1:]:
                            continue
                        trial = list(best_p_tuple)
                        trial[slot] = kc
                        trial_t = (0, *sorted(trial[1:], key=kpal.k2ge_luma))
                        if trial_t == best_p_tuple:
                            continue
                        te, tx_i, tr = eval_single_pal_all_cells(trial_t)
                        old_e, old_r = pal_errs_cache[pi], pal_rgbs_cache[pi]
                        old_p = pals[pi]
                        pal_errs_cache[pi] = te
                        pal_rgbs_cache[pi] = tr
                        pals[pi] = trial_t
                        t_pal, t_score = run_seam_icm(pals, pal_errs_cache, pal_rgbs_cache, sweeps=2)
                        if t_score < best_global_score:
                            best_global_score = t_score
                            best_p_tuple = trial_t
                            pal_idxs_cache[pi] = tx_i
                            chosen_pal = t_pal
                            improved_any = True
                        else:
                            pal_errs_cache[pi] = old_e
                            pal_rgbs_cache[pi] = old_r
                            pals[pi] = old_p
            if not improved_any:
                break
        chosen_pal, _ = run_seam_icm(pals, pal_errs_cache, pal_rgbs_cache, sweeps=4)
        pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    cell_quant: List[Tuple[Tuple[int, ...], int]] = [
        (pal_idxs_cache[chosen_pal[ci]][ci], chosen_pal[ci]) for ci in range(n_cells)
    ]

    # Deduplicate with H/V flip into unique tiles
    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []  # (tid_or_-1, pal, hf, vf)
    for idx64, pi in cell_quant:
        if all(v == 0 for v in idx64):
            cell_map.append((-1, 0, 0, 0))
            continue
        hit = tile_lookup.get(idx64)
        if hit is not None:
            utid, hf, vf = hit
            cell_map.append((utid, pi, hf, vf))
        else:
            utid = len(uniq_tiles)
            uniq_tiles.append(idx64)
            for vf in (0, 1):
                for hf in (0, 1):
                    f = flip_idx64(idx64, hf, vf)
                    if f not in tile_lookup:
                        tile_lookup[f] = (utid, hf, vf)
            cell_map.append((utid, pi, 0, 0))

    pre_prune_count = len(uniq_tiles)

    # Iteratively prune lowest visual-error tiles until <= max_tiles (VRAM_BG_END - vram_base).
    # Evaluate true RGB-space perceptual error across palettes with a transparent-vs-opaque
    # penalty so solid sky-tinted blocks never replace wispy clouds, then run 2-pass
    # neighbor-edge seam-continuity refinement over dropped cells.
    if len(uniq_tiles) > max_tiles:
        n_u = len(uniq_tiles)
        use_w = [0.0] * n_u
        tile_pal_counts: List[Dict[int, int]] = [{} for _ in range(n_u)]
        tile_reg_counts: List[List[int]] = [[0, 0] for _ in range(n_u)]
        for ci, (utid, pi, _, _) in enumerate(cell_map):
            if utid >= 0:
                ty, tx = ci // BG_MAP_W, ci % BG_MAP_W
                use_w[utid] += float(weight_fn(ty, tx)) if weight_fn else 1.0
                tile_pal_counts[utid][pi] = tile_pal_counts[utid].get(pi, 0) + 1
                tile_reg_counts[utid][0 if ty < split_row else 1] += 1

        tile_pal = [max(d.items(), key=lambda kv: (kv[1], -kv[0]))[0] for d in tile_pal_counts]
        tile_reg = [0 if c[0] >= c[1] else 1 for c in tile_reg_counts]

        flips_idx = [
            [flip_idx64(uniq_tiles[u], hf, vf) for vf in (0, 1) for hf in (0, 1)]
            for u in range(n_u)
        ]

        # Precompute 4x4 RGB L1 + alpha-mismatch LUTs for every (pal_i, pal_j) pair
        n_pals = len(pal_rgbs)
        c4_by_pal = [[backdrop_rgb, p[1], p[2], p[3]] for p in pal_rgbs]
        lut_pair = [
            [
                [
                    [
                        rgb_l1(c4_by_pal[pi][a], c4_by_pal[pj][b])
                        + (ALPHA_MISMATCH_PENALTY if ((a == 0) != (b == 0)) else 0)
                        for b in range(4)
                    ]
                    for a in range(4)
                ]
                for pj in range(n_pals)
            ]
            for pi in range(n_pals)
        ]

        dist_mat: List[List[float]] = [[1e30] * n_u for _ in range(n_u)]
        for i in range(n_u):
            pi = tile_pal[i]
            ti_idx = uniq_tiles[i]
            lut_same = lut_pair[pi][pi]
            for j in range(n_u):
                if i == j:
                    continue
                if region_split and tile_reg[i] != tile_reg[j]:
                    continue
                pj = tile_pal[j]
                best_d = 1 << 60
                # Check j rendered under pi (recolored, always valid on K2GE hardware)
                # and under pj (native) when cross-palette remapping is allowed
                cand_luts = (lut_same,) if (same_pal_remap or pj == pi) else (lut_same, lut_pair[pi][pj])
                for lut in cand_luts:
                    for jf in flips_idx[j]:
                        d = 0
                        for k in range(64):
                            d += lut[ti_idx[k]][jf[k]] * px_w[k]
                            if d >= best_d:
                                break
                        if d < best_d:
                            best_d = d
                dist_mat[i][j] = float(best_d)

        active = [True] * n_u
        weights = list(use_w)
        n_active = n_u
        while n_active > max_tiles:
            best_drop = -1
            best_target = -1
            best_cost = 1e30
            for i in range(n_u):
                if not active[i]:
                    continue
                di = dist_mat[i]
                min_d = 1e30
                min_j = -1
                for j in range(n_u):
                    if j != i and active[j] and di[j] < min_d:
                        min_d = di[j]
                        min_j = j
                if min_j < 0:
                    continue
                cost = weights[i] * min_d
                if cost < best_cost:
                    best_cost = cost
                    best_drop = i
                    best_target = min_j
            active[best_drop] = False
            weights[best_target] += weights[best_drop]
            n_active -= 1

        kept = [i for i in range(n_u) if active[i]]
        kept_tiles = [uniq_tiles[k] for k in kept]
        kept_regs = [tile_reg[k] for k in kept]

        reg_pals: List[set] = [set(), set()]
        for ci, (u, p, _, _) in enumerate(cell_map):
            if u >= 0:
                reg_pals[0 if (ci // BG_MAP_W) < split_row else 1].add(p)

        kept_variants: List[Tuple[int, int, int, int, int, List[Tuple[int, int, int]], List[bool]]] = []
        for new_i, k_old in enumerate(kept):
            t = uniq_tiles[k_old]
            kreg = kept_regs[new_i]
            for vf in (0, 1):
                for hf in (0, 1):
                    tf = flip_idx64(t, hf, vf)
                    t_trans = [ci == 0 for ci in tf]
                    for kp in range(len(pal_rgbs)):
                        prgb = pal_rgbs[kp]
                        kept_variants.append((
                            new_i, kp, hf, vf, kreg,
                            [backdrop_rgb if ci == 0 else prgb[ci] for ci in tf],
                            t_trans,
                        ))

        old_to_new = {old: new_i for new_i, old in enumerate(kept)}
        new_cell_map: List[Tuple[int, int, int, int]] = []
        dropped_top_cands: Dict[int, List[Tuple[int, Tuple[int, int, int, int], List[Tuple[int, int, int]]]]] = {}
        for cell_i, (u, p, hf, vf) in enumerate(cell_map):
            if u < 0:
                new_cell_map.append((-1, 0, 0, 0))
            elif u in old_to_new:
                new_cell_map.append((old_to_new[u], p, hf, vf))
            else:
                src_rgb = cell_rgbs[cell_i]
                src_trans = [k < 0 for k in cell_k2ges[cell_i]]
                creg = 0 if (cell_i // BG_MAP_W) < split_row else 1
                top_cands: List[Tuple[int, Tuple[int, int, int, int], List[Tuple[int, int, int]]]] = []
                for restrict in (True, False):
                    if restrict is False and top_cands:
                        break
                    worst_kept = 1 << 60
                    for new_i, kp, khf, kvf, kreg, dst_rgb, dst_trans in kept_variants:
                        if restrict:
                            if same_pal_remap and kp != p:
                                continue
                            if region_split and (kp not in reg_pals[creg] or kreg != creg):
                                continue
                        d = 0
                        for k in range(64):
                            e_k = rgb_l1(src_rgb[k], dst_rgb[k])
                            if src_trans[k] != dst_trans[k]:
                                e_k += ALPHA_MISMATCH_PENALTY
                            d += e_k * px_w[k]
                            if d >= worst_kept and len(top_cands) >= 12:
                                break
                        if len(top_cands) < 12 or d < worst_kept:
                            top_cands.append((d, (new_i, kp, khf, kvf), dst_rgb))
                            top_cands.sort(key=lambda x: x[0])
                            if len(top_cands) > 12:
                                top_cands.pop()
                            if len(top_cands) == 12:
                                worst_kept = top_cands[-1][0]
                dropped_top_cands[cell_i] = top_cands
                new_cell_map.append(top_cands[0][1])

        # Pass 2 (ICM): refine dropped cells for neighbor-edge excess-seam continuity
        if seam_w > 0 and dropped_top_cands:
            rendered_rgb: List[List[Tuple[int, int, int]]] = []
            for cell_i, (utid, pi, hf, vf) in enumerate(new_cell_map):
                if utid < 0:
                    rendered_rgb.append([backdrop_rgb] * 64)
                else:
                    tf = flip_idx64(kept_tiles[utid], hf, vf)
                    prgb = pal_rgbs[pi]
                    rendered_rgb.append([backdrop_rgb if ci == 0 else prgb[ci] for ci in tf])
            for _sweep in range(3):
                changed = False
                for cell_i, cands in dropped_top_cands.items():
                    nl, nr, nt, nb = nbr_l[cell_i], nbr_r[cell_i], nbr_t[cell_i], nbr_b[cell_i]
                    left_px  = rendered_rgb[nl] if nl >= 0 else None
                    right_px = rendered_rgb[nr] if nr >= 0 else None
                    top_px   = rendered_rgb[nt] if nt >= 0 else None
                    bot_px   = rendered_rgb[nb] if nb >= 0 else None
                    sdl, sdr, sdt, sdb = src_diff_l[cell_i], src_diff_r[cell_i], src_diff_t[cell_i], src_diff_b[cell_i]
                    best_tot = 1 << 60
                    best_entry = new_cell_map[cell_i]
                    best_rgb = rendered_rgb[cell_i]
                    for self_d, entry, dst_rgb in cands:
                        seam_d = 0
                        if left_px is not None:
                            for r in range(8):
                                d = rgb_l1(dst_rgb[r * 8], left_px[r * 8 + 7]) - sdl[r]
                                if d > 0:
                                    seam_d += d
                        if right_px is not None:
                            for r in range(8):
                                d = rgb_l1(dst_rgb[r * 8 + 7], right_px[r * 8]) - sdr[r]
                                if d > 0:
                                    seam_d += d
                        if top_px is not None:
                            for c in range(8):
                                d = rgb_l1(dst_rgb[c], top_px[56 + c]) - sdt[c]
                                if d > 0:
                                    seam_d += d
                        if bot_px is not None:
                            for c in range(8):
                                d = rgb_l1(dst_rgb[56 + c], bot_px[c]) - sdb[c]
                                if d > 0:
                                    seam_d += d
                        tot = self_d + seam_w * 4 * seam_d
                        if tot < best_tot:
                            best_tot = tot
                            best_entry = entry
                            best_rgb = dst_rgb
                    if best_entry != new_cell_map[cell_i]:
                        new_cell_map[cell_i] = best_entry
                        rendered_rgb[cell_i] = best_rgb
                        changed = True
                if not changed:
                    break

        uniq_tiles = kept_tiles
        cell_map = new_cell_map

    scr2_words: List[int] = []
    for utid, pi, hf, vf in cell_map:
        if utid < 0:
            scr2_words.append(0)
        else:
            tid = vram_base + utid
            pal = SCR2_PAL_BASE + pi
            scr2_words.append((hf << 15) | (vf << 14) | ((pal & 0xF) << 9) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in uniq_tiles:
        tile_words.extend(encode_k2ge_tile(t))
    flat_pals: List[int] = []
    for p in pals:
        flat_pals.extend(p)

    PREV_DIR.mkdir(parents=True, exist_ok=True)
    prev = Image.new("RGB", (BG_MAP_W * 8, BG_MAP_H * 8), backdrop_rgb)
    ppx = prev.load()
    for ty in range(BG_MAP_H):
        for tx in range(BG_MAP_W):
            utid, pi, hf, vf = cell_map[ty * BG_MAP_W + tx]
            if utid < 0:
                continue
            t = flip_idx64(uniq_tiles[utid], hf, vf)
            prgb = pal_rgbs[pi]
            for y in range(8):
                for x in range(8):
                    ci = t[y * 8 + x]
                    if ci != 0:
                        ppx[tx * 8 + x, ty * 8 + y] = prgb[ci]
    prev.save(PREV_DIR / f"parallax_{name}.png")
    wrap2x = Image.new("RGB", (BG_MAP_W * 16, BG_MAP_H * 8), backdrop_rgb)
    wrap2x.paste(prev, (0, 0))
    wrap2x.paste(prev, (BG_MAP_W * 8, 0))
    wrap2x.resize((BG_MAP_W * 16 * 3, BG_MAP_H * 8 * 3), Image.NEAREST).save(
        PREV_DIR / f"parallax_{name}_wrap2x_3x.png"
    )

    mode_str = "REPEAT" if scroll_mode == BG_MODE_REPEAT else ("VLOOP" if scroll_mode == BG_MODE_VERT_LOOP else "PROP")
    print(
        f"[parallax] {name}: {len(uniq_tiles)}/{max_tiles} VRAM tiles (base={vram_base}, "
        f"pruned from {pre_prune_count}), {len(tile_words)*2} B tiles, {len(scr2_words)*2} B map "
        f"[mode={mode_str} x={base_x}+{span_x} y={base_y}+{span_y}]"
        + (" [chip1:f_const2]" if chip1 else "")
    )
    return name, len(uniq_tiles), flat_pals, tile_words, scr2_words, pre_prune_count, chip1, scroll_mode, base_x, span_x, base_y, span_y, vram_base, bd_k


def fmt_u8(name: str, arr: List[int]) -> str:
    body = ", ".join(f"{v}u" for v in arr)
    return f"const sn_u8 {name}[{len(arr)}] = {{ {body} }};"


def fmt_u16(name: str, arr: List[int], per_line: int = 16) -> str:
    lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def apply_xzone_smooth_ocean_opt2(
    pals: List[int],
    tiles: List[int],
    smap: List[int],
    vbase: int,
) -> Tuple[int, List[int], List[int], List[int]]:
    """
    Replace X-Zone rows 8..22 with a lossless Bayer-dithered orbital ocean + wispy
    horizon cloud gradient (0 palette misses, ~97/213 tiles) while keeping the starry
    space sky and Full Moon (rows 0..6) verbatim and row 7 a clean dark space band.
    """
    import math
    pal_base = SCR2_PAL_BASE
    new_pals = list(pals)
    stops = [0x0FFF, 0x0FEB, 0x0EB6, 0x0C71, 0x0940, 0x0520]
    ocean_pals = {
        0: (0x0000, 0x0EB6, 0x0FEB, 0x0FFF),
        1: (0x0000, 0x0C71, 0x0EB6, 0x0FEB),
        2: (0x0000, 0x0940, 0x0C71, 0x0EB6),
        5: (0x0000, 0x0520, 0x0940, 0x0C71),
        6: (0x0000, 0x0C71, 0x0EB6, 0x0FFF),
    }
    for slot, p4 in ocean_pals.items():
        new_pals[slot * 4 : slot * 4 + 4] = list(p4)

    tile_map: Dict[Tuple[int, ...], int] = {}
    tile_words: List[int] = []
    new_map = [0] * (BG_MAP_W * BG_MAP_H)

    def intern(words: List[int]) -> int:
        key = tuple(words)
        if key not in tile_map:
            tile_map[key] = len(tile_map)
            tile_words.extend(words)
        return tile_map[key]

    solid_space_tile = encode_k2ge_tile(tuple([1] * 64))
    for ty in range(8):
        for tx in range(32):
            ent = smap[ty * 32 + tx]
            if ty == 7:
                ntid = intern(solid_space_tile)
                new_map[ty * 32 + tx] = ((4 + pal_base) << 9) | (ntid + vbase)
                continue
            if ent == 0:
                continue
            tid = (ent & 0x01FF) - vbase
            pal = ((ent >> 9) & 0x0F) - pal_base
            vf = (ent >> 14) & 1
            hf = (ent >> 15) & 1
            ntid = intern(tiles[tid * 8 : tid * 8 + 8])
            new_map[ty * 32 + tx] = (hf << 15) | (vf << 14) | ((pal + pal_base) << 9) | (ntid + vbase)

    bayer4 = (
        (0, 8, 2, 10),
        (12, 4, 14, 6),
        (3, 11, 1, 9),
        (15, 7, 13, 5),
    )
    stop_grid = [[0] * 256 for _ in range(120)]
    for dy in range(120):
        y = 64 + dy
        t = dy / 119.0
        for x in range(256):
            if dy < 2:
                stop_grid[dy][x] = 3
            elif dy < 4:
                stop_grid[dy][x] = 2
            elif dy < 8:
                stop_grid[dy][x] = 0
            else:
                wave = (
                    0.5 * math.sin(x * 2.0 * math.pi / 128.0 + 0.4)
                    + 0.3 * math.sin(x * 2.0 * math.pi / 64.0 + 1.9)
                    + 0.2 * math.cos(x * 2.0 * math.pi / 32.0)
                )
                env = math.exp(-((y - 84.0) / 18.0) ** 2)
                wisp = -0.18 * env * max(0.0, wave + 0.35)
                u = max(0.0, min(1.0, (t ** 0.85) + wisp)) * (len(stops) - 1)
                k = min(len(stops) - 2, int(u))
                frac = u - k
                b = (bayer4[y & 3][x & 3] + 0.5) / 16.0
                stop_grid[dy][x] = k + 1 if frac > b else k

    for ty in range(8, 23):
        for tx in range(32):
            used_c = {stops[stop_grid[(ty - 8) * 8 + r][tx * 8 + c]] for r in range(8) for c in range(8)}
            chosen = next((s for s in (0, 1, 2, 5, 6) if used_c.issubset(set(ocean_pals[s][1:]))), 0)
            p4 = ocean_pals[chosen]
            idx64 = tuple(
                p4.index(stops[stop_grid[(ty - 8) * 8 + r][tx * 8 + c]])
                for r in range(8)
                for c in range(8)
            )
            ntid = intern(encode_k2ge_tile(idx64))
            new_map[ty * 32 + tx] = ((chosen + pal_base) << 9) | (ntid + vbase)

    return len(tile_map), new_pals, tile_words, new_map


def main() -> int:
    rom, rom_sha = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    sources = [
        (SA1_EU_ROM, rom_sha),
        kpal.DEFAULT_OVERRIDES_PATH,
    ]

    results = []
    prune_notes: List[str] = []
    for spec in ZONE_ROM_SPECS:
        name, ntiles, pals, tiles, smap, pre_cnt, chip1, smode, bx, sx, by, sy, vbase, bdk = extract_zone_bg_from_rom(rom, *spec)
        if name == "z7_xzone":
            ntiles, pals, tiles, smap = apply_xzone_smooth_ocean_opt2(pals, tiles, smap, vbase)
        results.append((name, ntiles, pals, tiles, smap, chip1, smode, bx, sx, by, sy, vbase, bdk))
        prune_notes.append(f"{name}: {pre_cnt} -> {ntiles} tiles (base {vbase}, max {VRAM_BG_END - vbase})")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "zone_parallax_bg.h"
    c_path = GEN_DIR / "zone_parallax_bg.c"

    h_lines = [
        "#ifndef ZONE_PARALLAX_BG_H",
        "#define ZONE_PARALLAX_BG_H",
        "",
        '#include "../../src/core/sn_types.h"',
        "",
        f"#define SN_BG_VRAM_BASE   {VRAM_BG_BASE}u",
        f"#define SN_BG_PAL_BASE    {SCR2_PAL_BASE}u",
        f"#define SN_BG_MAP_W       {BG_MAP_W}u",
        f"#define SN_BG_MAP_H       {BG_MAP_H}u",
        f"#define SN_BG_ZONE_COUNT    {len(results)}u",
        "#define SN_BG_Z6_ERZ        5u",
        "#define SN_BG_Z6_ERZ_LAUNCH 5u",
        "#define SN_BG_Z6_CAZ        6u",
        "#define SN_BG_Z7_XZONE      7u",
        "#define SN_BG_Z7_MOON       8u",
        "#define SN_BG_Z2_SBZ2       9u",
        "#define SN_BG_Z4_IMZ_CAVERN 10u",
        "#define SN_BG_Z6_ERZ_SUNSET 11u",
        "#define SN_BG_Z6_ERZ_CLOUDS 12u",
        "#define SN_BG_Z6_ERZ_SPACE  13u",
        "",
        "#define SN_BG_MODE_PROP      0u",
        "#define SN_BG_MODE_REPEAT    1u",
        "#define SN_BG_MODE_VERT_LOOP 2u",
        "",
        "typedef struct SnParallaxBgDesc {",
        "    const sn_u16 *pals;       /* 8 palettes x 4 BGR444 = 32 u16 */",
        "    const sn_u16 *tiles;      /* tile_count x 8 u16 */",
        "    sn_u16        tile_count;",
        "    const sn_u16 *map;        /* 32x32 ready-to-write SCR2 entries */",
        "} SnParallaxBgDesc;",
        "",
        f"extern const SnParallaxBgDesc g_sn_parallax_bgs[{len(results)}];",
        f"extern const sn_u16 g_sn_bg_vram_base[{len(results)}];",
        f"extern const sn_u16 g_sn_bg_backdrop[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_mode[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_base_x[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_span_x[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_base_y[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_span_y[{len(results)}];",
        "",
        "#endif /* ZONE_PARALLAX_BG_H */",
        "",
    ]
    h_path.write_text("\n".join(h_lines), encoding="utf-8", newline="\n")
    provenance.stamp(h_path, sources, generator="tools/extract_parallax_bg.py", notes=prune_notes)

    c_parts = [
        '#include "zone_parallax_bg.h"',
    ]
    for name, ntiles, pals, tiles, smap, chip1, _sm, _bx, _sx, _by, _sy, _vb, _bk in results:
        if chip1:
            c_parts.append(CHIP1_PRAGMA_BEGIN)
        c_parts.append(fmt_u16(f"s_bg_{name}_pals", pals, 4))
        c_parts.append(fmt_u16(f"s_bg_{name}_tiles", tiles, 16))
        c_parts.append(fmt_u16(f"s_bg_{name}_map", smap, 16))
        if chip1:
            c_parts.append(CHIP1_PRAGMA_END)

    desc_lines = [f"const SnParallaxBgDesc g_sn_parallax_bgs[{len(results)}] = {{"]
    for name, ntiles, _p, _t, _m, _c1, _sm, _bx, _sx, _by, _sy, _vb, _bk in results:
        desc_lines.append(f"    {{ s_bg_{name}_pals, s_bg_{name}_tiles, {ntiles}u, s_bg_{name}_map }},")
    desc_lines.append("};")
    c_parts.append("\n".join(desc_lines))
    c_parts.append(fmt_u16("g_sn_bg_vram_base", [r[11] for r in results], 16))
    c_parts.append(fmt_u16("g_sn_bg_backdrop", [r[12] for r in results], 16))
    c_parts.append(fmt_u8("g_sn_bg_mode", [r[6] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_base_x", [r[7] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_span_x", [r[8] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_base_y", [r[9] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_span_y", [r[10] for r in results]))
    c_path.write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(c_path, sources, generator="tools/extract_parallax_bg.py", notes=prune_notes)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
