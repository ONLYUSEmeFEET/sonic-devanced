#!/usr/bin/env python3
"""
extract_knuckles_assets.py - Extract playable Knuckles dual-layer 6-color K2GE
sprites (97 frames) and 16x16 dual-palette HUD life icon directly from canonical
hash-verified sources into Chip 1 (f_const2).

Inputs (verified against manifests/canonical_sonicn_v1.0.14.sha256 & SHA-256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin
  - reference/sonic_advance/sa2-main.zip (strictly in memory for Knuckles.png life icon)

Outputs (generated locally under build/, placed in Chip 1 f_const2):
  - build/gen_assets/knuckles_gfx.h
  - build/gen_assets/knuckles_gfx.c
  - build/ngpc_preview/knuckles_sprites_3x.png
"""
from __future__ import annotations

import io
import pathlib
import struct
import sys
import zipfile
from typing import Dict, List, Optional, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_nghz_assets as ex
import provenance

SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""

KNUX_MAX_CELLS_BUDGET = 31  # Matches NGHZ1_SONIC_MAX_CELLS (VRAM 320..350)


def extract_dual_layer_knux_grid(
    grid: List[List[int]],
    knux_pal12: Sequence[int],
    anchor_mode: str = "floor",
    keep_specks: bool = False,
    anchor_xy: Optional[Tuple[int, int]] = None,
) -> Dict:
    """
    Split a decoded 4bpp Knuckles pixel grid into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Dark outline (idx 1), Knuckles Red (idx 2), White gloves/eyes (idx 3)
      - Layer B (PAL_SPR 1): Brown shadow (idx 1), Peach muzzle (idx 2), Bright green shoes (idx 3)
    """
    pal_a = (0, knux_pal12[12], knux_pal12[3], knux_pal12[13])
    pal_b = (0, knux_pal12[8], knux_pal12[9], knux_pal12[11])

    layer_a_map = {
        1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 12: 1, 13: 3, 14: 1, 15: 2,
    }
    layer_b_map = {
        6: 2, 7: 2, 8: 1, 9: 2, 10: 3, 11: 3,
    }

    h = len(grid)
    w = len(grid[0])
    specks_pruned = 0 if keep_specks else ex.prune_detached_specks(grid, max_speck_px=3)

    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    cx0, cy0 = min_x, min_y
    cx1, cy1 = max_x + 1, max_y + 1
    if anchor_xy is not None:
        anchor_x, anchor_y = anchor_xy
    elif anchor_mode == "wall_right":
        anchor_x = (max_x + 1) - 15
        anchor_y = (min_y + max_y + 1) // 2
    elif anchor_mode == "floor_roll":
        anchor_x = (min_x + max_x + 1) // 2
        anchor_y = (max_y + 1) - 10
    elif anchor_mode == "center":
        anchor_x = (min_x + max_x + 1) // 2
        anchor_y = (min_y + max_y + 1) // 2
    else:
        anchor_x = (min_x + max_x + 1) // 2
        anchor_y = (max_y + 1) - 15

    cells = []
    for ty in range(cy0, cy1, 8):
        for tx in range(cx0, cx1, 8):
            idx_a = [0] * 64
            idx_b = [0] * 64
            has_a = False
            has_b = False
            for r in range(8):
                gy = ty + r
                if gy >= h:
                    continue
                for c in range(8):
                    gx = tx + c
                    if gx >= w:
                        continue
                    p = grid[gy][gx]
                    if p in layer_a_map:
                        idx_a[r * 8 + c] = layer_a_map[p]
                        has_a = True
                    elif p in layer_b_map:
                        idx_b[r * 8 + c] = layer_b_map[p]
                        has_b = True
            if has_a:
                cells.append({
                    "dx": tx - anchor_x,
                    "dy": ty - anchor_y,
                    "pal": 0,
                    "words": ex.encode_k2ge_tile(idx_a),
                })
            if has_b:
                cells.append({
                    "dx": tx - anchor_x,
                    "dy": ty - anchor_y,
                    "pal": 1,
                    "words": ex.encode_k2ge_tile(idx_b),
                })
    return {
        "pal_a": pal_a,
        "pal_b": pal_b,
        "cells": cells,
        "specks_pruned": specks_pruned,
    }


def extract_knux_life_icon_5tiles(zf: zipfile.ZipFile) -> List[int]:
    """
    Extract Knuckles' 16x16 dual-palette HUD life icon from
    sa2-main/graphics/sa1/ui/icon_lives/Knuckles.png into the exact 5-tile layout
    at VRAM 459..463 used by _ngpc_emit_hud_oam:
      - Tiles 0..3 (PAL 0): 16x16 red dreadlocks + dark outline + white eyes
      - Tile 4     (PAL 1): 8x8 overlay at (x=+6, y=+8) for peach muzzle + brown chin
    Flipped horizontally to face right (matching Sonic's life icon).
    """
    im = Image.open(io.BytesIO(zf.read("sa2-main/graphics/sa1/ui/icon_lives/Knuckles.png")))
    px = im.load()
    grid = [[px[15 - x, y] for x in range(16)] for y in range(16)]

    # Knuckles.pal indices: 0=bg, 1=grey, 2=mid red, 3=bright red, 4=dark red, 5=purple eyes,
    # 6/7=yellow, 8=brown, 9=peach, 10/11=green, 12=charcoal, 13=white, 14=mid grey
    la_map = {1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 12: 1, 13: 3, 14: 1, 15: 2}
    lb_map = {6: 2, 7: 2, 8: 1, 9: 2, 10: 3, 11: 3}

    words: List[int] = []
    # Tiles 0..3: Layer A (PAL 0) in 2x2 order (TL, TR, BL, BR)
    for ty in (0, 8):
        for tx in (0, 8):
            idx64 = [0] * 64
            for r in range(8):
                for c in range(8):
                    p = grid[ty + r][tx + c]
                    if p in la_map:
                        idx64[r * 8 + c] = la_map[p]
            words.extend(ex.encode_k2ge_tile(idx64))

    # Tile 4: Layer B (PAL 1) overlay anchored at (x=+6, y=+8), matching Sonic's (12, 106) OAM slot
    idx_b = [0] * 64
    for r in range(8):
        gy = 8 + r
        for c in range(8):
            gx = 6 + c
            if gx < 16 and gy < 16:
                p = grid[gy][gx]
                if p in lb_map:
                    idx_b[r * 8 + c] = lb_map[p]
    words.extend(ex.encode_k2ge_tile(idx_b))
    assert len(words) == 40
    return words


def main() -> int:
    retail_root = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14"
    canon = ex.load_canonical_manifest(REPO_ROOT)
    app, sha_app = ex.verify_and_load(retail_root, "system/apps/sonicn/sonicn.app", canon)
    chr4, sha_chr4 = ex.verify_and_load(retail_root, "system/apps/sonicn/action_char4.bin", canon)
    app_code_off = struct.unpack_from("<I", app, 25 * 4)[0]

    if not SA2_ZIP.is_file():
        raise FileNotFoundError(f"Missing {SA2_ZIP}")
    zip_sha = provenance.sha256_file(SA2_ZIP)

    # Read canonical Knuckles palette (pal_id = 5) directly from sonicn.app
    pal_raw = struct.unpack_from("<16H", app, app_code_off + (ex.VA_SPR_PALS + 5 * 32 - 0x10000000))
    knux_pal12 = [ex.bgr555_to_k2ge(c) for c in pal_raw]

    # Frame layout matches Sonic's SN_FRAME_* indices 0..68 and 80..85, while placing
    # Knuckles' Punch/Uppercut at 32..39, Glide/Slide/Drop at 69..79, and Climb/Ledge/Swim at 86..96.
    # Each tuple: (name, aid, var, fi, anchor_mode)
    knux_specs: List[Tuple[str, int, int, int, str]] = [
        ("idle_0",        199, 0, 0, "floor"),       #  0: SN_FRAME_IDLE
        ("walk_0",        203, 0, 0, "floor"),       #  1: SN_FRAME_WALK0
        ("walk_1",        203, 0, 1, "floor"),       #  2
        ("walk_2",        203, 0, 2, "floor"),       #  3
        ("walk_3",        203, 0, 3, "floor"),       #  4
        ("walk_4",        203, 0, 4, "floor"),       #  5
        ("walk_5",        203, 0, 5, "floor"),       #  6
        ("walk_6",        203, 0, 6, "floor"),       #  7
        ("walk_7",        203, 0, 3, "floor"),       #  8 (7-frame retail walk padded to 8-step cycle)
        ("run_0",         204, 0, 0, "floor"),       #  9: SN_FRAME_RUN0
        ("run_1",         204, 0, 2, "floor"),       # 10
        ("run_2",         204, 0, 4, "floor"),       # 11
        ("run_3",         204, 0, 6, "floor"),       # 12
        ("spin_0",        207, 0, 0, "floor_roll"),  # 13: SN_FRAME_SPIN0
        ("spin_1",        207, 0, 1, "floor_roll"),  # 14
        ("spin_2",        207, 0, 2, "floor_roll"),  # 15
        ("spin_3",        207, 0, 3, "floor_roll"),  # 16
        ("wall_run_0",    204, 0, 0, "wall_right"),  # 17: SN_FRAME_WALL_RUN0 (rotated 90 CCW)
        ("wall_run_1",    204, 0, 2, "wall_right"),  # 18
        ("wall_run_2",    204, 0, 4, "wall_right"),  # 19
        ("wall_run_3",    204, 0, 6, "wall_right"),  # 20
        ("peelout_0",     204, 0, 1, "floor"),       # 21: SN_FRAME_PEELOUT0
        ("peelout_1",     204, 0, 3, "floor"),       # 22
        ("peelout_2",     204, 0, 5, "floor"),       # 23
        ("peelout_3",     204, 0, 0, "floor"),       # 24
        ("idle_excl",     200, 0, 1, "floor"),       # 25: SN_FRAME_IDLE_EXCL (fist windup)
        ("idle_tap0",     200, 0, 4, "floor"),       # 26: SN_FRAME_IDLE_TAP0 (fist punch into palm 0)
        ("idle_tap1",     200, 0, 6, "floor"),       # 27: SN_FRAME_IDLE_TAP1 (fist punch into palm 1)
        ("crouch",        202, 0, 3, "floor"),       # 28: SN_FRAME_CROUCH
        ("lookup",        201, 0, 2, "floor"),       # 29: SN_FRAME_LOOKUP
        ("spindash_0",    217, 0, 0, "floor_roll"),  # 30: SN_FRAME_SPINDASH
        ("spindash_1",    217, 0, 2, "floor_roll"),  # 31: SN_FRAME_SPINDASH1
        ("punch1_0",      249, 0, 0, "floor"),       # 32: SN_KFRAME_PUNCH1_0 (windup)
        ("punch1_1",      249, 0, 2, "floor"),       # 33: SN_KFRAME_PUNCH1_1 (right hook extend)
        ("punch1_2",      249, 0, 3, "floor"),       # 34: SN_KFRAME_PUNCH1_2 (follow-through)
        ("punch2_0",      249, 1, 1, "floor"),       # 35: SN_KFRAME_PUNCH2_0 (left coil windup)
        ("punch2_1",      249, 1, 2, "floor"),       # 36: SN_KFRAME_PUNCH2_1 (left cross extend)
        ("punch2_2",      249, 1, 3, "floor"),       # 37: SN_KFRAME_PUNCH2_2 (follow-through)
        ("uppercut_0",    250, 1, 0, "floor"),       # 38: SN_KFRAME_UPPERCUT0 (sky-high rising fist)
        ("uppercut_1",    250, 1, 1, "floor"),       # 39: SN_KFRAME_UPPERCUT1 (rising twist)
        ("skid_0",        206, 0, 0, "floor"),       # 40: SN_FRAME_SKID
        ("skid_1",        206, 0, 2, "floor"),       # 41: SN_FRAME_SKID1
        ("spring_up_0",   209, 0, 0, "floor"),       # 42: SN_FRAME_SPRING_UP0
        ("spring_up_1",   209, 0, 2, "floor"),       # 43: SN_FRAME_SPRING_UP1
        ("spring_flip_0", 210, 0, 0, "floor"),       # 44: SN_FRAME_SPRING_FLIP0
        ("spring_flip_1", 210, 0, 2, "floor"),       # 45
        ("spring_flip_2", 210, 0, 4, "floor"),       # 46
        ("spring_flip_3", 210, 0, 6, "floor"),       # 47
        ("spring_spin_0", 224, 0, 0, "floor"),       # 48: SN_FRAME_SPRING_SPIN0
        ("spring_spin_1", 224, 0, 1, "floor"),       # 49
        ("spring_spin_2", 224, 0, 2, "floor"),       # 50
        ("spring_spin_3", 224, 0, 3, "floor"),       # 51
        ("air_fall_0",    209, 2, 0, "floor"),       # 52: SN_FRAME_AIR_FALL0 (SA1 CHARSTATE_19)
        ("air_fall_1",    209, 2, 2, "floor"),       # 53: SN_FRAME_AIR_FALL1 (SA1 CHARSTATE_19)
        ("grind_0",       206, 0, 1, "floor"),       # 54: SN_FRAME_GRIND
        ("grind_1",       206, 0, 3, "floor"),       # 55: SN_FRAME_GRIND1
        ("balance_fwd0",  212, 0, 1, "floor"),       # 56: SN_FRAME_BALANCE_FWD0
        ("balance_fwd1",  212, 0, 3, "floor"),       # 57: SN_FRAME_BALANCE_FWD1
        ("balance_bwd0",  213, 0, 1, "floor"),       # 58: SN_FRAME_BALANCE_BWD0
        ("balance_bwd1",  213, 0, 3, "floor"),       # 59: SN_FRAME_BALANCE_BWD1
        ("push_0",        211, 0, 1, "floor"),       # 60: SN_FRAME_PUSH0
        ("push_1",        211, 0, 3, "floor"),       # 61: SN_FRAME_PUSH1
        ("hurt_0",        218, 0, 0, "floor"),       # 62: SN_FRAME_HURT0
        ("hurt_1",        218, 0, 2, "floor"),       # 63: SN_FRAME_HURT1
        ("victory_0",     221, 0, 6, "floor"),       # 64: SN_FRAME_VICTORY0
        ("victory_1",     221, 0, 7, "floor"),       # 65: SN_FRAME_VICTORY1
        ("death",         220, 0, 0, "floor"),       # 66: SN_FRAME_DEATH
        ("hang_0",        242, 0, 0, "floor"),       # 67: SN_FRAME_HANG0
        ("hang_1",        242, 0, 2, "floor"),       # 68: SN_FRAME_HANG1
        ("glide_0",       260, 0, 0, "center"),      # 69: SN_KFRAME_GLIDE0
        ("glide_1",       260, 0, 1, "center"),      # 70: SN_KFRAME_GLIDE1
        ("glide_turn_0",  261, 0, 0, "center"),      # 71: SN_KFRAME_GLIDE_TURN0
        ("glide_turn_1",  261, 1, 0, "center"),      # 72: SN_KFRAME_GLIDE_TURN1
        ("glide_turn_2",  261, 2, 0, "center"),      # 73: SN_KFRAME_GLIDE_TURN2
        ("glide_turn_3",  261, 3, 0, "center"),      # 74: SN_KFRAME_GLIDE_TURN3
        ("glide_slide_0", 262, 0, 0, "floor_roll"),  # 75: SN_KFRAME_GLIDE_SLIDE0
        ("glide_slide_1", 262, 0, 1, "floor_roll"),  # 76: SN_KFRAME_GLIDE_SLIDE1
        ("glide_drop_0",  263, 0, 1, "floor"),       # 77: SN_KFRAME_GLIDE_DROP0
        ("glide_drop_1",  263, 0, 4, "floor"),       # 78: SN_KFRAME_GLIDE_DROP1
        ("glide_land",    263, 1, 2, "floor"),       # 79: SN_KFRAME_GLIDE_LAND
        ("victory_spin0", 221, 0, 0, "floor"),       # 80: SN_FRAME_VICTORY_SPIN0
        ("victory_spin1", 221, 0, 1, "floor"),       # 81
        ("victory_spin2", 221, 0, 2, "floor"),       # 82
        ("victory_spin3", 221, 0, 3, "floor"),       # 83
        ("victory_spin4", 221, 0, 4, "floor"),       # 84
        ("victory_spin5", 221, 0, 5, "floor"),       # 85: SN_FRAME_VICTORY_SPIN5
        ("wall_grab",     264, 0, 0, "floor"),       # 86: SN_KFRAME_WALL_GRAB
        ("climb_0",       265, 0, 0, "floor"),       # 87: SN_KFRAME_CLIMB0
        ("climb_1",       265, 0, 2, "floor"),       # 88
        ("climb_2",       265, 0, 3, "floor"),       # 89
        ("climb_3",       265, 0, 5, "floor"),       # 90
        ("ledge_0",       265, 3, 0, "floor"),       # 91: SN_KFRAME_LEDGE0 (SA1 CHARSTATE_74)
        ("ledge_1",       265, 4, 0, "floor"),       # 92: SN_KFRAME_LEDGE1 (SA1 CHARSTATE_75)
        ("swim_0",        245, 0, 0, "center"),      # 93: SN_KFRAME_SWIM0 (SA1 CHARSTATE_KNUCKLES_SWIM)
        ("swim_1",        245, 0, 2, "center"),      # 94: SN_KFRAME_SWIM1 (SA1 CHARSTATE_KNUCKLES_SWIM)
        ("float_0",       269, 0, 0, "center"),      # 95: SN_KFRAME_FLOAT0 (SA1 CHARSTATE_KNUCKLES_FLOAT)
        ("float_1",       269, 0, 2, "center"),      # 96: SN_KFRAME_FLOAT1 (SA1 CHARSTATE_KNUCKLES_FLOAT)
        ("idle_1",        199, 0, 1, "floor"),       # 97: SN_KFRAME_IDLE1 (bob stance 1)
        ("idle_2",        199, 0, 2, "floor"),       # 98: SN_KFRAME_IDLE2 (bob stance 2)
        ("idle_3",        199, 0, 3, "floor"),       # 99: SN_KFRAME_IDLE3 (bob stance peak)
        ("idle_4",        199, 0, 4, "floor"),       # 100: SN_KFRAME_IDLE4 (bob stance lower)
        ("uppercut_2",    250, 1, 2, "floor"),       # 101: SN_KFRAME_UPPERCUT2 (uppercut spin 1)
        ("uppercut_3",    250, 1, 3, "floor"),       # 102: SN_KFRAME_UPPERCUT3 (uppercut spin 2)
        # Retail SA1 HalfPipe wall-run animations (aid 235 v0/v1/v2 x 8 frames -> indices 103..126)
        ("hp_init_0",     235, 0, 0, "retail"),      # 103: SN_KFRAME_HP_INIT0
        ("hp_init_1",     235, 0, 1, "retail"),      # 104
        ("hp_init_2",     235, 0, 2, "retail"),      # 105
        ("hp_init_3",     235, 0, 3, "retail"),      # 106
        ("hp_init_4",     235, 0, 4, "retail"),      # 107
        ("hp_init_5",     235, 0, 5, "retail"),      # 108
        ("hp_init_6",     235, 0, 6, "retail"),      # 109
        ("hp_init_7",     235, 0, 7, "retail"),      # 110
        ("hp_towall_0",   235, 1, 0, "retail"),      # 111: SN_KFRAME_HP_TOWALL0
        ("hp_towall_1",   235, 1, 1, "retail"),      # 112
        ("hp_towall_2",   235, 1, 2, "retail"),      # 113
        ("hp_towall_3",   235, 1, 3, "retail"),      # 114
        ("hp_towall_4",   235, 1, 4, "retail"),      # 115
        ("hp_towall_5",   235, 1, 5, "retail"),      # 116
        ("hp_towall_6",   235, 1, 6, "retail"),      # 117
        ("hp_towall_7",   235, 1, 7, "retail"),      # 118
        ("hp_onwall_0",   235, 2, 0, "retail"),      # 119: SN_KFRAME_HP_ONWALL0
        ("hp_onwall_1",   235, 2, 1, "retail"),      # 120
        ("hp_onwall_2",   235, 2, 2, "retail"),      # 121
        ("hp_onwall_3",   235, 2, 3, "retail"),      # 122
        ("hp_onwall_4",   235, 2, 4, "retail"),      # 123
        ("hp_onwall_5",   235, 2, 5, "retail"),      # 124
        ("hp_onwall_6",   235, 2, 6, "retail"),      # 125
        ("hp_onwall_7",   235, 2, 7, "retail"),      # 126
    ]

    frames: List[Dict] = []
    max_cells = 0
    for name, aid, var, fi, anchor in knux_specs:
        if anchor == "retail":
            grid, _pal16, ox, oy = ex.decode_sonicn_oam_sprite(
                app, app_code_off, chr4, aid, var, fi, return_origin=True
            )
            fr = extract_dual_layer_knux_grid(
                grid, knux_pal12, anchor_mode="floor", anchor_xy=(ox, oy)
            )
        else:
            grid, _pal16 = ex.decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
            if anchor == "wall_right":
                # Flip facing-left run frame to facing-right, then rotate 90 deg CCW -> feet on +X wall
                gh, gw = len(grid), len(grid[0])
                right_grid = [row[::-1] for row in grid]
                grid = [[right_grid[nx][gw - 1 - ny] for nx in range(gh)] for ny in range(gw)]
            fr = extract_dual_layer_knux_grid(
                grid, knux_pal12, anchor_mode=anchor, keep_specks=(name == "balance_fwd1")
            )
        fr["name"] = name
        n_cells = len(fr["cells"])
        if n_cells > max_cells:
            max_cells = n_cells
        assert n_cells <= KNUX_MAX_CELLS_BUDGET, (
            f"Knuckles frame '{name}' has {n_cells} cells > {KNUX_MAX_CELLS_BUDGET} VRAM budget!"
        )
        frames.append(fr)

    with zipfile.ZipFile(SA2_ZIP, "r") as zf:
        life_icon_words = extract_knux_life_icon_5tiles(zf)

    pal_a = frames[0]["pal_a"]
    pal_b = frames[0]["pal_b"]

    frame_start: List[int] = []
    frame_count: List[int] = []
    cell_dx: List[int] = []
    cell_dy: List[int] = []
    cell_pal: List[int] = []
    tile_words: List[int] = []
    for fr in frames:
        frame_start.append(len(cell_dx))
        frame_count.append(len(fr["cells"]))
        for cell in fr["cells"]:
            cell_dx.append(cell["dx"])
            cell_dy.append(cell["dy"])
            cell_pal.append(cell["pal"])
            tile_words.extend(cell["words"])

    # Render 3x visual verification sheet (all 97 frames + 16x16 dual-palette life icon)
    PREV_DIR.mkdir(parents=True, exist_ok=True)
    cols = 10
    cw, ch = 48, 48
    rows = (len(frames) + 1 + cols - 1) // cols
    prev = Image.new("RGB", (cols * cw, rows * ch), (24, 36, 56))
    ppx = prev.load()
    for fi, fr in enumerate(frames):
        cx = (fi % cols) * cw + cw // 2
        cy = (fi // cols) * ch + ch // 2 + 4
        for cell in fr["cells"]:
            cp = pal_a if cell["pal"] == 0 else pal_b
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci and 0 <= bx + lx < prev.width and 0 <= by + ly < prev.height:
                        ppx[bx + lx, by + ly] = ex.k2ge_to_rgb8(cp[ci])
    # Draw 5-tile dual-palette Knuckles life icon in the last cell
    li_idx = len(frames)
    lx0 = (li_idx % cols) * cw + (cw - 16) // 2
    ly0 = (li_idx // cols) * ch + (ch - 16) // 2
    for ti, (ox, oy, cp) in enumerate((
        (0, 0, pal_a), (8, 0, pal_a), (0, 8, pal_a), (8, 8, pal_a), (6, 8, pal_b)
    )):
        tw = life_icon_words[ti * 8 : (ti + 1) * 8]
        for ly in range(8):
            for lx in range(8):
                ci = (tw[ly] >> (14 - lx * 2)) & 3
                if ci:
                    ppx[lx0 + ox + lx, ly0 + oy + ly] = ex.k2ge_to_rgb8(cp[ci])
    prev.resize((prev.width * 3, prev.height * 3), Image.NEAREST).save(PREV_DIR / "knuckles_sprites_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "knuckles_gfx.h"
    c_path = GEN_DIR / "knuckles_gfx.c"

    h_text = f"""#ifndef KNUCKLES_GFX_H
#define KNUCKLES_GFX_H

#include "../../src/core/sn_types.h"

#define KNUX_FRAME_COUNT   {len(frames)}u
#define KNUX_MAX_CELLS     {max_cells}u
#define KNUX_TOTAL_CELLS   {len(cell_dx)}u
#define KNUX_TOTAL_WORDS   {len(tile_words)}u

extern const sn_u16 g_knux_pal_a[4];
extern const sn_u16 g_knux_pal_b[4];
extern const sn_u16 g_knux_life_icon_tiles[40];
extern const sn_u16 g_knux_frame_start[{len(frame_start)}];
extern const sn_u8  g_knux_frame_count[{len(frame_count)}];
extern const sn_s8  g_knux_cell_dx[{len(cell_dx)}];
extern const sn_s8  g_knux_cell_dy[{len(cell_dy)}];
extern const sn_u8  g_knux_cell_pal[{len(cell_pal)}];
extern const sn_u16 g_knux_tiles[{len(tile_words)}];

#endif /* KNUCKLES_GFX_H */
"""
    h_path.write_text(h_text, encoding="utf-8", newline="\n")

    def fmt_s8_list(name: str, vals: Sequence[int], per_line: int = 16) -> str:
        lines = [f"const sn_s8 {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per_line):
            chunk = vals[i : i + per_line]
            row = ", ".join(f"{v:4d}" for v in chunk)
            comma = "," if i + per_line < len(vals) else ""
            lines.append(f"    {row}{comma}")
        lines.append("};")
        return "\n".join(lines)

    c_parts = [
        '#include "knuckles_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_u16("g_knux_pal_a", list(pal_a), 4),
        ex.format_c_array_u16("g_knux_pal_b", list(pal_b), 4),
        ex.format_c_array_u16("g_knux_life_icon_tiles", life_icon_words, 8),
        ex.format_c_array_u16("g_knux_frame_start", frame_start, 16),
        ex.format_c_array_u8("g_knux_frame_count", frame_count, 16),
        fmt_s8_list("g_knux_cell_dx", cell_dx, 16),
        fmt_s8_list("g_knux_cell_dy", cell_dy, 16),
        ex.format_c_array_u8("g_knux_cell_pal", cell_pal, 16),
        ex.format_c_array_u16("g_knux_tiles", tile_words, 8),
        CHIP1_PRAGMA_END,
    ]
    c_path.write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")

    total_b = (
        8 + 8 + 80 + len(frame_start) * 2 + len(frame_count)
        + len(cell_dx) * 3 + len(tile_words) * 2
    )
    sources = [
        (retail_root / "system/apps/sonicn/sonicn.app", sha_app),
        (retail_root / "system/apps/sonicn/action_char4.bin", sha_chr4),
        (SA2_ZIP, zip_sha),
    ]
    notes = [
        f"chip1:f_const2 frames={len(frames)} max_cells={max_cells}/{KNUX_MAX_CELLS_BUDGET} total={total_b} B",
        f"pal_a=({','.join(f'0x{c:04X}' for c in pal_a)}) pal_b=({','.join(f'0x{c:04X}' for c in pal_b)})",
    ]
    provenance.stamp(h_path, sources, generator="tools/extract_knuckles_assets.py", notes=notes)
    provenance.stamp(c_path, sources, generator="tools/extract_knuckles_assets.py", notes=notes)
    print(
        f"[knuckles] {len(frames)} dual-layer frames (peak {max_cells}/{KNUX_MAX_CELLS_BUDGET} cells, "
        f"{len(cell_dx)} total cells) + 5-tile life icon -> {total_b} B [chip1:f_const2]"
    )
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("knuckles_gfx",))
    except Exception as exc:
        print(f"[knuckles] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
