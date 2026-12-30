#!/usr/bin/env python3
"""
extract_amy_assets.py - Extract playable Amy dual-layer 6-color K2GE
sprites (120 frames) and 16x16 dual-palette HUD life icon directly from canonical
hash-verified sources into Chip 1 (f_const2).

Inputs (verified against manifests/canonical_sonicn_v1.0.14.sha256 & SHA-256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin
  - reference/sonic_advance/sa2-main.zip (strictly in memory for Amy.png life icon)

Outputs (generated locally under build/, placed in Chip 1 f_const2):
  - build/gen_assets/amy_gfx.h
  - build/gen_assets/amy_gfx.c
  - build/ngpc_preview/amy_sprites_3x.png
"""
from __future__ import annotations

import io
import pathlib
import struct
import sys
import zipfile
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_nghz_assets as ex
import extract_tails_assets as eta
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

AMY_MAX_CELLS_BUDGET = 31   # Matches NGHZ1_SONIC_MAX_CELLS (VRAM 320..350)
AMY_MAX_PER_SCANLINE = 16   # K2GE per-scanline sprite limit


def _extract_layer_independent(
    g: List[List[int]],
    lmap: Dict[int, int],
) -> List[List]:
    """
    Tile a single 2bpp layer independently over optimal 8x8 phase (0..7 x 0..7)
    to minimize cell count without forcing Layer A and Layer B onto the same grid.
    Each returned entry is [tx, ty, idx64, cnt, c1, c2, c3].
    """
    h = len(g)
    w = len(g[0])
    pts = [(x, y) for y in range(h) for x in range(w) if g[y][x] in lmap]
    if not pts:
        return []
    min_x = min(x for x, _ in pts)
    max_x = max(x for x, _ in pts)
    min_y = min(y for _, y in pts)
    max_y = max(y for _, y in pts)

    best = None
    for oy in range(8):
        for ox in range(8):
            sy = min_y - oy
            sx = min_x - ox
            cells = []
            for ty in range(sy, max_y + 1, 8):
                for tx in range(sx, max_x + 1, 8):
                    idx64 = [0] * 64
                    cnt = 0
                    c1 = 0
                    c2 = 0
                    c3 = 0
                    for r in range(8):
                        gy = ty + r
                        if not (0 <= gy < h):
                            continue
                        for c in range(8):
                            gx = tx + c
                            if 0 <= gx < w and g[gy][gx] in lmap:
                                v = lmap[g[gy][gx]]
                                idx64[r * 8 + c] = v
                                cnt += 1
                                if v == 1:
                                    c1 += 1
                                elif v == 2:
                                    c2 += 1
                                elif v == 3:
                                    c3 += 1
                    if cnt:
                        cells.append([tx, ty, idx64, cnt, c1, c2, c3])
            if best is None or len(cells) < len(best):
                best = cells
    assert best is not None
    return best


def extract_dual_layer_amy_grid(
    grid: List[List[int]],
    amy_pal12: Sequence[int],
    anchor_x: int,
    anchor_y: int,
) -> Dict:
    """
    Split a decoded 4bpp Amy pixel grid into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Black outline/pupils (idx 1 = 0x0000),
                             Bright pink fur      (idx 2 = 0x0B9F),
                             White gloves/eyes    (idx 3 = 0x0FFF)
      - Layer B (PAL_SPR 1): Peach muzzle/arms    (idx 1 = 0x05AF),
                             Bright red dress/boots/hammer (idx 2 = 0x000F),
                             Bright yellow hammer/rings    (idx 3 = 0x00FF)

    Uses independent 8x8 tile phasing per layer to minimize cell count. If a wide
    hammer frame still exceeds 31 cells or 16 sprites/scanline, trims only lowest-priority
    fringe, pure black-outline cells overlapping Layer B, or detached motion-smear cells
    so Amy's peach face/arms, red dress/boots, white gloves, and hammer head stay intact.
    """
    pal_a = (0, amy_pal12[12], amy_pal12[3], amy_pal12[13])
    pal_b = (0, amy_pal12[9], amy_pal12[11], amy_pal12[15])

    layer_a_map = {
        1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 6: 1, 7: 3, 12: 1, 13: 3,
    }
    layer_b_map = {
        8: 1, 9: 1, 10: 2, 11: 2, 14: 1, 15: 3,
    }

    h = len(grid)
    w = len(grid[0])
    g = [row[:] for row in grid]
    specks_pruned = ex.prune_detached_specks(g, max_speck_px=3)

    ca = _extract_layer_independent(g, layer_a_map)
    cb = _extract_layer_independent(g, layer_b_map)

    def max_scanline() -> int:
        sl: Dict[int, int] = {}
        for tx, ty, *_ in ca:
            for r in range(8):
                sl[ty + r] = sl.get(ty + r, 0) + 1
        for tx, ty, *_ in cb:
            for r in range(8):
                sl[ty + r] = sl.get(ty + r, 0) + 1
        return max(sl.values()) if sl else 0

    def has_b_overlap(tx: int, ty: int) -> bool:
        for bx, by, *_ in cb:
            if abs(bx - tx) < 8 and abs(by - ty) < 8:
                return True
        return False

    def near_pal_set(tx: int, ty: int, pset: set, pad: int) -> bool:
        for gy in range(max(0, ty - pad), min(h, ty + 8 + pad)):
            for gx in range(max(0, tx - pad), min(w, tx + 8 + pad)):
                if g[gy][gx] in pset:
                    return True
        return False

    while len(ca) + len(cb) > AMY_MAX_CELLS_BUDGET or max_scanline() > AMY_MAX_PER_SCANLINE:
        cands = []
        for i, (tx, ty, _idx64, cnt, _c1, c2, c3) in enumerate(ca):
            ov_b = has_b_overlap(tx, ty)
            if cnt <= 3:
                tier = 0
            elif c2 == 0 and c3 == 0 and ov_b:
                tier = 1
            elif c2 == 0 and c3 <= 4 and ov_b:
                tier = 2
            elif c2 == 0 and c3 == 0:
                tier = 3
            elif c2 == 0 and not near_pal_set(tx, ty, {8, 9, 14}, pad=3):
                tier = 4
            elif c2 == 0:
                tier = 6
            else:
                tier = 7
            cands.append((tier, cnt, "A", i))
        for i, (tx, ty, _idx64, cnt, c1, c2, _c3) in enumerate(cb):
            if cnt <= 3:
                tier = 0
            elif c1 == 0 and c2 == 0 and not near_pal_set(tx, ty, {10, 11}, pad=2):
                tier = 4
            elif c1 == 0 and c2 == 0:
                tier = 5
            elif c1 == 0:
                tier = 7
            else:
                tier = 8
            cands.append((tier, cnt, "B", i))
        cands.sort()
        _tier, _cnt, kind, idx_drop = cands[0]
        if kind == "A":
            ca.pop(idx_drop)
        else:
            cb.pop(idx_drop)

    ca.sort(key=lambda t: (t[1], t[0]))
    cb.sort(key=lambda t: (t[1], t[0]))
    cells = []
    for tx, ty, idx64, *_ in ca:
        cells.append({
            "dx": tx - anchor_x,
            "dy": ty - anchor_y,
            "pal": 0,
            "words": ex.encode_k2ge_tile(idx64),
        })
    for tx, ty, idx64, *_ in cb:
        cells.append({
            "dx": tx - anchor_x,
            "dy": ty - anchor_y,
            "pal": 1,
            "words": ex.encode_k2ge_tile(idx64),
        })

    return {
        "pal_a": pal_a,
        "pal_b": pal_b,
        "cells": cells,
        "specks_pruned": specks_pruned,
        "max_scanline": max_scanline(),
    }


def extract_amy_life_icon_5tiles(zf: zipfile.ZipFile) -> List[int]:
    """
    Extract Amy's 16x16 dual-palette HUD life icon from
    sa2-main/graphics/sa1/ui/icon_lives/Amy.png into the exact 5-tile layout
    at VRAM 459..463 used by _ngpc_emit_hud_oam:
      - Tiles 0..3 (PAL 0): 16x16 pink hair + white eyes + crisp black/magenta outline
      - Tile 4     (PAL 1): 8x8 overlay at (x=+6, y=+8) for peach muzzle/cheek
    Flipped horizontally to face right (matching Sonic/Tails/Knuckles life icons).
    """
    im = Image.open(io.BytesIO(zf.read("sa2-main/graphics/sa1/ui/icon_lives/Amy.png")))
    px = im.load()
    grid = [[px[15 - x, y] for x in range(16)] for y in range(16)]

    # Outside Tile 4 overlay (y < 8 or x < 6), map red headband (10/11) and outline (4/8/12) to PAL 0 idx 1.
    # Inside Tile 4 overlay (x=6..13, y=8..15), move peach muzzle (8/9/14) to PAL 1 idx 1 (peach)
    # so Amy's peach face renders cleanly without fighting Layer A.
    la_map = {1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 6: 1, 7: 3, 8: 1, 9: 2, 10: 1, 11: 1, 12: 1, 13: 3, 14: 3, 15: 3}
    lb_map = {8: 1, 9: 1, 14: 1}

    words: List[int] = []
    for ty in (0, 8):
        for tx in (0, 8):
            idx64 = [0] * 64
            for r in range(8):
                gy = ty + r
                for c in range(8):
                    gx = tx + c
                    p = grid[gy][gx]
                    if 6 <= gx < 14 and 8 <= gy < 16 and p in lb_map:
                        continue
                    if p in la_map:
                        idx64[r * 8 + c] = la_map[p]
            words.extend(ex.encode_k2ge_tile(idx64))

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

    # Read canonical Amy palette (pal_id = 7) directly from sonicn.app
    pal_raw = struct.unpack_from("<16H", app, app_code_off + (ex.VA_SPR_PALS + 7 * 32 - 0x10000000))
    amy_pal12 = [ex.bgr555_to_k2ge(c) for c in pal_raw]

    # Frame layout matches Sonic/Tails/Knuckles SN_FRAME_* indices 0..31, 40..68, and 80..85,
    # placing Ground Hammer 1 at 32..39, Uncurled Jump/Apex + Hammer Jump at 69..79,
    # Ground Hammer 2 / Giant Step / Step Slide / Step Skid / Air Hammer / Air Swirl at 86..109,
    # and all 10 extra Standing Idle sway + blink cels (oam 1..10) at 110..119.
    amy_specs: List[Tuple[str, int, int, int, str]] = [
        ("idle_0",        298, 0,  0, "retail"),      #   0: SN_FRAME_IDLE
        ("walk_0",        302, 0,  0, "retail"),      #   1: SN_FRAME_WALK0
        ("walk_1",        302, 0,  1, "retail"),      #   2
        ("walk_2",        302, 0,  2, "retail"),      #   3
        ("walk_3",        302, 0,  3, "retail"),      #   4
        ("walk_4",        302, 0,  4, "retail"),      #   5
        ("walk_5",        302, 0,  5, "retail"),      #   6
        ("walk_6",        302, 0,  6, "retail"),      #   7
        ("walk_7",        302, 0,  7, "retail"),      #   8
        ("run_0",         303, 0,  0, "retail"),      #   9: SN_FRAME_RUN0
        ("run_1",         303, 0,  1, "retail"),      #  10
        ("run_2",         303, 0,  3, "retail"),      #  11
        ("run_3",         303, 0,  4, "retail"),      #  12
        ("spin_0",        306, 0,  0, "retail"),      #  13: SN_FRAME_SPIN0 (forced tubes)
        ("spin_1",        306, 0,  1, "retail"),      #  14
        ("spin_2",        306, 0,  2, "retail"),      #  15
        ("spin_3",        306, 0,  3, "retail"),      #  16
        ("wall_run_0",    303, 0,  0, "wall_right"),  #  17: SN_FRAME_WALL_RUN0
        ("wall_run_1",    303, 0,  1, "wall_right"),  #  18
        ("wall_run_2",    303, 0,  3, "wall_right"),  #  19
        ("wall_run_3",    303, 0,  4, "wall_right"),  #  20
        ("peelout_0",     303, 0,  0, "retail"),      #  21: SN_FRAME_PEELOUT0
        ("peelout_1",     303, 0,  2, "retail"),      #  22
        ("peelout_2",     303, 0,  4, "retail"),      #  23
        ("peelout_3",     303, 0,  5, "retail"),      #  24
        ("idle_excl",     299, 0,  0, "retail"),      #  25: SN_FRAME_IDLE_EXCL
        ("idle_tap0",     299, 0,  2, "retail"),      #  26: SN_FRAME_IDLE_TAP0
        ("idle_tap1",     299, 0,  4, "retail"),      #  27: SN_FRAME_IDLE_TAP1
        ("crouch",        301, 0,  2, "retail"),      #  28: SN_FRAME_CROUCH
        ("lookup",        300, 0,  2, "retail"),      #  29: SN_FRAME_LOOKUP
        ("spindash_0",    316, 0,  0, "retail"),      #  30: SN_FRAME_SPINDASH
        ("spindash_1",    316, 0,  2, "retail"),      #  31: SN_FRAME_SPINDASH1
        ("hammer1_0",     348, 0,  0, "retail"),      #  32: SN_AFRAME_HAMMER1_0 (windup)
        ("hammer1_1",     348, 0,  3, "retail"),      #  33: SN_AFRAME_HAMMER1_1 (backswing)
        ("hammer1_2",     348, 0,  5, "retail"),      #  34: SN_AFRAME_HAMMER1_2 (peak pull)
        ("hammer1_3",     348, 0,  7, "retail"),      #  35: SN_AFRAME_HAMMER1_3 (overhead hb1)
        ("hammer1_4",     348, 0,  8, "retail"),      #  36: SN_AFRAME_HAMMER1_4 (smash hb1)
        ("hammer1_5",     348, 0, 10, "retail"),      #  37: SN_AFRAME_HAMMER1_5 (smash hold hb1)
        ("hammer1_6",     348, 0, 12, "retail"),      #  38: SN_AFRAME_HAMMER1_6 (recover 0)
        ("hammer1_7",     348, 0, 14, "retail"),      #  39: SN_AFRAME_HAMMER1_7 (recover 1)
        ("skid_0",        307, 0,  0, "retail"),      #  40: SN_FRAME_SKID
        ("skid_1",        307, 0,  2, "retail"),      #  41: SN_FRAME_SKID1
        ("spring_up_0",   309, 0,  0, "retail"),      #  42: SN_FRAME_SPRING_UP0
        ("spring_up_1",   309, 0,  2, "retail"),      #  43: SN_FRAME_SPRING_UP1
        ("spring_flip_0", 310, 0,  0, "retail"),      #  44: SN_FRAME_SPRING_FLIP0
        ("spring_flip_1", 310, 0,  2, "retail"),      #  45
        ("spring_flip_2", 310, 0,  4, "retail"),      #  46
        ("spring_flip_3", 310, 0,  6, "retail"),      #  47
        ("spring_spin_0", 323, 0,  0, "retail"),      #  48: SN_FRAME_SPRING_SPIN0
        ("spring_spin_1", 323, 0,  1, "retail"),      #  49
        ("spring_spin_2", 323, 0,  2, "retail"),      #  50
        ("spring_spin_3", 323, 0,  3, "retail"),      #  51
        ("air_fall_0",    308, 1,  0, "retail"),      #  52: SN_FRAME_AIR_FALL0 (CHARSTATE_18)
        ("air_fall_1",    308, 1,  3, "retail"),      #  53: SN_FRAME_AIR_FALL1
        ("grind_0",       343, 0,  3, "retail"),      #  54: SN_FRAME_GRIND
        ("grind_1",       343, 0,  5, "retail"),      #  55: SN_FRAME_GRIND1
        ("balance_fwd0",  312, 0,  3, "retail"),      #  56: SN_FRAME_BALANCE_FWD0
        ("balance_fwd1",  312, 0,  5, "retail"),      #  57: SN_FRAME_BALANCE_FWD1
        ("balance_bwd0",  315, 0,  0, "retail"),      #  58: SN_FRAME_BALANCE_BWD0
        ("balance_bwd1",  315, 0,  1, "retail"),      #  59: SN_FRAME_BALANCE_BWD1
        ("push_0",        311, 0,  3, "retail"),      #  60: SN_FRAME_PUSH0
        ("push_1",        311, 0,  5, "retail"),      #  61: SN_FRAME_PUSH1
        ("hurt_0",        317, 0,  0, "retail"),      #  62: SN_FRAME_HURT0
        ("hurt_1",        317, 0,  2, "retail"),      #  63: SN_FRAME_HURT1
        ("victory_0",     320, 0, 12, "retail"),      #  64: SN_FRAME_VICTORY0
        ("victory_1",     320, 0, 14, "retail"),      #  65: SN_FRAME_VICTORY1
        ("death",         319, 0,  2, "retail"),      #  66: SN_FRAME_DEATH
        ("hang_0",        341, 0,  0, "retail"),      #  67: SN_FRAME_HANG0
        ("hang_1",        341, 0,  2, "retail"),      #  68: SN_FRAME_HANG1
        ("jump_up_0",     308, 0,  0, "retail"),      #  69: SN_AFRAME_JUMP_UP0 (CHARSTATE_85)
        ("jump_up_1",     308, 0,  1, "retail"),      #  70: SN_AFRAME_JUMP_UP1
        ("jump_up_2",     308, 0,  2, "retail"),      #  71: SN_AFRAME_JUMP_UP2
        ("jump_apex_0",   308, 2,  0, "retail"),      #  72: SN_AFRAME_JUMP_APEX0 (CHARSTATE_19)
        ("jump_apex_1",   308, 2,  2, "retail"),      #  73: SN_AFRAME_JUMP_APEX1
        ("hjump_0",       373, 0,  0, "retail"),      #  74: SN_AFRAME_HJUMP0 (CHARSTATE_86 launch)
        ("hjump_1",       373, 0,  2, "retail"),      #  75: SN_AFRAME_HJUMP1 (hammer vault)
        ("hjump_2",       373, 0,  4, "retail"),      #  76: SN_AFRAME_HJUMP2 (air spin 0)
        ("hjump_3",       373, 0,  6, "retail"),      #  77: SN_AFRAME_HJUMP3 (air spin 1)
        ("hjump_4",       373, 0,  8, "retail"),      #  78: SN_AFRAME_HJUMP4 (air spin 2)
        ("hjump_5",       373, 0, 18, "retail"),      #  79: SN_AFRAME_HJUMP5 (descent)
        ("victory_spin0", 320, 0,  0, "retail"),      #  80: SN_FRAME_VICTORY_SPIN0
        ("victory_spin1", 320, 0,  2, "retail"),      #  81
        ("victory_spin2", 320, 0,  4, "retail"),      #  82
        ("victory_spin3", 320, 0,  6, "retail"),      #  83
        ("victory_spin4", 320, 0,  8, "retail"),      #  84
        ("victory_spin5", 320, 0, 10, "retail"),      #  85: SN_FRAME_VICTORY_SPIN5
        ("hammer2_0",     353, 0,  1, "retail"),      #  86: SN_AFRAME_HAMMER2_0 (combo 2 windup)
        ("hammer2_1",     353, 0,  5, "retail"),      #  87: SN_AFRAME_HAMMER2_1 (charge)
        ("hammer2_2",     353, 0,  8, "retail"),      #  88: SN_AFRAME_HAMMER2_2 (overhead hb1)
        ("hammer2_3",     353, 0, 10, "retail"),      #  89: SN_AFRAME_HAMMER2_3 (heavy smash hb1)
        ("hammer2_4",     353, 0, 13, "retail"),      #  90: SN_AFRAME_HAMMER2_4 (smash hold hb1)
        ("hammer2_5",     353, 0, 16, "retail"),      #  91: SN_AFRAME_HAMMER2_5 (recover)
        ("gstep_0",       374, 0,  0, "retail"),      #  92: SN_AFRAME_GSTEP0 (CHARSTATE_91)
        ("gstep_1",       374, 0,  2, "retail"),      #  93: SN_AFRAME_GSTEP1
        ("gstep_2",       374, 0,  4, "retail"),      #  94: SN_AFRAME_GSTEP2
        ("step_slide_0",  375, 0,  0, "retail"),      #  95: SN_AFRAME_STEP_SLIDE0 (CHARSTATE_92)
        ("step_slide_1",  375, 0,  2, "retail"),      #  96: SN_AFRAME_STEP_SLIDE1
        ("step_slide_2",  375, 0,  4, "retail"),      #  97: SN_AFRAME_STEP_SLIDE2
        ("step_skid_0",   375, 1,  0, "retail"),      #  98: SN_AFRAME_STEP_SKID0 (CHARSTATE_93)
        ("step_skid_1",   375, 1,  2, "retail"),      #  99: SN_AFRAME_STEP_SKID1
        ("step_skid_2",   375, 1,  4, "retail"),      # 100: SN_AFRAME_STEP_SKID2
        ("air_hammer_0",  376, 0,  0, "retail"),      # 101: SN_AFRAME_AIR_HAMMER0 (CHARSTATE_89)
        ("air_hammer_1",  376, 0,  2, "retail"),      # 102: SN_AFRAME_AIR_HAMMER1 (hb1)
        ("air_hammer_2",  376, 0,  3, "retail"),      # 103: SN_AFRAME_AIR_HAMMER2 (hb1 wide)
        ("air_hammer_3",  376, 0,  4, "retail"),      # 104: SN_AFRAME_AIR_HAMMER3 (hb1 down)
        ("air_hammer_4",  376, 0,  7, "retail"),      # 105: SN_AFRAME_AIR_HAMMER4 (recover)
        ("air_swirl_0",   377, 0,  0, "retail"),      # 106: SN_AFRAME_AIR_SWIRL0 (CHARSTATE_90)
        ("air_swirl_1",   377, 0,  3, "retail"),      # 107: SN_AFRAME_AIR_SWIRL1 (swirl hb1)
        ("air_swirl_2",   377, 0,  5, "retail"),      # 108: SN_AFRAME_AIR_SWIRL2 (swirl hb1)
        ("air_swirl_3",   377, 0,  8, "retail"),      # 109: SN_AFRAME_AIR_SWIRL3 (swirl hb1)
        ("idle_1",        298, 0,  1, "retail"),      # 110: SN_AFRAME_IDLE1 (oam 1)
        ("idle_2",        298, 0,  2, "retail"),      # 111: SN_AFRAME_IDLE2 (oam 2)
        ("idle_3",        298, 0,  4, "retail"),      # 112: SN_AFRAME_IDLE3 (oam 4)
        ("idle_4",        298, 0,  6, "retail"),      # 113: SN_AFRAME_IDLE4 (oam 6)
        ("idle_blink0",   298, 0,  9, "retail"),      # 114: SN_AFRAME_IDLE_BLINK0 (oam 8)
        ("idle_blink1",   298, 0, 10, "retail"),      # 115: SN_AFRAME_IDLE_BLINK1 (oam 9)
        ("idle_tuck",     298, 0,  3, "retail"),      # 116: SN_AFRAME_IDLE_TUCK (oam 3)
        ("idle_open",     298, 0,  5, "retail"),      # 117: SN_AFRAME_IDLE_OPEN (oam 5)
        ("idle_wide",     298, 0,  7, "retail"),      # 118: SN_AFRAME_IDLE_WIDE (oam 7)
        ("idle_blink2",   298, 0, 11, "retail"),      # 119: SN_AFRAME_IDLE_BLINK2 (oam 10)
        # Retail SA1 HalfPipe wall-run animations (aid 334 v0/v1/v2 x 8 frames -> indices 120..143)
        ("hp_init_0",     334, 0,  0, "retail"),      # 120: SN_AFRAME_HP_INIT0
        ("hp_init_1",     334, 0,  1, "retail"),      # 121
        ("hp_init_2",     334, 0,  2, "retail"),      # 122
        ("hp_init_3",     334, 0,  3, "retail"),      # 123
        ("hp_init_4",     334, 0,  4, "retail"),      # 124
        ("hp_init_5",     334, 0,  5, "retail"),      # 125
        ("hp_init_6",     334, 0,  6, "retail"),      # 126
        ("hp_init_7",     334, 0,  7, "retail"),      # 127
        ("hp_towall_0",   334, 1,  0, "retail"),      # 128: SN_AFRAME_HP_TOWALL0
        ("hp_towall_1",   334, 1,  1, "retail"),      # 129
        ("hp_towall_2",   334, 1,  2, "retail"),      # 130
        ("hp_towall_3",   334, 1,  3, "retail"),      # 131
        ("hp_towall_4",   334, 1,  4, "retail"),      # 132
        ("hp_towall_5",   334, 1,  5, "retail"),      # 133
        ("hp_towall_6",   334, 1,  6, "retail"),      # 134
        ("hp_towall_7",   334, 1,  7, "retail"),      # 135
        ("hp_onwall_0",   334, 2,  0, "retail"),      # 136: SN_AFRAME_HP_ONWALL0
        ("hp_onwall_1",   334, 2,  1, "retail"),      # 137
        ("hp_onwall_2",   334, 2,  2, "retail"),      # 138
        ("hp_onwall_3",   334, 2,  3, "retail"),      # 139
        ("hp_onwall_4",   334, 2,  4, "retail"),      # 140
        ("hp_onwall_5",   334, 2,  5, "retail"),      # 141
        ("hp_onwall_6",   334, 2,  6, "retail"),      # 142
        ("hp_onwall_7",   334, 2,  7, "retail"),      # 143
    ]

    frames: List[Dict] = []
    max_cells = 0
    max_sl = 0
    for name, aid, var, fi, anchor in amy_specs:
        grid, _pal16, ox, oy = eta.decode_sonicn_oam_with_origin(app, app_code_off, chr4, aid, var, fi)
        if anchor == "wall_right":
            gh, gw = len(grid), len(grid[0])
            right_grid = [row[::-1] for row in grid]
            grid = [[right_grid[nx][gw - 1 - ny] for nx in range(gh)] for ny in range(gw)]
            ys = [y for y in range(len(grid)) for x in range(len(grid[0])) if grid[y][x] != 0]
            xs = [x for y in range(len(grid)) for x in range(len(grid[0])) if grid[y][x] != 0]
            ax = (max(xs) + 1) - 15
            ay = (min(ys) + max(ys) + 1) // 2
        else:
            ax, ay = ox, oy
        fr = extract_dual_layer_amy_grid(grid, amy_pal12, anchor_x=ax, anchor_y=ay)
        fr["name"] = name
        n_cells = len(fr["cells"])
        if n_cells > max_cells:
            max_cells = n_cells
        if fr["max_scanline"] > max_sl:
            max_sl = fr["max_scanline"]
        assert n_cells <= AMY_MAX_CELLS_BUDGET, (
            f"Amy frame '{name}' has {n_cells} cells > {AMY_MAX_CELLS_BUDGET} VRAM budget!"
        )
        assert fr["max_scanline"] <= AMY_MAX_PER_SCANLINE, (
            f"Amy frame '{name}' has {fr['max_scanline']} sprites/scanline > {AMY_MAX_PER_SCANLINE}!"
        )
        frames.append(fr)

    with zipfile.ZipFile(SA2_ZIP, "r") as zf:
        life_icon_words = extract_amy_life_icon_5tiles(zf)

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

    # Render 3x visual verification contact sheet (all 116 frames + 16x16 dual-palette life icon)
    PREV_DIR.mkdir(parents=True, exist_ok=True)
    cols = 10
    cw, ch = 64, 60
    rows = (len(frames) + 1 + cols - 1) // cols
    prev = Image.new("RGB", (cols * cw, rows * ch), (24, 36, 56))
    ppx = prev.load()
    for fi, fr in enumerate(frames):
        cx = (fi % cols) * cw + cw // 2
        cy = (fi // cols) * ch + ch // 2 + 6
        for cell in fr["cells"]:
            cp = pal_a if cell["pal"] == 0 else pal_b
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci and 0 <= bx + lx < prev.width and 0 <= by + ly < prev.height:
                        ppx[bx + lx, by + ly] = ex.k2ge_to_rgb8(cp[ci])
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
    prev.resize((prev.width * 3, prev.height * 3), Image.NEAREST).save(PREV_DIR / "amy_sprites_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "amy_gfx.h"
    c_path = GEN_DIR / "amy_gfx.c"

    h_text = f"""#ifndef AMY_GFX_H
#define AMY_GFX_H

#include "../../src/core/sn_types.h"

#define AMY_FRAME_COUNT   {len(frames)}u
#define AMY_MAX_CELLS     {max_cells}u
#define AMY_TOTAL_CELLS   {len(cell_dx)}u
#define AMY_TOTAL_WORDS   {len(tile_words)}u

extern const sn_u16 g_amy_pal_a[4];
extern const sn_u16 g_amy_pal_b[4];
extern const sn_u16 g_amy_life_icon_tiles[40];
extern const sn_u16 g_amy_frame_start[{len(frame_start)}];
extern const sn_u8  g_amy_frame_count[{len(frame_count)}];
extern const sn_s8  g_amy_cell_dx[{len(cell_dx)}];
extern const sn_s8  g_amy_cell_dy[{len(cell_dy)}];
extern const sn_u8  g_amy_cell_pal[{len(cell_pal)}];
extern const sn_u16 g_amy_tiles[{len(tile_words)}];

#endif /* AMY_GFX_H */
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
        '#include "amy_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_u16("g_amy_pal_a", list(pal_a), 4),
        ex.format_c_array_u16("g_amy_pal_b", list(pal_b), 4),
        ex.format_c_array_u16("g_amy_life_icon_tiles", life_icon_words, 8),
        ex.format_c_array_u16("g_amy_frame_start", frame_start, 16),
        ex.format_c_array_u8("g_amy_frame_count", frame_count, 16),
        fmt_s8_list("g_amy_cell_dx", cell_dx, 16),
        fmt_s8_list("g_amy_cell_dy", cell_dy, 16),
        ex.format_c_array_u8("g_amy_cell_pal", cell_pal, 16),
        ex.format_c_array_u16("g_amy_tiles", tile_words, 8),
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
        f"chip1:f_const2 frames={len(frames)} max_cells={max_cells}/{AMY_MAX_CELLS_BUDGET} max_scanline={max_sl}/{AMY_MAX_PER_SCANLINE} total={total_b} B",
        f"pal_a=({','.join(f'0x{c:04X}' for c in pal_a)}) pal_b=({','.join(f'0x{c:04X}' for c in pal_b)})",
    ]
    provenance.stamp(h_path, sources, generator="tools/extract_amy_assets.py", notes=notes)
    provenance.stamp(c_path, sources, generator="tools/extract_amy_assets.py", notes=notes)
    print(
        f"[amy] {len(frames)} dual-layer frames (peak {max_cells}/{AMY_MAX_CELLS_BUDGET} cells, "
        f"max {max_sl}/{AMY_MAX_PER_SCANLINE}/scanline, {len(cell_dx)} total cells) "
        f"+ 5-tile life icon -> {total_b} B [chip1:f_const2]"
    )
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("amy_gfx",))
    except Exception as exc:
        print(f"[amy] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
