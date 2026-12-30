#!/usr/bin/env python3
"""
sprite_studio.py - Full NGPC Sprite Export / Edit / Validate / Repack Studio.

Exports every NGPC sprite from the generated C tables as normal assembled
transparent RGBA PNGs under assets/sprites/, validates K2GE 2bpp palette and
VRAM/OAM hardware limits, and repacks edited PNGs back into the build via a
persistent local override layer (assets/sprites/overrides.json) so re-running
extract_nghz_assets.py, extract_boss_xtra_bg.py, or extract_sa1_menus.py never
wipes out your pixel touch-ups.

Covers all NGPC sprite, portrait, title, and ending art groups:
  - sonic/            75 dual-layer Sonic frames (nghz_act1_gfx.{h,c})
  - super_sonic/      11 dual-layer Super Sonic frames (nghz_act1_gfx.{h,c})
  - knuckles/         103 dual-layer Knuckles frames (knuckles_gfx.{h,c})
  - hud/              hud_life_sonic.png, hud_life_knuckles.png, ring_0..3.png
  - common/           shared OBJ_SPR_* objects, items, shields, VFX (nghz_act1_entities.{h,c})
  - zones/z1_nghz..   zone-specific OBJ_SPR_* badniks, props, bosses
  - zones/z7_xzone_moon/boss_xtra_scr1_body.png (Moon Zone Giant Super Egg Robo SCR1)
  - menus/            4 char portraits, mini emerald, 9 zone banners (sa1_menu_gfx.{h,c})
  - title/            title_screen.png (160x152 SCR1 title screen, title_screen_gfx.{h,c})
  - endings/          sky_bg, clouds_bg, few_days_later, 21 OAM sprites, 3 dual-plane arts (sa1_ending_gfx.{h,c})

Usage:
  python tools/sprite_studio.py --export [--only PATTERN]
  python tools/sprite_studio.py --check  [--only PATTERN] [--strict-roundtrip]
  python tools/sprite_studio.py --import [--only PATTERN] [--all] [--quantize]
  python tools/sprite_studio.py --list   [--only PATTERN]
"""

from __future__ import annotations

import argparse
import fnmatch
import hashlib
import json
import pathlib
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
SPRITES_DIR = REPO_ROOT / "assets" / "sprites"
MANIFEST_PATH = SPRITES_DIR / "manifest.json"
OVERRIDES_PATH = SPRITES_DIR / "overrides.json"

NGHZ_GFX_H = GEN_DIR / "nghz_act1_gfx.h"
NGHZ_GFX_C = GEN_DIR / "nghz_act1_gfx.c"
NGHZ_ENT_H = GEN_DIR / "nghz_act1_entities.h"
NGHZ_ENT_C = GEN_DIR / "nghz_act1_entities.c"
BOSS_XTRA_H = GEN_DIR / "boss_xtra_scr1.h"
BOSS_XTRA_C = GEN_DIR / "boss_xtra_scr1.c"
CPZ1_GFX_C = GEN_DIR / "cpz_act1_gfx.c"
CPZ2_GFX_H = GEN_DIR / "cpz_act2_gfx.h"
CPZ2_GFX_C = GEN_DIR / "cpz_act2_gfx.c"
SA1_MENU_H = GEN_DIR / "sa1_menu_gfx.h"
SA1_MENU_C = GEN_DIR / "sa1_menu_gfx.c"
KNUX_GFX_H = GEN_DIR / "knuckles_gfx.h"
KNUX_GFX_C = GEN_DIR / "knuckles_gfx.c"
TAILS_GFX_H = GEN_DIR / "tails_gfx.h"
TAILS_GFX_C = GEN_DIR / "tails_gfx.c"
AMY_GFX_H = GEN_DIR / "amy_gfx.h"
AMY_GFX_C = GEN_DIR / "amy_gfx.c"
TITLE_GFX_H = GEN_DIR / "title_screen_gfx.h"
TITLE_GFX_C = GEN_DIR / "title_screen_gfx.c"
ENDING_GFX_H = GEN_DIR / "sa1_ending_gfx.h"
ENDING_GFX_C = GEN_DIR / "sa1_ending_gfx.c"
SPR_RENDER_C = REPO_ROOT / "src" / "ngpc" / "spr_render.c"
SN_PLAYER_H = REPO_ROOT / "src" / "core" / "sn_player.h"

SONIC_MAX_CELLS = 31
SONIC_MAX_PER_SCANLINE = 16
BOSS_XTRA_MAX_TILES = 255
BOSS3_PIPE_MAX_TILES = 55
BANNER_MAX_TILES = 256
TITLE_MAX_TILES = 320
END_SKY_MAX_TILES = 64
END_CLOUDS_MAX_TILES = 96
END_SPR_MAX_TOTAL_TILES = 182
END_ART_MAX_TILES = 438
BANNER_NAMES = ("nghz", "sbz", "cpz", "imz", "aiz", "erz", "caz", "xzone", "moon")
CHAR_NAMES = ("sonic", "tails", "knuckles", "amy")
END_ART_KEYS = ("a0", "a1", "b")

KNUX_FRAME_NAMES: Tuple[str, ...] = (
    "000_idle_0",
    "001_walk_0", "002_walk_1", "003_walk_2", "004_walk_3",
    "005_walk_4", "006_walk_5", "007_walk_6", "008_walk_7",
    "009_run_0", "010_run_1", "011_run_2", "012_run_3",
    "013_spin_0", "014_spin_1", "015_spin_2", "016_spin_3",
    "017_wall_run_0", "018_wall_run_1", "019_wall_run_2", "020_wall_run_3",
    "021_peelout_0", "022_peelout_1", "023_peelout_2", "024_peelout_3",
    "025_idle_excl", "026_idle_tap0", "027_idle_tap1",
    "028_crouch", "029_lookup",
    "030_spindash_0", "031_spindash_1",
    "032_punch1_0", "033_punch1_1", "034_punch1_2",
    "035_punch2_0", "036_punch2_1", "037_punch2_2",
    "038_uppercut_0", "039_uppercut_1",
    "040_skid_0", "041_skid_1",
    "042_spring_up_0", "043_spring_up_1",
    "044_spring_flip_0", "045_spring_flip_1", "046_spring_flip_2", "047_spring_flip_3",
    "048_spring_spin_0", "049_spring_spin_1", "050_spring_spin_2", "051_spring_spin_3",
    "052_air_fall_0", "053_air_fall_1",
    "054_grind_0", "055_grind_1",
    "056_balance_fwd0", "057_balance_fwd1",
    "058_balance_bwd0", "059_balance_bwd1",
    "060_push_0", "061_push_1",
    "062_hurt_0", "063_hurt_1",
    "064_victory_0", "065_victory_1",
    "066_death",
    "067_hang_0", "068_hang_1",
    "069_glide_0", "070_glide_1",
    "071_glide_turn_0", "072_glide_turn_1", "073_glide_turn_2", "074_glide_turn_3",
    "075_glide_slide_0", "076_glide_slide_1",
    "077_glide_drop_0", "078_glide_drop_1", "079_glide_land",
    "080_victory_spin0", "081_victory_spin1", "082_victory_spin2",
    "083_victory_spin3", "084_victory_spin4", "085_victory_spin5",
    "086_wall_grab",
    "087_climb_0", "088_climb_1", "089_climb_2", "090_climb_3",
    "091_ledge_0", "092_ledge_1",
    "093_swim_0", "094_swim_1",
    "095_float_0", "096_float_1",
    "097_idle_1", "098_idle_2", "099_idle_3", "100_idle_4",
    "101_uppercut_2", "102_uppercut_3",
    "103_hp_init_0", "104_hp_init_1", "105_hp_init_2", "106_hp_init_3",
    "107_hp_init_4", "108_hp_init_5", "109_hp_init_6", "110_hp_init_7",
    "111_hp_towall_0", "112_hp_towall_1", "113_hp_towall_2", "114_hp_towall_3",
    "115_hp_towall_4", "116_hp_towall_5", "117_hp_towall_6", "118_hp_towall_7",
    "119_hp_onwall_0", "120_hp_onwall_1", "121_hp_onwall_2", "122_hp_onwall_3",
    "123_hp_onwall_4", "124_hp_onwall_5", "125_hp_onwall_6", "126_hp_onwall_7",
)

TAILS_FRAME_NAMES: Tuple[str, ...] = (
    "000_idle_0",
    "001_walk_0", "002_walk_1", "003_walk_2", "004_walk_3",
    "005_walk_4", "006_walk_5", "007_walk_6", "008_walk_7",
    "009_run_0", "010_run_1", "011_run_2", "012_run_3",
    "013_spin_0", "014_spin_1", "015_spin_2", "016_spin_3",
    "017_wall_run_0", "018_wall_run_1", "019_wall_run_2", "020_wall_run_3",
    "021_peelout_0", "022_peelout_1", "023_peelout_2", "024_peelout_3",
    "025_idle_excl", "026_idle_tap0", "027_idle_tap1",
    "028_crouch", "029_lookup",
    "030_spindash_0", "031_spindash_1",
    "032_swipe_0", "033_swipe_1", "034_swipe_2", "035_swipe_3",
    "036_swipe_4", "037_swipe_5", "038_swipe_6", "039_swipe_7",
    "040_skid_0", "041_skid_1",
    "042_spring_up_0", "043_spring_up_1",
    "044_spring_flip_0", "045_spring_flip_1", "046_spring_flip_2", "047_spring_flip_3",
    "048_spring_spin_0", "049_spring_spin_1", "050_spring_spin_2", "051_spring_spin_3",
    "052_air_fall_0", "053_air_fall_1",
    "054_grind_0", "055_grind_1",
    "056_balance_fwd0", "057_balance_fwd1",
    "058_balance_bwd0", "059_balance_bwd1",
    "060_push_0", "061_push_1",
    "062_hurt_0", "063_hurt_1",
    "064_victory_0", "065_victory_1",
    "066_death",
    "067_hang_0", "068_hang_1",
    "069_fly_0", "070_fly_1", "071_fly_2", "072_fly_3",
    "073_fly_turn_0", "074_fly_turn_1",
    "075_fly_tired_0", "076_fly_tired_1", "077_fly_tired_2", "078_fly_tired_3",
    "079_swipe_8",
    "080_victory_spin0", "081_victory_spin1", "082_victory_spin2",
    "083_victory_spin3", "084_victory_spin4", "085_victory_spin5",
    "086_swim_0", "087_swim_1", "088_swim_2", "089_swim_3",
    "090_swim_turn_0", "091_swim_turn_1",
    "092_swim_tired_0", "093_swim_tired_1", "094_swim_tired_2", "095_swim_tired_3",
    "096_idle_1", "097_idle_2", "098_idle_3", "099_idle_4",
    "100_idle_5", "101_idle_6", "102_idle_7",
    "103_idle_blink0", "104_idle_blink1",
    "105_hp_init_0", "106_hp_init_1", "107_hp_init_2", "108_hp_init_3",
    "109_hp_init_4", "110_hp_init_5", "111_hp_init_6", "112_hp_init_7",
    "113_hp_towall_0", "114_hp_towall_1", "115_hp_towall_2", "116_hp_towall_3",
    "117_hp_towall_4", "118_hp_towall_5", "119_hp_towall_6", "120_hp_towall_7",
    "121_hp_onwall_0", "122_hp_onwall_1", "123_hp_onwall_2", "124_hp_onwall_3",
    "125_hp_onwall_4", "126_hp_onwall_5", "127_hp_onwall_6", "128_hp_onwall_7",
)

AMY_FRAME_NAMES: Tuple[str, ...] = (
    "000_idle_0",
    "001_walk_0", "002_walk_1", "003_walk_2", "004_walk_3",
    "005_walk_4", "006_walk_5", "007_walk_6", "008_walk_7",
    "009_run_0", "010_run_1", "011_run_2", "012_run_3",
    "013_spin_0", "014_spin_1", "015_spin_2", "016_spin_3",
    "017_wall_run_0", "018_wall_run_1", "019_wall_run_2", "020_wall_run_3",
    "021_peelout_0", "022_peelout_1", "023_peelout_2", "024_peelout_3",
    "025_idle_excl", "026_idle_tap0", "027_idle_tap1",
    "028_crouch", "029_lookup",
    "030_spindash_0", "031_spindash_1",
    "032_hammer1_0", "033_hammer1_1", "034_hammer1_2", "035_hammer1_3",
    "036_hammer1_4", "037_hammer1_5", "038_hammer1_6", "039_hammer1_7",
    "040_skid_0", "041_skid_1",
    "042_spring_up_0", "043_spring_up_1",
    "044_spring_flip_0", "045_spring_flip_1", "046_spring_flip_2", "047_spring_flip_3",
    "048_spring_spin_0", "049_spring_spin_1", "050_spring_spin_2", "051_spring_spin_3",
    "052_air_fall_0", "053_air_fall_1",
    "054_grind_0", "055_grind_1",
    "056_balance_fwd0", "057_balance_fwd1",
    "058_balance_bwd0", "059_balance_bwd1",
    "060_push_0", "061_push_1",
    "062_hurt_0", "063_hurt_1",
    "064_victory_0", "065_victory_1",
    "066_death",
    "067_hang_0", "068_hang_1",
    "069_jump_up_0", "070_jump_up_1", "071_jump_up_2",
    "072_jump_apex_0", "073_jump_apex_1",
    "074_hjump_0", "075_hjump_1", "076_hjump_2", "077_hjump_3", "078_hjump_4", "079_hjump_5",
    "080_victory_spin0", "081_victory_spin1", "082_victory_spin2",
    "083_victory_spin3", "084_victory_spin4", "085_victory_spin5",
    "086_hammer2_0", "087_hammer2_1", "088_hammer2_2", "089_hammer2_3", "090_hammer2_4", "091_hammer2_5",
    "092_gstep_0", "093_gstep_1", "094_gstep_2",
    "095_step_slide_0", "096_step_slide_1", "097_step_slide_2",
    "098_step_skid_0", "099_step_skid_1", "100_step_skid_2",
    "101_air_hammer_0", "102_air_hammer_1", "103_air_hammer_2", "104_air_hammer_3", "105_air_hammer_4",
    "106_air_swirl_0", "107_air_swirl_1", "108_air_swirl_2", "109_air_swirl_3",
    "110_idle_1", "111_idle_2", "112_idle_3", "113_idle_4",
    "114_idle_blink0", "115_idle_blink1",
    "116_idle_tuck", "117_idle_open", "118_idle_wide", "119_idle_blink2",
    "120_hp_init_0", "121_hp_init_1", "122_hp_init_2", "123_hp_init_3",
    "124_hp_init_4", "125_hp_init_5", "126_hp_init_6", "127_hp_init_7",
    "128_hp_towall_0", "129_hp_towall_1", "130_hp_towall_2", "131_hp_towall_3",
    "132_hp_towall_4", "133_hp_towall_5", "134_hp_towall_6", "135_hp_towall_7",
    "136_hp_onwall_0", "137_hp_onwall_1", "138_hp_onwall_2", "139_hp_onwall_3",
    "140_hp_onwall_4", "141_hp_onwall_5", "142_hp_onwall_6", "143_hp_onwall_7",
)

# Generic playable character gfx registry (Knuckles, Tails, Amy)
CHAR_GFX_REGISTRY: Dict[str, Dict[str, Any]] = {
    "knuckles": {
        "h_path": KNUX_GFX_H,
        "c_path": KNUX_GFX_C,
        "prefix": "g_knux",
        "macro_prefix": "KNUX",
        "frame_names": KNUX_FRAME_NAMES,
        "pal_a_key": "knux_a",
        "pal_b_key": "knux_b",
        "life_icon_array": "g_knux_life_icon_tiles",
        "source_c": "build/gen_assets/knuckles_gfx.c",
    },
    "tails": {
        "h_path": TAILS_GFX_H,
        "c_path": TAILS_GFX_C,
        "prefix": "g_tails",
        "macro_prefix": "TAILS",
        "frame_names": TAILS_FRAME_NAMES,
        "pal_a_key": "tails_a",
        "pal_b_key": "tails_b",
        "life_icon_array": "g_tails_life_icon_tiles",
        "source_c": "build/gen_assets/tails_gfx.c",
    },
    "amy": {
        "h_path": AMY_GFX_H,
        "c_path": AMY_GFX_C,
        "prefix": "g_amy",
        "macro_prefix": "AMY",
        "frame_names": AMY_FRAME_NAMES,
        "pal_a_key": "amy_a",
        "pal_b_key": "amy_b",
        "life_icon_array": "g_amy_life_icon_tiles",
        "source_c": "build/gen_assets/amy_gfx.c",
    },
}

# Allowed palette slots for each END_SPR_* sprite (matches tools/extract_sa1_endings.py)
END_SPR_ALLOWED_PALS: Dict[str, Tuple[int, ...]] = {
    "TORNADO_0": (0, 1, 2),
    "TORNADO_1": (0, 1, 2),
    "PILOT_SONIC": (3, 4),
    "PILOT_TAILS": (5, 6),
    "SPARKLE_0": (11,),
    "SPARKLE_1": (11,),
    "SPARKLE_2": (11,),
    "SPARKLE_3": (11,),
    "CLOUD_XS": (12,),
    "SONIC_FALL0": (3, 4),
    "SONIC_FALL1": (3, 4),
    "SONIC_WING": (3, 4),
    "TAILS_FALL0": (5, 6),
    "TAILS_FALL1": (5, 6),
    "TAILS_WING": (5, 6),
    "KNUX_FALL0": (7, 8),
    "KNUX_FALL1": (7, 8),
    "KNUX_WING": (7, 8),
    "AMY_FALL0": (9, 10),
    "AMY_FALL1": (9, 10),
    "AMY_WING": (9, 10),
}

# 5-tile compact canonical SA1 Sonic life icon in src/ngpc/spr_render.c:
# (pal_idx, x_offset, y_offset, comment)
LIFE_ICON_LAYOUT: Tuple[Tuple[int, int, int, str], ...] = (
    (0, 0, 0, "0 (tile 459, PAL 0, top-left): quills + crown"),
    (0, 8, 0, "1 (tile 460, PAL 0, top-right): ears + brow + upper white eye"),
    (0, 0, 8, "2 (tile 461, PAL 0, bottom-left): lower quills + cheek outline"),
    (0, 8, 8, "3 (tile 462, PAL 0, bottom-right): white eye + dark pupil + nose"),
    (1, 6, 8, "4 (tile 463, PAL 1, x=+6 y=+8 overlay): combined peach cheek + muzzle + brown chin shade"),
)

# Standard 69 Sonic + 11 Super Sonic frame filenames
SONIC_FRAME_NAMES: Tuple[str, ...] = (
    "00_idle",
    "01_walk0", "02_walk1", "03_walk2", "04_walk3",
    "05_walk4", "06_walk5", "07_walk6", "08_walk7",
    "09_run0", "10_run1", "11_run2", "12_run3",
    "13_spin0", "14_spin1", "15_spin2", "16_spin3",
    "17_wall_run0", "18_wall_run1", "19_wall_run2", "20_wall_run3",
    "21_peelout0", "22_peelout1", "23_peelout2", "24_peelout3",
    "25_idle_excl", "26_idle_tap0", "27_idle_tap1",
    "28_crouch", "29_lookup",
    "30_spindash0", "31_spindash1",
    "32_somersault0", "33_somersault1",
    "34_slide0", "35_slide1",
    "36_airdash0", "37_airdash1",
    "38_instashield0", "39_instashield1",
    "40_skid0", "41_skid1",
    "42_spring_up0", "43_spring_up1",
    "44_spring_flip0", "45_spring_flip1", "46_spring_flip2", "47_spring_flip3",
    "48_spring_spin0", "49_spring_spin1", "50_spring_spin2", "51_spring_spin3",
    "52_air_fall0", "53_air_fall1",
    "54_grind0", "55_grind1",
    "56_balance_fwd0", "57_balance_fwd1",
    "58_balance_bwd0", "59_balance_bwd1",
    "60_push0", "61_push1",
    "62_hurt0", "63_hurt1",
    "64_victory0", "65_victory1",
    "66_death",
    "67_hang0", "68_hang1",
    "69_super_fly0", "70_super_fly1", "71_super_fly2", "72_super_fly3",
    "73_super_fast0", "74_super_fast1", "75_super_fast2", "76_super_fast3",
    "77_super_hurt",
    "78_super_trans0", "79_super_trans1",
    "80_victory_spin0", "81_victory_spin1", "82_victory_spin2",
    "83_victory_spin3", "84_victory_spin4", "85_victory_spin5",
    "86_idle1", "87_idle2", "88_idle3", "89_idle4",
    "90_idle5", "91_idle6", "92_idle7",
    "93_idle8", "94_idle9",
    "95_idle10", "96_idle11", "97_idle12",
    "98_hp_init_0", "99_hp_init_1", "100_hp_init_2", "101_hp_init_3",
    "102_hp_init_4", "103_hp_init_5", "104_hp_init_6", "105_hp_init_7",
    "106_hp_towall_0", "107_hp_towall_1", "108_hp_towall_2", "109_hp_towall_3",
    "110_hp_towall_4", "111_hp_towall_5", "112_hp_towall_6", "113_hp_towall_7",
    "114_hp_onwall_0", "115_hp_onwall_1", "116_hp_onwall_2", "117_hp_onwall_3",
    "118_hp_onwall_4", "119_hp_onwall_5", "120_hp_onwall_6", "121_hp_onwall_7",
)

Z1_ONLY_OBJS = frozenset({
    "KIKI", "KIKI_1", "BUZZER", "BUZZER_1", "GAMIGAMI", "GAMIGAMI_1",
    "RHINOTANK", "RHINOTANK_1", "KEROKERO", "KEROKERO_1",
    "BOSS_BODY", "BOSS_EGGMAN", "BOSS_HAMMER", "BOSS_SEG",
})


def k2ge_to_rgb8(c: int) -> Tuple[int, int, int]:
    r = (c & 0xF) * 17
    g = ((c >> 4) & 0xF) * 17
    b = ((c >> 8) & 0xF) * 17
    return (r, g, b)


def encode_tile_words(idx64: Sequence[int]) -> List[int]:
    words: List[int] = []
    for r in range(8):
        w = 0
        for c in range(8):
            w |= (idx64[r * 8 + c] & 3) << (14 - c * 2)
        words.append(w)
    return words


def decode_tile_words(words: Sequence[int]) -> List[int]:
    out: List[int] = []
    for r in range(8):
        w = words[r]
        for c in range(8):
            out.append((w >> (14 - c * 2)) & 3)
    return out


def flip_idx64(idx64: Sequence[int], hf: int, vf: int) -> Tuple[int, ...]:
    out = [0] * 64
    for r in range(8):
        sr = (7 - r) if vf else r
        for c in range(8):
            sc = (7 - c) if hf else c
            out[r * 8 + c] = idx64[sr * 8 + sc]
    return tuple(out)


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr + dg * dg + db * db


def sha256_ints(vals: Sequence[int]) -> str:
    h = hashlib.sha256()
    h.update(",".join(str(v) for v in vals).encode("ascii"))
    return h.hexdigest()


# ---------------------------------------------------------------------------
# C / H Array Parsing and Formatting Helpers
# ---------------------------------------------------------------------------

def parse_c_int_array(text: str, name: str) -> List[int]:
    m = re.search(rf"\b{re.escape(name)}\s*\[[^\]]*\]\s*=\s*\{{([^}}]+)\}}", text, re.S)
    if not m:
        raise RuntimeError(f"Could not find array '{name}'")
    return [int(tok.strip().rstrip("uUlL"), 0) for tok in m.group(1).split(",") if tok.strip()]


def replace_c_array(text: str, ctype: str, name: str, values: Sequence[int], fmt: str, per_line: int) -> str:
    pat = re.compile(
        rf"(const\s+{re.escape(ctype)}\s+{re.escape(name)}\s*\[)([^\]]*)(\]\s*=\s*\{{)(.*?)(\}};)",
        re.S,
    )
    m = pat.search(text)
    if not m:
        raise RuntimeError(f"Could not find definition of '{ctype} {name}[...]'")
    suffix = "u" if m.group(2).strip().endswith("u") else ""
    lines = []
    for i in range(0, len(values), per_line):
        chunk = values[i : i + per_line]
        if fmt == "hex16":
            s = ", ".join(f"0x{v & 0xFFFF:04X}u" for v in chunk)
        elif fmt == "u8":
            s = ", ".join(f"{v}u" for v in chunk)
        elif fmt == "u16":
            s = ", ".join(f"{v}u" for v in chunk)
        elif fmt == "s8":
            s = ", ".join(f"{v}" for v in chunk)
        else:
            raise ValueError(fmt)
        lines.append("    " + s + ",")
    body = "\n" + "\n".join(lines) + "\n"
    repl = f"{m.group(1)}{len(values)}{suffix}{m.group(3)}{body}{m.group(5)}"
    return text[: m.start()] + repl + text[m.end() :]


def replace_h_extern_len(text: str, ctype: str, name: str, new_len: int) -> str:
    pat = re.compile(
        rf"(extern\s+const\s+{re.escape(ctype)}\s+{re.escape(name)}\s*\[)([^\]]*)(\];)"
    )
    m = pat.search(text)
    if not m:
        raise RuntimeError(f"Could not find extern declaration for '{ctype} {name}[...]'")
    suffix = "u" if m.group(2).strip().endswith("u") else ""
    return text[: m.start()] + f"{m.group(1)}{new_len}{suffix}{m.group(3)}" + text[m.end() :]


def replace_h_define(text: str, macro: str, new_val: int, is_unsigned: bool = True) -> str:
    pat = re.compile(rf"(#define\s+{re.escape(macro)}\s+)(\d+u?)")
    m = pat.search(text)
    if not m:
        raise RuntimeError(f"Could not find #define {macro}")
    suf = "u" if is_unsigned else ""
    return text[: m.start()] + f"{m.group(1)}{new_val}{suf}" + text[m.end() :]


def parse_h_define(text: str, macro: str) -> int:
    m = re.search(rf"#define\s+{re.escape(macro)}\s+(0x[0-9A-Fa-f]+|\d+)[uUlL]*", text)
    if not m:
        raise RuntimeError(f"Could not find #define {macro}")
    return int(m.group(1), 0)


def parse_end_spr_names(end_h_text: str) -> Dict[int, str]:
    out: Dict[int, str] = {}
    for m in re.finditer(r"#define\s+END_SPR_(\w+)\s+(\d+)u", end_h_text):
        name = m.group(1)
        if name in ("COUNT", "TOTAL_TILES", "PAL_WORDS"):
            continue
        out[int(m.group(2))] = name
    return out


def parse_obj_spr_names(ent_h_text: str) -> Dict[int, str]:
    out: Dict[int, str] = {}
    for m in re.finditer(r"#define\s+OBJ_SPR_(\w+)\s+(\d+)u", ent_h_text):
        out[int(m.group(2))] = m.group(1)
    return out


def classify_obj_sprite(sid: int, short_name: str) -> Tuple[str, str]:
    """Return (relative folder under assets/sprites, palette table key)."""
    if short_name in Z1_ONLY_OBJS:
        return ("zones/z1_nghz", "nghz")
    if short_name.startswith("SBZ_") or short_name.startswith("BOSS2_"):
        return ("zones/z2_sbz", "sbz")
    if short_name.startswith("CPZ_") or short_name.startswith("BOSS3_"):
        return ("zones/z3_cpz", "cpz")
    if short_name.startswith("IMZ_") or short_name.startswith("BOSS4_"):
        return ("zones/z4_imz", "imz")
    if short_name.startswith("AIZ_") or short_name.startswith("BOSS5_"):
        return ("zones/z5_aiz", "aiz")
    if short_name.startswith("Z6_") or short_name.startswith("BOSS6_"):
        return ("zones/z6_erz_caz", "z6")
    if short_name.startswith("XTRA_") or short_name.startswith("SUPER_"):
        return ("zones/z7_xzone_moon", "moon")
    if short_name.startswith("Z7_") or short_name.startswith("BOSSX"):
        return ("zones/z7_xzone_moon", "z7")
    if short_name == "CHAOS_EMERALD":
        return ("common", "emerald_preview")
    if short_name == "ITEMBOX_1UP_TAILS":
        return ("common", "itembox_1up_tails_preview")
    if short_name == "ITEMBOX_1UP_KNUX":
        return ("common", "itembox_1up_knux_preview")
    if short_name == "ITEMBOX_1UP_AMY":
        return ("common", "itembox_1up_amy_preview")
    return ("common", "nghz")


# ---------------------------------------------------------------------------
# Palette Loading from Current Generated C Tables
# ---------------------------------------------------------------------------

def load_all_palettes() -> Dict[str, Any]:
    gfx_c = NGHZ_GFX_C.read_text(encoding="utf-8")
    menu_c = SA1_MENU_C.read_text(encoding="utf-8")
    xtra_c = BOSS_XTRA_C.read_text(encoding="utf-8")
    cpz1_c = CPZ1_GFX_C.read_text(encoding="utf-8")
    knux_c = KNUX_GFX_C.read_text(encoding="utf-8")
    tails_c = TAILS_GFX_C.read_text(encoding="utf-8")
    amy_c = AMY_GFX_C.read_text(encoding="utf-8")
    title_h = TITLE_GFX_H.read_text(encoding="utf-8")
    title_c = TITLE_GFX_C.read_text(encoding="utf-8")
    end_h = ENDING_GFX_H.read_text(encoding="utf-8")
    end_c = ENDING_GFX_C.read_text(encoding="utf-8")

    def split16(flat: List[int]) -> List[Tuple[int, int, int, int]]:
        return [(flat[i], flat[i + 1], flat[i + 2], flat[i + 3]) for i in range(0, len(flat), 4)]

    pals: Dict[str, Any] = {
        "nghz": split16(parse_c_int_array(gfx_c, "g_nghz1_spr_pals")),
        "sbz": split16(parse_c_int_array(gfx_c, "g_sbz_spr_pals")),
        "cpz": split16(parse_c_int_array(gfx_c, "g_cpz_spr_pals")),
        "imz": split16(parse_c_int_array(gfx_c, "g_imz_spr_pals")),
        "aiz": split16(parse_c_int_array(gfx_c, "g_aiz_spr_pals")),
        "z6": split16(parse_c_int_array(gfx_c, "g_z6_spr_pals")),
        "z7": split16(parse_c_int_array(gfx_c, "g_z7_spr_pals")),
        "moon": split16(parse_c_int_array(gfx_c, "g_moon_spr_pals")),
        "super_a": tuple(parse_c_int_array(gfx_c, "g_supersonic_pal_a")),
        "super_b": tuple(parse_c_int_array(gfx_c, "g_supersonic_pal_b")),
        "knux_a": tuple(parse_c_int_array(knux_c, "g_knux_pal_a")),
        "knux_b": tuple(parse_c_int_array(knux_c, "g_knux_pal_b")),
        "tails_a": tuple(parse_c_int_array(tails_c, "g_tails_pal_a")),
        "tails_b": tuple(parse_c_int_array(tails_c, "g_tails_pal_b")),
        "amy_a": tuple(parse_c_int_array(amy_c, "g_amy_pal_a")),
        "amy_b": tuple(parse_c_int_array(amy_c, "g_amy_pal_b")),
        "menu_chars": split16(parse_c_int_array(menu_c, "g_sa1_menu_char_pals")),
        "menu_emeralds": split16(parse_c_int_array(menu_c, "g_sa1_menu_emerald_pals")),
        "emerald_spr": split16(parse_c_int_array(menu_c, "g_sa1_emerald_spr_pals")),
        "menu_banner": tuple(parse_c_int_array(menu_c, "g_sa1_menu_banner_pal")),
        "boss_xtra_scr1": split16(parse_c_int_array(xtra_c, "g_boss_xtra_scr1_pals")),
        "cpz_scr1": split16(parse_c_int_array(cpz1_c, "g_cpz_scr1_pals")),
        "title_scr1": split16(parse_c_int_array(title_c, "g_title_gfx_pals")),
        "title_bg": parse_h_define(title_h, "TITLE_GFX_BACKDROP_COLOR"),
        "end_sky": split16(parse_c_int_array(end_c, "g_end_sky_pals")),
        "end_clouds": tuple(parse_c_int_array(end_c, "g_end_clouds_pal")),
        "end_few_days": tuple(parse_c_int_array(end_c, "g_end_few_days_pal")),
        "end_spr": split16(parse_c_int_array(end_c, "g_end_spr_pals")),
    }
    for ak in END_ART_KEYS:
        pals[f"end_art_{ak}_s1"] = split16(parse_c_int_array(end_c, f"g_end_art_{ak}_s1_pals"))
        pals[f"end_art_{ak}_s2"] = split16(parse_c_int_array(end_c, f"g_end_art_{ak}_s2_pals"))
        pals[f"end_art_{ak}_bg"] = parse_h_define(end_h, f"END_ART_{ak.upper()}_BG")

    # For Chaos Emerald preview, map PAL 11 to vivid emerald green (bit 3) so it edits intuitively
    em_preview = list(pals["nghz"])
    em_preview[11] = pals["emerald_spr"][3]
    pals["emerald_preview"] = em_preview

    # For character-specific 1-UP monitor previews, load that character's PAL 0/1 with shared PAL 5 shell
    for cname, pkey in (
        ("tails", "itembox_1up_tails_preview"),
        ("knux", "itembox_1up_knux_preview"),
        ("amy", "itembox_1up_amy_preview"),
    ):
        cprev = list(pals["nghz"])
        cprev[0] = pals[f"{cname}_a"]
        cprev[1] = pals[f"{cname}_b"]
        pals[pkey] = cprev
    return pals


# ---------------------------------------------------------------------------
# Life Icon (5-tile layout in build/gen_assets/nghz_act1_gfx.c)
# ---------------------------------------------------------------------------


def parse_life_icon_tiles(gfx_c_text: str) -> List[List[int]]:
    flat = parse_c_int_array(gfx_c_text, "g_sonic_life_icon_tiles")
    if len(flat) != 40:
        raise RuntimeError(f"Expected 40 words in g_sonic_life_icon_tiles, found {len(flat)}")
    return [flat[i * 8 : (i + 1) * 8] for i in range(5)]


def render_life_icon_rgba(tiles: List[List[int]], pal0: Tuple[int, ...], pal1: Tuple[int, ...]) -> Image.Image:
    im = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    px = im.load()
    rgbs = [
        [None] + [k2ge_to_rgb8(c) for c in pal0[1:]],
        [None] + [k2ge_to_rgb8(c) for c in pal1[1:]],
    ]
    # Draw lower-priority index (overlay 4) first, then PAL 0 quadrants 3..0 (K2GE lower OAM in front)
    for tidx in range(4, -1, -1):
        pal_i, ox, oy, _ = LIFE_ICON_LAYOUT[tidx]
        lut = rgbs[pal_i]
        for r in range(8):
            w = tiles[tidx][r]
            for c in range(8):
                ci = (w >> (14 - c * 2)) & 3
                if ci != 0:
                    gx, gy = ox + c, oy + r
                    if 0 <= gx < 16 and 0 <= gy < 16:
                        rgb = lut[ci]
                        px[gx, gy] = (rgb[0], rgb[1], rgb[2], 255)
    return im


def encode_life_icon_rgba(
    im: Image.Image,
    pal0: Tuple[int, ...],
    pal1: Tuple[int, ...],
    quantize: bool,
    path_label: str,
) -> List[List[int]]:
    im = im.convert("RGBA")
    if im.size != (16, 16):
        raise ValueError(f"{path_label}: expected 16x16, got {im.size[0]}x{im.size[1]}")
    exact_map: Dict[Tuple[int, int, int], Tuple[int, int]] = {}
    all_colors: List[Tuple[Tuple[int, int, int], int, int]] = []
    for pi, p in ((0, pal0), (1, pal1)):
        for ci in (1, 2, 3):
            rgb = k2ge_to_rgb8(p[ci])
            exact_map.setdefault(rgb, (pi, ci))
            all_colors.append((rgb, pi, ci))

    planes = [[[0] * 16 for _ in range(16)], [[0] * 16 for _ in range(16)]]
    px = im.load()
    for y in range(16):
        for x in range(16):
            r, g, b, a = px[x, y]
            if a < 128:
                continue
            hit = exact_map.get((r, g, b))
            if hit is None:
                if not quantize:
                    raise ValueError(
                        f"{path_label}: invalid color ({r},{g},{b}) at ({x},{y}); "
                        f"pass --quantize or use exact PAL 0/1 colors"
                    )
                best = min(all_colors, key=lambda item: rgb_dist2((r, g, b), item[0]))
                hit = (best[1], best[2])
            pi, ci = hit
            if pi == 1 and not (6 <= x < 14 and 8 <= y < 16):
                raise ValueError(
                    f"{path_label}: PAL 1 skin/red pixel at ({x},{y}) lies outside "
                    f"tile 4 overlay box x=[6..13], y=[8..15]"
                )
            planes[pi][y][x] = ci

    tiles: List[List[int]] = []
    for pal_i, ox, oy, _ in LIFE_ICON_LAYOUT:
        idx64 = [planes[pal_i][oy + r][ox + c] for r in range(8) for c in range(8)]
        tiles.append(encode_tile_words(idx64))
    return tiles


# ---------------------------------------------------------------------------
# Generic Assembled Sprite Helpers (Dual-Layer Sonic + Single-Layer OBJ_SPR)
# ---------------------------------------------------------------------------

def render_cells_rgba(
    cells: List[Dict[str, Any]],
    pal_lut: List[Tuple[int, int, int, int]],
) -> Tuple[Image.Image, int, int]:
    """Render K2GE metacells into a tight transparent RGBA PNG. Returns (im, origin_x, origin_y)."""
    min_x = min(c["dx"] for c in cells)
    min_y = min(c["dy"] for c in cells)
    max_x = max(c["dx"] + 8 for c in cells)
    max_y = max(c["dy"] + 8 for c in cells)
    w = max_x - min_x
    h = max_y - min_y
    ox = -min_x
    oy = -min_y
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = im.load()
    # K2GE draws lower OAM indices in front, so paint in reverse order
    for cell in reversed(cells):
        cpal = pal_lut[cell["pal"]]
        rgbs = [None] + [k2ge_to_rgb8(c) for c in cpal[1:]]
        bx = cell["dx"] - min_x
        by = cell["dy"] - min_y
        words = cell["words"]
        for r in range(8):
            w16 = words[r]
            for c in range(8):
                ci = (w16 >> (14 - c * 2)) & 3
                if ci != 0:
                    rgb = rgbs[ci]
                    px[bx + c, by + r] = (rgb[0], rgb[1], rgb[2], 255)
    return im, ox, oy


def check_scanline_limit(cells: List[Dict[str, Any]], limit: int, label: str) -> None:
    if not cells:
        return
    min_y = min(c["dy"] for c in cells)
    max_y = max(c["dy"] + 8 for c in cells)
    peak = 0
    for y in range(min_y, max_y):
        cnt = sum(1 for c in cells if c["dy"] <= y < c["dy"] + 8)
        if cnt > peak:
            peak = cnt
    if peak > limit:
        raise ValueError(f"{label}: {peak} cells share a scanline (K2GE hardware limit is {limit})")


def encode_dual_layer_sonic(
    im: Image.Image,
    orig_cells: List[Dict[str, Any]],
    origin_x: int,
    origin_y: int,
    pal0: Tuple[int, ...],
    pal1: Tuple[int, ...],
    quantize: bool,
    label: str,
) -> List[Dict[str, Any]]:
    im = im.convert("RGBA")
    w, h = im.size
    px = im.load()
    exact_map: Dict[Tuple[int, int, int], Tuple[int, int]] = {}
    all_colors: List[Tuple[Tuple[int, int, int], int, int]] = []
    for pi, p in ((0, pal0), (1, pal1)):
        for ci in (1, 2, 3):
            rgb = k2ge_to_rgb8(p[ci])
            exact_map.setdefault(rgb, (pi, ci))
            all_colors.append((rgb, pi, ci))

    planes = [[[0] * w for _ in range(h)], [[0] * w for _ in range(h)]]
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128:
                continue
            hit = exact_map.get((r, g, b))
            if hit is None:
                if not quantize:
                    raise ValueError(
                        f"{label}: invalid color ({r},{g},{b}) at ({x},{y}); "
                        f"allowed 6 colors={[c[0] for c in all_colors]} (or pass --quantize)"
                    )
                best = min(all_colors, key=lambda item: rgb_dist2((r, g, b), item[0]))
                hit = (best[1], best[2])
            planes[hit[0]][y][x] = hit[1]

    # First try packing into existing cell boxes (preserves exact layout & 100% round-trip)
    rem = [[row[:] for row in planes[0]], [row[:] for row in planes[1]]]
    new_cells: List[Dict[str, Any]] = []
    for oc in orig_cells:
        pi = oc["pal"]
        bx = oc["dx"] + origin_x
        by = oc["dy"] + origin_y
        idx64 = [0] * 64
        any_nz = False
        for r in range(8):
            gy = by + r
            if 0 <= gy < h:
                for c in range(8):
                    gx = bx + c
                    if 0 <= gx < w:
                        v = rem[pi][gy][gx]
                        if v != 0:
                            idx64[r * 8 + c] = v
                            rem[pi][gy][gx] = 0
                            any_nz = True
        if any_nz:
            new_cells.append({
                "dx": oc["dx"],
                "dy": oc["dy"],
                "pal": pi,
                "words": encode_tile_words(idx64),
            })

    # Cover any newly painted pixels outside the original cell boxes on the 8x8 canvas grid
    for pi in (0, 1):
        for ty in range((h + 7) // 8):
            for tx in range((w + 7) // 8):
                idx64 = [0] * 64
                any_nz = False
                for r in range(8):
                    gy = ty * 8 + r
                    if gy < h:
                        for c in range(8):
                            gx = tx * 8 + c
                            if gx < w and rem[pi][gy][gx] != 0:
                                idx64[r * 8 + c] = rem[pi][gy][gx]
                                rem[pi][gy][gx] = 0
                                any_nz = True
                if any_nz:
                    dx = tx * 8 - origin_x
                    dy = ty * 8 - origin_y
                    if not (-128 <= dx <= 127 and -128 <= dy <= 127):
                        raise ValueError(f"{label}: cell offset ({dx},{dy}) out of s8 range")
                    new_cells.append({
                        "dx": dx,
                        "dy": dy,
                        "pal": pi,
                        "words": encode_tile_words(idx64),
                    })

    if not new_cells:
        raise ValueError(f"{label}: sprite is completely transparent (0 non-empty cells)")
    if len(new_cells) > SONIC_MAX_CELLS:
        raise ValueError(
            f"{label}: {len(new_cells)} cells exceeds K2GE Sonic VRAM limit ({SONIC_MAX_CELLS})"
        )
    check_scanline_limit(new_cells, SONIC_MAX_PER_SCANLINE, label)
    return new_cells


def encode_multi_layer_obj(
    im: Image.Image,
    orig_cells: List[Dict[str, Any]],
    origin_x: int,
    origin_y: int,
    pal_slots: Sequence[int],
    pal_table: List[Tuple[int, int, int, int]],
    max_cells: int,
    quantize: bool,
    label: str,
) -> List[Dict[str, Any]]:
    im = im.convert("RGBA")
    w, h = im.size
    px = im.load()

    exact_map: Dict[Tuple[int, int, int], Tuple[int, int]] = {}
    all_colors: List[Tuple[Tuple[int, int, int], int, int]] = []
    slot_rgbs: Dict[int, List[Optional[Tuple[int, int, int]]]] = {}
    for ps in pal_slots:
        p = pal_table[ps]
        rgbs: List[Optional[Tuple[int, int, int]]] = [None]
        for ci in (1, 2, 3):
            rgb = k2ge_to_rgb8(p[ci])
            rgbs.append(rgb)
            exact_map.setdefault(rgb, (ps, ci))
            all_colors.append((rgb, ps, ci))
        slot_rgbs[ps] = rgbs

    # Track original pixel palette ownership (lower OAM index wins, matching render_cells_rgba)
    # so shared colors across palettes (e.g. 0xFFF white in PAL 0 and PAL 5) round-trip losslessly.
    orig_owner: List[List[Optional[Tuple[int, int, Tuple[int, int, int]]]]] = [
        [None] * w for _ in range(h)
    ]
    for oc in reversed(orig_cells):
        ps = oc["pal"]
        rgbs = slot_rgbs.get(ps)
        if rgbs is None:
            continue
        bx = oc["dx"] + origin_x
        by = oc["dy"] + origin_y
        words = oc["words"]
        for r in range(8):
            gy = by + r
            if 0 <= gy < h:
                w16 = words[r]
                for c in range(8):
                    gx = bx + c
                    if 0 <= gx < w:
                        ci = (w16 >> (14 - c * 2)) & 3
                        if ci != 0:
                            orig_owner[gy][gx] = (ps, ci, rgbs[ci])

    planes: Dict[int, List[List[int]]] = {
        ps: [[0] * w for _ in range(h)] for ps in pal_slots
    }
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128:
                continue
            own = orig_owner[y][x]
            if own is not None and own[2] == (r, g, b):
                planes[own[0]][y][x] = own[1]
                continue
            hit = exact_map.get((r, g, b))
            if hit is None:
                if not quantize:
                    raise ValueError(
                        f"{label}: invalid color ({r},{g},{b}) at ({x},{y}); "
                        f"allowed colors={[c[0] for c in all_colors]} (or pass --quantize)"
                    )
                best = min(all_colors, key=lambda item: rgb_dist2((r, g, b), item[0]))
                hit = (best[1], best[2])
            planes[hit[0]][y][x] = hit[1]

    rem: Dict[int, List[List[int]]] = {
        ps: [row[:] for row in planes[ps]] for ps in pal_slots
    }
    new_cells: List[Dict[str, Any]] = []
    for oc in orig_cells:
        ps = oc["pal"]
        if ps not in rem:
            continue
        bx = oc["dx"] + origin_x
        by = oc["dy"] + origin_y
        idx64 = [0] * 64
        any_nz = False
        for r in range(8):
            gy = by + r
            if 0 <= gy < h:
                for c in range(8):
                    gx = bx + c
                    if 0 <= gx < w:
                        v = rem[ps][gy][gx]
                        if v != 0:
                            idx64[r * 8 + c] = v
                            rem[ps][gy][gx] = 0
                            any_nz = True
        if any_nz:
            new_cells.append({
                "dx": oc["dx"],
                "dy": oc["dy"],
                "pal": ps,
                "words": encode_tile_words(idx64),
            })

    for ps in pal_slots:
        for ty in range((h + 7) // 8):
            for tx in range((w + 7) // 8):
                idx64 = [0] * 64
                any_nz = False
                for r in range(8):
                    gy = ty * 8 + r
                    if gy < h:
                        for c in range(8):
                            gx = tx * 8 + c
                            if gx < w and rem[ps][gy][gx] != 0:
                                idx64[r * 8 + c] = rem[ps][gy][gx]
                                rem[ps][gy][gx] = 0
                                any_nz = True
                if any_nz:
                    dx = tx * 8 - origin_x
                    dy = ty * 8 - origin_y
                    if not (-128 <= dx <= 127 and -128 <= dy <= 127):
                        raise ValueError(f"{label}: cell offset ({dx},{dy}) out of s8 range")
                    new_cells.append({
                        "dx": dx,
                        "dy": dy,
                        "pal": ps,
                        "words": encode_tile_words(idx64),
                    })

    if not new_cells:
        raise ValueError(f"{label}: sprite is completely transparent (0 non-empty cells)")
    if len(new_cells) > max_cells:
        raise ValueError(
            f"{label}: {len(new_cells)} cells exceeds K2GE object budget ({max_cells})"
        )
    check_scanline_limit(new_cells, 16, label)
    return new_cells


def encode_single_layer_obj(
    im: Image.Image,
    orig_cells: List[Dict[str, Any]],
    origin_x: int,
    origin_y: int,
    pal_slot: int,
    pal_k2ge: Tuple[int, int, int, int],
    max_cells: int,
    fixed_cells: bool,
    quantize: bool,
    label: str,
) -> List[Dict[str, Any]]:
    im = im.convert("RGBA")
    w, h = im.size
    px = im.load()
    exact_map: Dict[Tuple[int, int, int], int] = {}
    all_colors: List[Tuple[Tuple[int, int, int], int]] = []
    for ci in (1, 2, 3):
        rgb = k2ge_to_rgb8(pal_k2ge[ci])
        exact_map.setdefault(rgb, ci)
        all_colors.append((rgb, ci))

    grid = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 128:
                continue
            ci = exact_map.get((r, g, b))
            if ci is None:
                if not quantize:
                    raise ValueError(
                        f"{label}: invalid color ({r},{g},{b}) at ({x},{y}); "
                        f"allowed 3 colors={[c[0] for c in all_colors]} (or pass --quantize)"
                    )
                ci = min(all_colors, key=lambda item: rgb_dist2((r, g, b), item[0]))[1]
            grid[y][x] = ci

    rem = [row[:] for row in grid]
    new_cells: List[Dict[str, Any]] = []
    for oc in orig_cells:
        bx = oc["dx"] + origin_x
        by = oc["dy"] + origin_y
        idx64 = [0] * 64
        any_nz = False
        for r in range(8):
            gy = by + r
            if 0 <= gy < h:
                for c in range(8):
                    gx = bx + c
                    if 0 <= gx < w and rem[gy][gx] != 0:
                        idx64[r * 8 + c] = rem[gy][gx]
                        rem[gy][gx] = 0
                        any_nz = True
        if any_nz or fixed_cells:
            new_cells.append({
                "dx": oc["dx"],
                "dy": oc["dy"],
                "pal": pal_slot,
                "words": encode_tile_words(idx64),
            })

    for ty in range((h + 7) // 8):
        for tx in range((w + 7) // 8):
            idx64 = [0] * 64
            any_nz = False
            for r in range(8):
                gy = ty * 8 + r
                if gy < h:
                    for c in range(8):
                        gx = tx * 8 + c
                        if gx < w and rem[gy][gx] != 0:
                            idx64[r * 8 + c] = rem[gy][gx]
                            rem[gy][gx] = 0
                            any_nz = True
            if any_nz:
                if fixed_cells:
                    raise ValueError(f"{label}: painted pixels outside fixed {len(orig_cells)}-cell SCR1/OAM bounds")
                dx = tx * 8 - origin_x
                dy = ty * 8 - origin_y
                if not (-128 <= dx <= 127 and -128 <= dy <= 127):
                    raise ValueError(f"{label}: cell offset ({dx},{dy}) out of s8 range")
                new_cells.append({
                    "dx": dx,
                    "dy": dy,
                    "pal": pal_slot,
                    "words": encode_tile_words(idx64),
                })

    if not new_cells:
        raise ValueError(f"{label}: sprite is completely transparent (0 non-empty cells)")
    if len(new_cells) > max_cells:
        raise ValueError(f"{label}: {len(new_cells)} cells exceeds hardware limit ({max_cells})")
    check_scanline_limit(new_cells, 16, label)
    return new_cells


def encode_multi_pal_metacells(
    im: Image.Image,
    orig_cells: List[Dict[str, Any]],
    origin_x: int,
    origin_y: int,
    allowed_pals: Sequence[int],
    pal_lut: List[Tuple[int, int, int, int]],
    max_cells: int,
    quantize: bool,
    label: str,
) -> List[Dict[str, Any]]:
    """Encode an RGBA metasprite where each 8x8 cell chooses 1 palette from allowed_pals."""
    im = im.convert("RGBA")
    w, h = im.size
    px = im.load()
    pal_rgbs = {pi: [k2ge_to_rgb8(c) for c in pal_lut[pi][1:]] for pi in allowed_pals}

    def render_orig_cell(oc: Dict[str, Any]) -> List[Optional[Tuple[int, int, int]]]:
        rgbs = pal_rgbs[oc["pal"]]
        out: List[Optional[Tuple[int, int, int]]] = []
        for r in range(8):
            w16 = oc["words"][r]
            for c in range(8):
                ci = (w16 >> (14 - c * 2)) & 3
                out.append(None if ci == 0 else rgbs[ci - 1])
        return out

    def encode_box_8x8(
        box_px: List[Optional[Tuple[int, int, int]]],
        prefer_pal: Optional[int],
        bx_label: str,
    ) -> Tuple[int, List[int]]:
        opaque_set = {rgb for rgb in box_px if rgb is not None}
        order = (
            ([prefer_pal] if prefer_pal in allowed_pals else [])
            + [pi for pi in allowed_pals if pi != prefer_pal]
        )
        chosen = -1
        for pi in order:
            if opaque_set.issubset(set(pal_rgbs[pi])):
                chosen = pi
                break
        if chosen < 0:
            if not quantize:
                raise ValueError(
                    f"{label}: cell {bx_label} colors {sorted(opaque_set)} do not fit "
                    f"allowed palettes {list(allowed_pals)} (or pass --quantize)"
                )
            best_pi = order[0]
            best_err = 1 << 60
            for pi in order:
                pr = pal_rgbs[pi]
                err = sum(min(rgb_dist2(rgb, c) for c in pr) for rgb in box_px if rgb is not None)
                if err < best_err:
                    best_err = err
                    best_pi = pi
            chosen = best_pi
        pr = pal_rgbs[chosen]
        idx64 = []
        for rgb in box_px:
            if rgb is None:
                idx64.append(0)
            elif rgb in pr:
                idx64.append(pr.index(rgb) + 1)
            else:
                idx64.append(min((0, 1, 2), key=lambda k: rgb_dist2(rgb, pr[k])) + 1)
        return chosen, encode_tile_words(idx64)

    rem: List[List[Optional[Tuple[int, int, int]]]] = [
        [px[x, y][:3] if px[x, y][3] >= 128 else None for x in range(w)]
        for y in range(h)
    ]
    new_cells: List[Dict[str, Any]] = []
    for oc in orig_cells:
        bx = oc["dx"] + origin_x
        by = oc["dy"] + origin_y
        box_px: List[Optional[Tuple[int, int, int]]] = []
        any_nz = False
        for r in range(8):
            gy = by + r
            for c in range(8):
                gx = bx + c
                v = rem[gy][gx] if (0 <= gy < h and 0 <= gx < w) else None
                box_px.append(v)
                if v is not None:
                    any_nz = True
                    rem[gy][gx] = None
        if not any_nz:
            continue
        if oc["pal"] in pal_rgbs and box_px == render_orig_cell(oc):
            new_cells.append({
                "dx": oc["dx"],
                "dy": oc["dy"],
                "pal": oc["pal"],
                "words": list(oc["words"]),
            })
        else:
            pi, words = encode_box_8x8(box_px, oc["pal"], f"({oc['dx']},{oc['dy']})")
            new_cells.append({"dx": oc["dx"], "dy": oc["dy"], "pal": pi, "words": words})

    for ty in range((h + 7) // 8):
        for tx in range((w + 7) // 8):
            box_px = []
            any_nz = False
            for r in range(8):
                gy = ty * 8 + r
                for c in range(8):
                    gx = tx * 8 + c
                    v = rem[gy][gx] if (gy < h and gx < w) else None
                    box_px.append(v)
                    if v is not None:
                        any_nz = True
                        rem[gy][gx] = None
            if any_nz:
                dx = tx * 8 - origin_x
                dy = ty * 8 - origin_y
                if not (-128 <= dx <= 127 and -128 <= dy <= 127):
                    raise ValueError(f"{label}: cell offset ({dx},{dy}) out of s8 range")
                pi, words = encode_box_8x8(box_px, None, f"({dx},{dy})")
                new_cells.append({"dx": dx, "dy": dy, "pal": pi, "words": words})

    if not new_cells:
        raise ValueError(f"{label}: sprite is completely transparent (0 non-empty cells)")
    if len(new_cells) > max_cells:
        raise ValueError(f"{label}: {len(new_cells)} cells exceeds hardware limit ({max_cells})")
    check_scanline_limit(new_cells, 16, label)
    return new_cells


# ---------------------------------------------------------------------------
# Generic SCR Plane & Dual-Plane Illustration Render / Encode Helpers
# ---------------------------------------------------------------------------

def render_scr_plane_rgba(
    pals: List[Tuple[int, int, int, int]],
    tiles_flat: List[int],
    map_entries: List[int],
    map_w: int,
    map_h: int,
    vram_base: int = 1,
    pal_base: int = 0,
    backdrop_k2ge: Optional[int] = None,
) -> Image.Image:
    if backdrop_k2ge is not None:
        br, bg, bb = k2ge_to_rgb8(backdrop_k2ge)
        im = Image.new("RGBA", (map_w * 8, map_h * 8), (br, bg, bb, 255))
    else:
        im = Image.new("RGBA", (map_w * 8, map_h * 8), (0, 0, 0, 0))
    px = im.load()
    for ty in range(map_h):
        for tx in range(map_w):
            e = map_entries[ty * map_w + tx]
            tid = e & 0x1FF
            if tid < vram_base:
                continue
            pi = ((e >> 9) & 0xF) - pal_base
            vf = (e >> 14) & 1
            hf = (e >> 15) & 1
            uid = tid - vram_base
            twords = tiles_flat[uid * 8 : (uid + 1) * 8]
            rgbs = [None] + [k2ge_to_rgb8(c) for c in pals[pi][1:]]
            for r in range(8):
                sr = (7 - r) if vf else r
                w16 = twords[sr]
                for c in range(8):
                    sc = (7 - c) if hf else c
                    ci = (w16 >> (14 - sc * 2)) & 3
                    if ci != 0:
                        rgb = rgbs[ci]
                        px[tx * 8 + c, ty * 8 + r] = (rgb[0], rgb[1], rgb[2], 255)
    return im


def encode_scr_plane_rgba(
    im: Image.Image,
    pals: List[Tuple[int, int, int, int]],
    orig_tiles: List[int],
    orig_map: List[int],
    map_w: int,
    map_h: int,
    max_tiles: int,
    quantize: bool,
    label: str,
    vram_base: int = 1,
    pal_base: int = 0,
    backdrop_k2ge: Optional[int] = None,
    allow_flip: bool = True,
) -> Tuple[List[int], List[int]]:
    im = im.convert("RGBA")
    if im.size != (map_w * 8, map_h * 8):
        raise ValueError(f"{label}: expected {map_w*8}x{map_h*8}, got {im.size[0]}x{im.size[1]}")
    px = im.load()
    pal_rgbs = [[k2ge_to_rgb8(c) for c in p[1:]] for p in pals]
    bg_rgb = k2ge_to_rgb8(backdrop_k2ge) if backdrop_k2ge is not None else None
    orig_im = render_scr_plane_rgba(
        pals, orig_tiles, orig_map, map_w, map_h,
        vram_base=vram_base, pal_base=pal_base, backdrop_k2ge=backdrop_k2ge,
    )
    opx = orig_im.load()

    unique_tiles: List[Tuple[int, ...]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    new_map: List[int] = []

    for ty in range(map_h):
        for tx in range(map_w):
            orig_e = orig_map[ty * map_w + tx]
            cell_px = [px[tx * 8 + c, ty * 8 + r] for r in range(8) for c in range(8)]
            orig_cell_px = [opx[tx * 8 + c, ty * 8 + r] for r in range(8) for c in range(8)]

            if cell_px == orig_cell_px:
                otid = orig_e & 0x1FF
                if otid < vram_base:
                    new_map.append(0)
                    continue
                chosen_pi = ((orig_e >> 9) & 0xF) - pal_base
                ovf = (orig_e >> 14) & 1
                ohf = (orig_e >> 15) & 1
                ouid = otid - vram_base
                raw_idx = decode_tile_words(orig_tiles[ouid * 8 : (ouid + 1) * 8])
                t = flip_idx64(raw_idx, ohf, ovf)
            else:
                opaque_set = set()
                for rgba in cell_px:
                    if rgba[3] >= 128 and (bg_rgb is None or rgba[:3] != bg_rgb):
                        opaque_set.add(rgba[:3])
                if not opaque_set:
                    new_map.append(0)
                    continue

                orig_pi = ((orig_e >> 9) & 0xF) - pal_base if (orig_e & 0x1FF) >= vram_base else -1
                pal_order = (
                    ([orig_pi] if 0 <= orig_pi < len(pals) else [])
                    + [i for i in range(len(pals)) if i != orig_pi]
                )
                chosen_pi = -1
                for pi in pal_order:
                    if opaque_set.issubset(set(pal_rgbs[pi])):
                        chosen_pi = pi
                        break
                if chosen_pi < 0:
                    if not quantize:
                        raise ValueError(
                            f"{label}: tile ({tx},{ty}) colors {sorted(opaque_set)} do not fit "
                            f"any of the {len(pals)} K2GE palettes (pass --quantize to snap)"
                        )
                    best_pi = 0
                    best_err = 1 << 60
                    for pi in range(len(pals)):
                        cand = ([bg_rgb] if bg_rgb is not None else []) + pal_rgbs[pi]
                        err = sum(
                            min(rgb_dist2(rgba[:3], pr) for pr in cand)
                            for rgba in cell_px if rgba[3] >= 128
                        )
                        if err < best_err:
                            best_err = err
                            best_pi = pi
                    chosen_pi = best_pi

                lut = pal_rgbs[chosen_pi]
                idx64 = []
                for rgba in cell_px:
                    if rgba[3] < 128:
                        idx64.append(0)
                    else:
                        rgb = rgba[:3]
                        if bg_rgb is not None and rgb == bg_rgb:
                            idx64.append(0)
                        elif rgb in lut:
                            idx64.append(lut.index(rgb) + 1)
                        else:
                            d0 = rgb_dist2(rgb, bg_rgb) if bg_rgb is not None else (1 << 60)
                            best_k = min((0, 1, 2), key=lambda k: rgb_dist2(rgb, lut[k]))
                            if d0 <= rgb_dist2(rgb, lut[best_k]):
                                idx64.append(0)
                            else:
                                idx64.append(best_k + 1)
                t = tuple(idx64)
                if all(v == 0 for v in t):
                    new_map.append(0)
                    continue

            hit = tile_lookup.get(t)
            if hit is None:
                uid = len(unique_tiles)
                if uid + 1 > max_tiles:
                    raise ValueError(
                        f"{label}: unique tiles ({uid + 1}) exceeds K2GE VRAM budget ({max_tiles})"
                    )
                unique_tiles.append(t)
                flips = ((0, 0), (1, 0), (0, 1), (1, 1)) if allow_flip else ((0, 0),)
                for hf, vf in flips:
                    tile_lookup.setdefault(flip_idx64(t, hf, vf), (uid, hf, vf))
                hit = (uid, 0, 0)
            uid, hf, vf = hit
            tid = vram_base + uid
            hw_pal = (pal_base + chosen_pi) & 0xF
            new_map.append((tid & 0x1FF) | (hw_pal << 9) | (vf << 14) | (hf << 15))

    flat_words = [w for t in unique_tiles for w in encode_tile_words(t)]
    return flat_words, new_map


def split_dual_plane_tiles(
    tiles_flat: List[int],
    s1_map: List[int],
    s2_map: List[int],
) -> Tuple[List[int], List[int], int]:
    s2_tids = [e & 0x1FF for e in s2_map if (e & 0x1FF) != 0]
    if s2_tids:
        s2_base = min(s2_tids)
        s1_count = s2_base - 1
    else:
        s1_count = len(tiles_flat) // 8
        s2_base = 1 + s1_count
    return tiles_flat[: s1_count * 8], tiles_flat[s1_count * 8 :], s2_base


def render_dual_plane_art_rgba(
    s1_pals: List[Tuple[int, int, int, int]],
    s2_pals: List[Tuple[int, int, int, int]],
    tiles_flat: List[int],
    s1_map: List[int],
    s2_map: List[int],
    backdrop_k2ge: int,
    map_w: int = 20,
    map_h: int = 15,
) -> Image.Image:
    s1_tiles, s2_tiles, s2_base = split_dual_plane_tiles(tiles_flat, s1_map, s2_map)
    im = render_scr_plane_rgba(
        s2_pals, s2_tiles, s2_map, map_w, map_h,
        vram_base=s2_base, pal_base=4, backdrop_k2ge=backdrop_k2ge,
    )
    fg = render_scr_plane_rgba(
        s1_pals, s1_tiles, s1_map, map_w, map_h,
        vram_base=1, pal_base=0, backdrop_k2ge=None,
    )
    im.alpha_composite(fg)
    return im


def encode_dual_plane_art_rgba(
    im: Image.Image,
    s1_pals: List[Tuple[int, int, int, int]],
    s2_pals: List[Tuple[int, int, int, int]],
    orig_tiles: List[int],
    orig_s1_map: List[int],
    orig_s2_map: List[int],
    backdrop_k2ge: int,
    quantize: bool,
    label: str,
    map_w: int = 20,
    map_h: int = 15,
) -> Tuple[List[int], List[int], List[int]]:
    im = im.convert("RGBA")
    if im.size != (map_w * 8, map_h * 8):
        raise ValueError(f"{label}: expected {map_w*8}x{map_h*8}, got {im.size[0]}x{im.size[1]}")
    px = im.load()
    bg_rgb = k2ge_to_rgb8(backdrop_k2ge)
    s1_prgb = [[k2ge_to_rgb8(c) for c in p[1:]] for p in s1_pals]
    s2_prgb = [[k2ge_to_rgb8(c) for c in p[1:]] for p in s2_pals]
    s1_sets = [set(x) for x in s1_prgb]
    s2_sets = [set(x) for x in s2_prgb]

    orig_s1_tiles, orig_s2_tiles, orig_s2_base = split_dual_plane_tiles(orig_tiles, orig_s1_map, orig_s2_map)
    orig_im = render_dual_plane_art_rgba(
        s1_pals, s2_pals, orig_tiles, orig_s1_map, orig_s2_map, backdrop_k2ge, map_w, map_h
    )
    opx = orig_im.load()

    s1_uniq: List[Tuple[int, ...]] = []
    s1_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s1_cells: List[Tuple[int, int, int, int]] = []

    s2_uniq: List[Tuple[int, ...]] = []
    s2_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s2_cells: List[Tuple[int, int, int, int]] = []

    for ty in range(map_h):
        for tx in range(map_w):
            ci = ty * map_w + tx
            e1 = orig_s1_map[ci]
            e2 = orig_s2_map[ci]
            cell_px = [px[tx * 8 + c, ty * 8 + r] for r in range(8) for c in range(8)]
            orig_px = [opx[tx * 8 + c, ty * 8 + r] for r in range(8) for c in range(8)]

            if cell_px == orig_px:
                t1_id = e1 & 0x1FF
                t2_id = e2 & 0x1FF
                if t1_id >= 1:
                    p1 = (e1 >> 9) & 0xF
                    t1 = flip_idx64(
                        decode_tile_words(orig_s1_tiles[(t1_id - 1) * 8 : t1_id * 8]),
                        (e1 >> 15) & 1, (e1 >> 14) & 1,
                    )
                else:
                    p1, t1 = 0, (0,) * 64
                if t2_id >= orig_s2_base:
                    p2 = ((e2 >> 9) & 0xF) - 4
                    u2 = t2_id - orig_s2_base
                    t2 = flip_idx64(
                        decode_tile_words(orig_s2_tiles[u2 * 8 : (u2 + 1) * 8]),
                        (e2 >> 15) & 1, (e2 >> 14) & 1,
                    )
                else:
                    p2, t2 = 0, (0,) * 64
            else:
                cell_rgbs = [bg_rgb if rgba[3] < 128 else rgba[:3] for rgba in cell_px]
                non_bg = {rgb for rgb in cell_rgbs if rgb != bg_rgb}
                if not non_bg:
                    p1, t1, p2, t2 = 0, (0,) * 64, 0, (0,) * 64
                else:
                    orig_p1 = (e1 >> 9) & 0xF if (e1 & 0x1FF) >= 1 else 0
                    orig_p2 = ((e2 >> 9) & 0xF) - 4 if (e2 & 0x1FF) >= orig_s2_base else 0
                    p1_order = [orig_p1] + [i for i in range(len(s1_pals)) if i != orig_p1]
                    p2_order = [orig_p2] + [i for i in range(len(s2_pals)) if i != orig_p2]

                    chosen_pair: Optional[Tuple[int, int]] = None
                    # First check single SCR1 palette alone (keeps SCR2 sparse)
                    for cp1 in p1_order:
                        if non_bg.issubset(s1_sets[cp1]):
                            chosen_pair = (cp1, orig_p2)
                            break
                    if chosen_pair is None:
                        for cp1 in p1_order:
                            rem_cols = non_bg - s1_sets[cp1]
                            for cp2 in p2_order:
                                if rem_cols.issubset(s2_sets[cp2]):
                                    chosen_pair = (cp1, cp2)
                                    break
                            if chosen_pair is not None:
                                break
                    if chosen_pair is None:
                        if not quantize:
                            raise ValueError(
                                f"{label}: tile ({tx},{ty}) colors {sorted(non_bg)} do not fit any "
                                f"dual-plane SCR1+SCR2 palette pair (pass --quantize to snap)"
                            )
                        best_err = 1 << 60
                        best_pair = (0, 0)
                        for cp1 in range(len(s1_pals)):
                            pr1 = s1_prgb[cp1]
                            for cp2 in range(len(s2_pals)):
                                pr2 = s2_prgb[cp2]
                                cands = (bg_rgb, pr1[0], pr1[1], pr1[2], pr2[0], pr2[1], pr2[2])
                                err = sum(min(rgb_dist2(rgb, c) for c in cands) for rgb in cell_rgbs)
                                if err < best_err:
                                    best_err = err
                                    best_pair = (cp1, cp2)
                        chosen_pair = best_pair

                    p1, p2 = chosen_pair
                    pr1, pr2 = s1_prgb[p1], s2_prgb[p2]
                    idx1 = [0] * 64
                    idx2 = [0] * 64
                    for k, rgb in enumerate(cell_rgbs):
                        if rgb == bg_rgb:
                            continue
                        if rgb in pr1:
                            idx1[k] = pr1.index(rgb) + 1
                        elif rgb in pr2:
                            idx2[k] = pr2.index(rgb) + 1
                        else:
                            d0 = rgb_dist2(rgb, bg_rgb)
                            b1_d, b1_i = min((rgb_dist2(rgb, pr1[j]), j + 1) for j in range(3))
                            b2_d, b2_i = min((rgb_dist2(rgb, pr2[j]), j + 1) for j in range(3))
                            if d0 <= b1_d and d0 <= b2_d:
                                pass
                            elif b1_d <= b2_d + 256:
                                idx1[k] = b1_i
                            else:
                                idx2[k] = b2_i
                    t1, t2 = tuple(idx1), tuple(idx2)

            if all(v == 0 for v in t1):
                s1_cells.append((-1, 0, 0, 0))
            else:
                hit1 = s1_lut.get(t1)
                if hit1 is None:
                    u1 = len(s1_uniq)
                    s1_uniq.append(t1)
                    for hf in (0, 1):
                        for vf in (0, 1):
                            s1_lut.setdefault(flip_idx64(t1, hf, vf), (u1, hf, vf))
                    hit1 = (u1, 0, 0)
                s1_cells.append((hit1[0], p1, hit1[1], hit1[2]))

            if all(v == 0 for v in t2):
                s2_cells.append((-1, 0, 0, 0))
            else:
                hit2 = s2_lut.get(t2)
                if hit2 is None:
                    u2 = len(s2_uniq)
                    s2_uniq.append(t2)
                    for hf in (0, 1):
                        for vf in (0, 1):
                            s2_lut.setdefault(flip_idx64(t2, hf, vf), (u2, hf, vf))
                    hit2 = (u2, 0, 0)
                s2_cells.append((hit2[0], p2, hit2[1], hit2[2]))

    total_tiles = len(s1_uniq) + len(s2_uniq)
    if total_tiles > END_ART_MAX_TILES:
        raise ValueError(
            f"{label}: dual-plane unique tiles ({len(s1_uniq)}+{len(s2_uniq)}={total_tiles}) "
            f"exceeds K2GE VRAM budget ({END_ART_MAX_TILES})"
        )

    s2_base = 1 + len(s1_uniq)
    new_s1_map = [
        0 if u < 0 else (((hf << 15) | (vf << 14) | ((p1 & 0xF) << 9) | ((1 + u) & 0x1FF)))
        for u, p1, hf, vf in s1_cells
    ]
    new_s2_map = [
        0 if u < 0 else (((hf << 15) | (vf << 14) | (((4 + p2) & 0xF) << 9) | ((s2_base + u) & 0x1FF)))
        for u, p2, hf, vf in s2_cells
    ]
    flat_words = [w for t in s1_uniq for w in encode_tile_words(t)] + [
        w for t in s2_uniq for w in encode_tile_words(t)
    ]
    return flat_words, new_s1_map, new_s2_map


# ---------------------------------------------------------------------------
# Moon Zone Giant Super Egg Robo SCR1 Body (72x112, 16 palettes, <=255 tiles)
# ---------------------------------------------------------------------------

def render_boss_xtra_scr1(
    pals: List[Tuple[int, int, int, int]],
    tiles_flat: List[int],
    map_entries: List[int],
    map_w: int = 9,
    map_h: int = 14,
) -> Image.Image:
    im = Image.new("RGBA", (map_w * 8, map_h * 8), (0, 0, 0, 0))
    px = im.load()
    for ty in range(map_h):
        for tx in range(map_w):
            e = map_entries[ty * map_w + tx]
            tid = e & 0x1FF
            if tid == 0:
                continue
            pi = (e >> 9) & 0xF
            vf = (e >> 14) & 1
            hf = (e >> 15) & 1
            twords = tiles_flat[(tid - 1) * 8 : tid * 8]
            rgbs = [None] + [k2ge_to_rgb8(c) for c in pals[pi][1:]]
            for r in range(8):
                sr = (7 - r) if vf else r
                w16 = twords[sr]
                for c in range(8):
                    sc = (7 - c) if hf else c
                    ci = (w16 >> (14 - sc * 2)) & 3
                    if ci != 0:
                        rgb = rgbs[ci]
                        px[tx * 8 + c, ty * 8 + r] = (rgb[0], rgb[1], rgb[2], 255)
    return im


def encode_boss_xtra_scr1(
    im: Image.Image,
    pals: List[Tuple[int, int, int, int]],
    orig_map: List[int],
    quantize: bool,
    label: str,
    map_w: int = 9,
    map_h: int = 14,
) -> Tuple[List[int], List[int]]:
    im = im.convert("RGBA")
    if im.size != (map_w * 8, map_h * 8):
        raise ValueError(f"{label}: expected {map_w*8}x{map_h*8}, got {im.size[0]}x{im.size[1]}")
    px = im.load()
    pal_rgbs = [[k2ge_to_rgb8(c) for c in p[1:]] for p in pals]

    unique_tiles: List[Tuple[int, ...]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    new_map: List[int] = []

    for ty in range(map_h):
        for tx in range(map_w):
            cell_px = []
            opaque_set = set()
            for r in range(8):
                for c in range(8):
                    rgba = px[tx * 8 + c, ty * 8 + r]
                    cell_px.append(rgba)
                    if rgba[3] >= 128:
                        opaque_set.add(rgba[:3])
            if not opaque_set:
                new_map.append(0)
                continue

            # Prefer original palette if it covers all opaque pixels exactly
            orig_e = orig_map[ty * map_w + tx]
            orig_pi = (orig_e >> 9) & 0xF if (orig_e & 0x1FF) != 0 else -1
            pal_order = ([orig_pi] if orig_pi >= 0 else []) + [i for i in range(len(pals)) if i != orig_pi]

            chosen_pi = -1
            for pi in pal_order:
                if opaque_set.issubset(set(pal_rgbs[pi])):
                    chosen_pi = pi
                    break
            if chosen_pi < 0:
                if not quantize:
                    raise ValueError(
                        f"{label}: tile ({tx},{ty}) colors {sorted(opaque_set)} do not fit "
                        f"any of the 16 K2GE SCR1 palettes (pass --quantize to snap)"
                    )
                best_pi = 0
                best_err = 1 << 60
                for pi in range(len(pals)):
                    err = sum(
                        min(rgb_dist2(rgb, pr) for pr in pal_rgbs[pi])
                        for rgba in cell_px if rgba[3] >= 128
                        for rgb in (rgba[:3],)
                    )
                    if err < best_err:
                        best_err = err
                        best_pi = pi
                chosen_pi = best_pi

            lut = pal_rgbs[chosen_pi]
            idx64 = []
            for rgba in cell_px:
                if rgba[3] < 128:
                    idx64.append(0)
                else:
                    rgb = rgba[:3]
                    if rgb in lut:
                        idx64.append(lut.index(rgb) + 1)
                    else:
                        idx64.append(min((0, 1, 2), key=lambda k: rgb_dist2(rgb, lut[k])) + 1)
            t = tuple(idx64)
            hit = tile_lookup.get(t)
            if hit is None:
                tid = len(unique_tiles) + 1
                if tid > BOSS_XTRA_MAX_TILES:
                    raise ValueError(
                        f"{label}: unique SCR1 tiles ({tid}) exceeds K2GE limit ({BOSS_XTRA_MAX_TILES})"
                    )
                unique_tiles.append(t)
                for vf in (0, 1):
                    for hf in (0, 1):
                        ft = flip_idx64(t, hf, vf)
                        tile_lookup.setdefault(ft, (tid, hf, vf))
                hit = (tid, 0, 0)
            tid, hf, vf = hit
            entry = (tid & 0x1FF) | ((chosen_pi & 0xF) << 9) | (vf << 14) | (hf << 15)
            new_map.append(entry)

    flat_words = [w for t in unique_tiles for w in encode_tile_words(t)]
    return flat_words, new_map


# ---------------------------------------------------------------------------
# SA1 Menu Assets (4 Portraits, Mini Emerald, 9 Banners)
# ---------------------------------------------------------------------------

def render_indexed_grid_rgba(
    tiles_words: List[int],
    tw: int,
    th: int,
    pal_k2ge: Tuple[int, int, int, int],
    tile_map: Optional[List[int]] = None,
    transparent_idx: int = 0,
) -> Image.Image:
    im = Image.new("RGBA", (tw * 8, th * 8), (0, 0, 0, 0))
    px = im.load()
    rgbs = [k2ge_to_rgb8(c) for c in pal_k2ge]
    for ty in range(th):
        for tx in range(tw):
            if tile_map is not None:
                tid = tile_map[ty * tw + tx]
                if tid == 0:
                    continue
                twords = tiles_words[(tid - 1) * 8 : tid * 8]
            else:
                ti = ty * tw + tx
                twords = tiles_words[ti * 8 : (ti + 1) * 8]
            for r in range(8):
                w16 = twords[r]
                for c in range(8):
                    ci = (w16 >> (14 - c * 2)) & 3
                    if ci != transparent_idx:
                        rgb = rgbs[ci]
                        px[tx * 8 + c, ty * 8 + r] = (rgb[0], rgb[1], rgb[2], 255)
    return im


def encode_fixed_grid_rgba(
    im: Image.Image,
    tw: int,
    th: int,
    pal_k2ge: Tuple[int, int, int, int],
    quantize: bool,
    label: str,
    transparent_maps_to: int = 0,
    allowed_indices: Tuple[int, ...] = (1, 2, 3),
) -> List[Tuple[int, ...]]:
    im = im.convert("RGBA")
    if im.size != (tw * 8, th * 8):
        raise ValueError(f"{label}: expected {tw*8}x{th*8}, got {im.size[0]}x{im.size[1]}")
    px = im.load()
    exact_map: Dict[Tuple[int, int, int], int] = {}
    all_colors: List[Tuple[Tuple[int, int, int], int]] = []
    for ci in allowed_indices:
        rgb = k2ge_to_rgb8(pal_k2ge[ci])
        exact_map.setdefault(rgb, ci)
        all_colors.append((rgb, ci))

    tiles: List[Tuple[int, ...]] = []
    for ty in range(th):
        for tx in range(tw):
            idx64 = []
            for r in range(8):
                for c in range(8):
                    r8, g8, b8, a8 = px[tx * 8 + c, ty * 8 + r]
                    if a8 < 128:
                        idx64.append(transparent_maps_to)
                    else:
                        ci = exact_map.get((r8, g8, b8))
                        if ci is None:
                            if not quantize:
                                raise ValueError(
                                    f"{label}: invalid color ({r8},{g8},{b8}) at ({tx*8+c},{ty*8+r}); "
                                    f"allowed={[x[0] for x in all_colors]} (or pass --quantize)"
                                )
                            ci = min(all_colors, key=lambda x: rgb_dist2((r8, g8, b8), x[0]))[1]
                        idx64.append(ci)
            tiles.append(tuple(idx64))
    return tiles


# ---------------------------------------------------------------------------
# Full Workspace Loader (Reads Current C Tables into Structured Catalog)
# ---------------------------------------------------------------------------

def load_workspace_state() -> Dict[str, Any]:
    pals = load_all_palettes()
    gfx_c = NGHZ_GFX_C.read_text(encoding="utf-8")
    ent_h = NGHZ_ENT_H.read_text(encoding="utf-8")
    ent_c = NGHZ_ENT_C.read_text(encoding="utf-8")
    xtra_c = BOSS_XTRA_C.read_text(encoding="utf-8")
    menu_c = SA1_MENU_C.read_text(encoding="utf-8")
    spr_c = SPR_RENDER_C.read_text(encoding="utf-8")

    # 1. Sonic & Super Sonic (80 frames)
    s_start = parse_c_int_array(gfx_c, "g_nghz1_sonic_frame_start")
    s_count = parse_c_int_array(gfx_c, "g_nghz1_sonic_frame_count")
    s_dx = parse_c_int_array(gfx_c, "g_nghz1_sonic_cell_dx")
    s_dy = parse_c_int_array(gfx_c, "g_nghz1_sonic_cell_dy")
    s_pal = parse_c_int_array(gfx_c, "g_nghz1_sonic_cell_pal")
    s_tiles = parse_c_int_array(gfx_c, "g_nghz1_sonic_tiles")

    sonic_frames: List[List[Dict[str, Any]]] = []
    for fi in range(len(s_start)):
        st, cnt = s_start[fi], s_count[fi]
        cells = []
        for k in range(cnt):
            ci = st + k
            cells.append({
                "dx": s_dx[ci],
                "dy": s_dy[ci],
                "pal": s_pal[ci],
                "words": s_tiles[ci * 8 : (ci + 1) * 8],
            })
        sonic_frames.append(cells)

    # 2. 4 Ring frames (16x16 each, 4 tiles x 4 frames = 128 words)
    ring_tiles = parse_c_int_array(gfx_c, "g_nghz1_ring_tiles")

    # 3. 316 OBJ_SPR_* sprites
    obj_names = parse_obj_spr_names(ent_h)
    o_start = parse_c_int_array(ent_c, "g_nghz1_obj_frame_start")
    o_count = parse_c_int_array(ent_c, "g_nghz1_obj_frame_count")
    o_dx = parse_c_int_array(ent_c, "g_nghz1_obj_cell_dx")
    o_dy = parse_c_int_array(ent_c, "g_nghz1_obj_cell_dy")
    o_pal = parse_c_int_array(ent_c, "g_nghz1_obj_cell_pal")
    o_tiles = parse_c_int_array(ent_c, "g_nghz1_obj_tiles")

    obj_frames: List[List[Dict[str, Any]]] = []
    for sid in range(len(o_start)):
        st, cnt = o_start[sid], o_count[sid]
        cells = []
        for k in range(cnt):
            ci = st + k
            cells.append({
                "dx": o_dx[ci],
                "dy": o_dy[ci],
                "pal": o_pal[ci],
                "words": o_tiles[ci * 8 : (ci + 1) * 8],
            })
        obj_frames.append(cells)

    # 4. Boss Xtra SCR1
    xtra_tiles = parse_c_int_array(xtra_c, "g_boss_xtra_scr1_tiles")
    xtra_map = parse_c_int_array(xtra_c, "g_boss_xtra_scr1_map")

    # 4b. CPZ Act 2 Boss 3 SCR1 Pipes (7x4 horizontal + 4x7 vertical)
    cpz2_h = CPZ2_GFX_H.read_text(encoding="utf-8")
    cpz2_c = CPZ2_GFX_C.read_text(encoding="utf-8")
    b3_vram_base = parse_h_define(cpz2_h, "CPZ2_BOSS3_PIPE_VRAM_BASE")
    b3_pal_slot = parse_h_define(cpz2_h, "CPZ2_BOSS3_PIPE_PAL")
    b3_tiles = parse_c_int_array(cpz2_c, "g_cpz_act2_boss3_pipe_tiles")
    b3_h_map = parse_c_int_array(cpz2_c, "g_cpz_act2_boss3_pipe_h_map")
    b3_v_map = parse_c_int_array(cpz2_c, "g_cpz_act2_boss3_pipe_v_map")

    # 5. SA1 Menus
    menu_char_tiles = parse_c_int_array(menu_c, "g_sa1_menu_char_tiles")
    menu_em_tile = parse_c_int_array(menu_c, "g_sa1_menu_emerald_tile")
    menu_banner_tiles = parse_c_int_array(menu_c, "g_sa1_menu_banner_tiles")
    menu_banner_maps = parse_c_int_array(menu_c, "g_sa1_menu_banner_maps")

    # 6. HUD Sonic Life Icon (5 tiles in nghz_act1_gfx.c)
    life_tiles = parse_life_icon_tiles(gfx_c)

    # 7. Playable character tables (Knuckles; M2 Tails & M3 Amy plug in via CHAR_GFX_REGISTRY)
    char_states: Dict[str, Dict[str, Any]] = {}
    for cname, cfg in CHAR_GFX_REGISTRY.items():
        cc = cfg["c_path"].read_text(encoding="utf-8")
        pfx = cfg["prefix"]
        c_start = parse_c_int_array(cc, f"{pfx}_frame_start")
        c_count = parse_c_int_array(cc, f"{pfx}_frame_count")
        c_dx = parse_c_int_array(cc, f"{pfx}_cell_dx")
        c_dy = parse_c_int_array(cc, f"{pfx}_cell_dy")
        c_pal = parse_c_int_array(cc, f"{pfx}_cell_pal")
        c_tiles = parse_c_int_array(cc, f"{pfx}_tiles")
        c_frames: List[List[Dict[str, Any]]] = []
        for fi in range(len(c_start)):
            st_i, cnt = c_start[fi], c_count[fi]
            c_frames.append([
                {
                    "dx": c_dx[st_i + k],
                    "dy": c_dy[st_i + k],
                    "pal": c_pal[st_i + k],
                    "words": c_tiles[(st_i + k) * 8 : (st_i + k + 1) * 8],
                }
                for k in range(cnt)
            ])
        li_flat = parse_c_int_array(cc, cfg["life_icon_array"])
        c_life_tiles = [li_flat[i * 8 : (i + 1) * 8] for i in range(5)]
        char_states[cname] = {"frames": c_frames, "life_tiles": c_life_tiles}

    # 8. Title screen SCR1 (160x152)
    title_c = TITLE_GFX_C.read_text(encoding="utf-8")
    title_tiles = parse_c_int_array(title_c, "g_title_gfx_tiles")
    title_map = parse_c_int_array(title_c, "g_title_gfx_map")

    # 9. SA1 Endings (sky, clouds, few_days, 21 sprites, 3 dual-plane arts)
    end_h = ENDING_GFX_H.read_text(encoding="utf-8")
    end_c = ENDING_GFX_C.read_text(encoding="utf-8")
    end_sky_tiles = parse_c_int_array(end_c, "g_end_sky_tiles")
    end_sky_map = parse_c_int_array(end_c, "g_end_sky_map")
    end_clouds_tiles = parse_c_int_array(end_c, "g_end_clouds_tiles")
    end_clouds_map = parse_c_int_array(end_c, "g_end_clouds_map")
    end_clouds_vram_base = parse_h_define(end_h, "END_CLOUDS_VRAM_BASE")
    end_few_days_tiles = parse_c_int_array(end_c, "g_end_few_days_tiles")

    end_spr_names = parse_end_spr_names(end_h)
    es_start = parse_c_int_array(end_c, "g_end_spr_frame_start")
    es_count = parse_c_int_array(end_c, "g_end_spr_frame_count")
    es_dx = parse_c_int_array(end_c, "g_end_spr_cell_dx")
    es_dy = parse_c_int_array(end_c, "g_end_spr_cell_dy")
    es_pal = parse_c_int_array(end_c, "g_end_spr_cell_pal")
    es_tiles = parse_c_int_array(end_c, "g_end_spr_tiles")
    end_spr_frames: List[List[Dict[str, Any]]] = []
    for sid in range(len(es_start)):
        st_i, cnt = es_start[sid], es_count[sid]
        end_spr_frames.append([
            {
                "dx": es_dx[st_i + k],
                "dy": es_dy[st_i + k],
                "pal": es_pal[st_i + k],
                "words": es_tiles[(st_i + k) * 8 : (st_i + k + 1) * 8],
            }
            for k in range(cnt)
        ])

    end_arts: Dict[str, Dict[str, List[int]]] = {}
    for ak in END_ART_KEYS:
        end_arts[ak] = {
            "tiles": parse_c_int_array(end_c, f"g_end_art_{ak}_tiles"),
            "s1_map": parse_c_int_array(end_c, f"g_end_art_{ak}_s1_map"),
            "s2_map": parse_c_int_array(end_c, f"g_end_art_{ak}_s2_map"),
        }

    return {
        "pals": pals,
        "sonic_frames": sonic_frames,
        "ring_tiles": ring_tiles,
        "obj_names": obj_names,
        "obj_frames": obj_frames,
        "xtra_tiles": xtra_tiles,
        "xtra_map": xtra_map,
        "b3_vram_base": b3_vram_base,
        "b3_pal_slot": b3_pal_slot,
        "b3_tiles": b3_tiles,
        "b3_h_map": b3_h_map,
        "b3_v_map": b3_v_map,
        "menu_char_tiles": menu_char_tiles,
        "menu_em_tile": menu_em_tile,
        "menu_banner_tiles": menu_banner_tiles,
        "menu_banner_maps": menu_banner_maps,
        "life_tiles": life_tiles,
        "char_states": char_states,
        "title_tiles": title_tiles,
        "title_map": title_map,
        "end_sky_tiles": end_sky_tiles,
        "end_sky_map": end_sky_map,
        "end_clouds_tiles": end_clouds_tiles,
        "end_clouds_map": end_clouds_map,
        "end_clouds_vram_base": end_clouds_vram_base,
        "end_few_days_tiles": end_few_days_tiles,
        "end_spr_names": end_spr_names,
        "end_spr_frames": end_spr_frames,
        "end_arts": end_arts,
    }


def matches_pattern(entry_id: str, rel_path: str, pattern: Optional[str]) -> bool:
    if not pattern:
        return True
    p = pattern.lower()
    return (
        fnmatch.fnmatch(entry_id.lower(), p)
        or fnmatch.fnmatch(rel_path.lower(), p)
        or p in entry_id.lower()
        or p in rel_path.lower()
    )


def cells_digest(cells: List[Dict[str, Any]]) -> str:
    flat: List[int] = []
    for c in cells:
        flat.extend((c["dx"], c["dy"], c["pal"]))
        flat.extend(c["words"])
    return sha256_ints(flat)


# ---------------------------------------------------------------------------
# Export Command
# ---------------------------------------------------------------------------

def cmd_export(only: Optional[str] = None) -> int:
    st = load_workspace_state()
    pals = st["pals"]
    entries: List[Dict[str, Any]] = []
    written = 0

    def save_entry(entry: Dict[str, Any], im: Image.Image) -> None:
        nonlocal written
        entries.append(entry)
        if not matches_pattern(entry["id"], entry["rel_path"], only):
            return
        out_p = SPRITES_DIR / entry["rel_path"]
        out_p.parent.mkdir(parents=True, exist_ok=True)
        im.save(out_p)
        written += 1

    # 1. Sonic (0..68) & Super Sonic (69..79)
    for fi, cells in enumerate(st["sonic_frames"]):
        is_super = 69 <= fi <= 79
        fname = SONIC_FRAME_NAMES[fi] if fi < len(SONIC_FRAME_NAMES) else f"{fi:02d}_frame"
        folder = "super_sonic" if is_super else "sonic"
        pal0 = pals["super_a"] if is_super else pals["nghz"][0]
        pal1 = pals["super_b"] if is_super else pals["nghz"][1]
        im, ox, oy = render_cells_rgba(cells, [pal0, pal1])
        save_entry({
            "id": f"sonic/{fname}",
            "group": "super_sonic" if is_super else "sonic",
            "frame_index": fi,
            "rel_path": f"{folder}/{fname}.png",
            "width": im.width,
            "height": im.height,
            "origin_x": ox,
            "origin_y": oy,
            "cell_count": len(cells),
            "max_cells": SONIC_MAX_CELLS,
            "pal_slots": [0, 1],
            "pal_rgbs": [
                [list(k2ge_to_rgb8(c)) for c in pal0[1:]],
                [list(k2ge_to_rgb8(c)) for c in pal1[1:]],
            ],
            "source_c": "build/gen_assets/nghz_act1_gfx.c",
            "tile_sha256": cells_digest(cells),
        }, im)

    # 2. HUD Sonic life icon + 4 Gold Ring frames
    life_im = render_life_icon_rgba(st["life_tiles"], pals["nghz"][0], pals["nghz"][1])
    save_entry({
        "id": "hud/hud_life_sonic",
        "group": "hud_life",
        "rel_path": "hud/hud_life_sonic.png",
        "width": 16,
        "height": 16,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": 5,
        "max_cells": 5,
        "pal_slots": [0, 1],
        "pal_rgbs": [
            [list(k2ge_to_rgb8(c)) for c in pals["nghz"][0][1:]],
            [list(k2ge_to_rgb8(c)) for c in pals["nghz"][1][1:]],
        ],
        "source_c": "build/gen_assets/nghz_act1_gfx.c",
        "tile_sha256": sha256_ints([w for t in st["life_tiles"] for w in t]),
    }, life_im)

    ring_pal = pals["nghz"][2]
    for rf in range(4):
        rw = st["ring_tiles"][rf * 32 : (rf + 1) * 32]
        rim = render_indexed_grid_rgba(rw, 2, 2, ring_pal)
        save_entry({
            "id": f"hud/ring_{rf}",
            "group": "hud_ring",
            "frame_index": rf,
            "rel_path": f"hud/ring_{rf}.png",
            "width": 16,
            "height": 16,
            "origin_x": 8,
            "origin_y": 16,
            "cell_count": 4,
            "max_cells": 4,
            "pal_slots": [2],
            "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in ring_pal[1:]]],
            "source_c": "build/gen_assets/nghz_act1_gfx.c",
            "tile_sha256": sha256_ints(rw),
        }, rim)

    # 3. All OBJ_SPR_* sprites (single-palette or dual-layer such as Boss 5 Phase 1)
    for sid, cells in enumerate(st["obj_frames"]):
        short_name = st["obj_names"].get(sid, f"SPR_{sid:03d}")
        folder, pal_key = classify_obj_sprite(sid, short_name)
        used_pals: List[int] = []
        for c in cells:
            if c["pal"] not in used_pals:
                used_pals.append(c["pal"])
        im, ox, oy = render_cells_rgba(cells, pals[pal_key])
        fixed = (short_name == "Z7_FALL_BLOCK")
        cap = 28 if short_name.startswith("BOSS5_P1_") else 24
        max_c = len(cells) if fixed else min(cap, max(len(cells) + 2, 4))
        save_entry({
            "id": f"obj/{sid:03d}_{short_name.lower()}",
            "group": "obj_spr",
            "spr_id": sid,
            "macro": f"OBJ_SPR_{short_name}",
            "rel_path": f"{folder}/{sid:03d}_{short_name.lower()}.png",
            "width": im.width,
            "height": im.height,
            "origin_x": ox,
            "origin_y": oy,
            "cell_count": len(cells),
            "max_cells": max_c,
            "fixed_cells": fixed,
            "pal_table": pal_key,
            "pal_slots": used_pals,
            "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in pals[pal_key][ps][1:]] for ps in used_pals],
            "source_c": "build/gen_assets/nghz_act1_entities.c",
            "tile_sha256": cells_digest(cells),
        }, im)

    # 4. Moon Zone Giant Super Egg Robo SCR1 body
    xtra_im = render_boss_xtra_scr1(pals["boss_xtra_scr1"], st["xtra_tiles"], st["xtra_map"])
    save_entry({
        "id": "boss_xtra_scr1/body",
        "group": "boss_xtra_scr1",
        "rel_path": "zones/z7_xzone_moon/boss_xtra_scr1_body.png",
        "width": 72,
        "height": 112,
        "origin_x": 36,
        "origin_y": 56,
        "cell_count": len(st["xtra_tiles"]) // 8,
        "max_cells": BOSS_XTRA_MAX_TILES,
        "pal_slots": list(range(16)),
        "source_c": "build/gen_assets/boss_xtra_scr1.c",
        "tile_sha256": sha256_ints(st["xtra_tiles"] + st["xtra_map"]),
    }, xtra_im)

    # 4b. CPZ Act 2 Boss 3 SCR1 Pipes (56x88 sheet: top 7x4 H pipe, bottom-left 4x7 V pipe)
    b3_pal = pals["cpz_scr1"][st["b3_pal_slot"]]
    b3_im = render_boss3_pipes_scr1(
        b3_pal, st["b3_tiles"], st["b3_h_map"], st["b3_v_map"], st["b3_vram_base"]
    )
    save_entry({
        "id": "cpz_boss3/pipes_scr1",
        "group": "cpz_boss3",
        "rel_path": "zones/z3_cpz/boss3_pipes_scr1.png",
        "width": 56,
        "height": 88,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": len(st["b3_tiles"]) // 8,
        "max_cells": BOSS3_PIPE_MAX_TILES,
        "pal_slots": [st["b3_pal_slot"]],
        "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in b3_pal[1:]]],
        "source_c": "build/gen_assets/cpz_act2_gfx.c",
        "tile_sha256": sha256_ints(st["b3_tiles"] + st["b3_h_map"] + st["b3_v_map"]),
    }, b3_im)

    # 5. SA1 Menu portraits (4 x 24x32 = 12 tiles each), mini emerald (1), and zone banners (9)
    for ci, cname in enumerate(CHAR_NAMES):
        cw = st["menu_char_tiles"][ci * 96 : (ci + 1) * 96]
        cpal = pals["menu_chars"][ci]
        cim = render_indexed_grid_rgba(cw, 3, 4, cpal)
        save_entry({
            "id": f"menus/char_{cname}",
            "group": "menu_char",
            "char_index": ci,
            "rel_path": f"menus/char_{cname}.png",
            "width": 24,
            "height": 32,
            "origin_x": 0,
            "origin_y": 0,
            "cell_count": 12,
            "max_cells": 12,
            "pal_slots": [ci],
            "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in cpal[1:]]],
            "source_c": "build/gen_assets/sa1_menu_gfx.c",
            "tile_sha256": sha256_ints(cw),
        }, cim)

    # Mini emerald preview uses green emerald SCR2 palette (index 4 = bit 3 Green, index 1 = navy bg)
    em_pal_green = pals["menu_emeralds"][4]
    em_im = render_indexed_grid_rgba(st["menu_em_tile"], 1, 1, em_pal_green, transparent_idx=1)
    save_entry({
        "id": "menus/mini_emerald",
        "group": "menu_emerald",
        "rel_path": "menus/mini_emerald.png",
        "width": 8,
        "height": 8,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": 1,
        "max_cells": 1,
        "pal_slots": [4],
        "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in em_pal_green[1:]]],
        "source_c": "build/gen_assets/sa1_menu_gfx.c",
        "tile_sha256": sha256_ints(st["menu_em_tile"]),
    }, em_im)

    bpal = pals["menu_banner"]
    for bi, bname in enumerate(BANNER_NAMES):
        bmap = st["menu_banner_maps"][bi * 36 : (bi + 1) * 36]
        bim = render_indexed_grid_rgba(st["menu_banner_tiles"], 18, 2, bpal, tile_map=bmap)
        save_entry({
            "id": f"menus/banner_{bname}",
            "group": "menu_banner",
            "banner_index": bi,
            "rel_path": f"menus/banner_{bname}.png",
            "width": 144,
            "height": 16,
            "origin_x": 0,
            "origin_y": 0,
            "cell_count": sum(1 for v in bmap if v != 0),
            "max_cells": 36,
            "pal_slots": [0],
            "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in bpal[1:]]],
            "source_c": "build/gen_assets/sa1_menu_gfx.c",
            "tile_sha256": sha256_ints(bmap),
        }, bim)

    # 6. Playable Characters (Knuckles; M2 Tails & M3 Amy plug in via CHAR_GFX_REGISTRY)
    for cname, cfg in CHAR_GFX_REGISTRY.items():
        cst = st["char_states"][cname]
        pal0 = pals[cfg["pal_a_key"]]
        pal1 = pals[cfg["pal_b_key"]]
        fnames = cfg["frame_names"]
        for fi, cells in enumerate(cst["frames"]):
            fname = fnames[fi] if fi < len(fnames) else f"{fi:03d}_frame"
            im, ox, oy = render_cells_rgba(cells, [pal0, pal1])
            save_entry({
                "id": f"{cname}/{fname}",
                "group": "char_frame",
                "char_name": cname,
                "frame_index": fi,
                "rel_path": f"{cname}/{fname}.png",
                "width": im.width,
                "height": im.height,
                "origin_x": ox,
                "origin_y": oy,
                "cell_count": len(cells),
                "max_cells": SONIC_MAX_CELLS,
                "pal_slots": [0, 1],
                "pal_rgbs": [
                    [list(k2ge_to_rgb8(c)) for c in pal0[1:]],
                    [list(k2ge_to_rgb8(c)) for c in pal1[1:]],
                ],
                "source_c": cfg["source_c"],
                "tile_sha256": cells_digest(cells),
            }, im)

        clife_im = render_life_icon_rgba(cst["life_tiles"], pal0, pal1)
        save_entry({
            "id": f"hud/hud_life_{cname}",
            "group": "char_life",
            "char_name": cname,
            "rel_path": f"hud/hud_life_{cname}.png",
            "width": 16,
            "height": 16,
            "origin_x": 0,
            "origin_y": 0,
            "cell_count": 5,
            "max_cells": 5,
            "pal_slots": [0, 1],
            "pal_rgbs": [
                [list(k2ge_to_rgb8(c)) for c in pal0[1:]],
                [list(k2ge_to_rgb8(c)) for c in pal1[1:]],
            ],
            "source_c": cfg["source_c"],
            "tile_sha256": sha256_ints([w for t in cst["life_tiles"] for w in t]),
        }, clife_im)

    # 7. Title Screen SCR1 (160x152, 16 palettes, <=320 unique tiles)
    title_im = render_scr_plane_rgba(
        pals["title_scr1"], st["title_tiles"], st["title_map"], 20, 19,
        vram_base=1, pal_base=0, backdrop_k2ge=pals["title_bg"],
    )
    save_entry({
        "id": "title/title_screen",
        "group": "title_scr1",
        "rel_path": "title/title_screen.png",
        "width": 160,
        "height": 152,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": len(st["title_tiles"]) // 8,
        "max_cells": TITLE_MAX_TILES,
        "pal_slots": list(range(16)),
        "backdrop_k2ge": pals["title_bg"],
        "source_c": "build/gen_assets/title_screen_gfx.c",
        "tile_sha256": sha256_ints(st["title_tiles"] + st["title_map"]),
    }, title_im)

    # 8. SA1 Endings: Sky BG, Clouds BG, "A few days later", 21 OAM Sprites, 3 Dual-Plane Arts
    sky_im = render_scr_plane_rgba(
        pals["end_sky"], st["end_sky_tiles"], st["end_sky_map"], 20, 32,
        vram_base=1, pal_base=4, backdrop_k2ge=0x0000,
    )
    save_entry({
        "id": "endings/sky_bg",
        "group": "end_sky",
        "rel_path": "endings/sky_bg.png",
        "width": 160,
        "height": 256,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": len(st["end_sky_tiles"]) // 8,
        "max_cells": END_SKY_MAX_TILES,
        "pal_slots": list(range(4, 12)),
        "backdrop_k2ge": 0x0000,
        "source_c": "build/gen_assets/sa1_ending_gfx.c",
        "tile_sha256": sha256_ints(st["end_sky_tiles"] + st["end_sky_map"]),
    }, sky_im)

    clouds_im = render_scr_plane_rgba(
        [pals["end_clouds"]], st["end_clouds_tiles"], st["end_clouds_map"], 32, 16,
        vram_base=st["end_clouds_vram_base"], pal_base=0, backdrop_k2ge=None,
    )
    save_entry({
        "id": "endings/clouds_bg",
        "group": "end_clouds",
        "rel_path": "endings/clouds_bg.png",
        "width": 256,
        "height": 128,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": len(st["end_clouds_tiles"]) // 8,
        "max_cells": END_CLOUDS_MAX_TILES,
        "pal_slots": [0],
        "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in pals["end_clouds"][1:]]],
        "source_c": "build/gen_assets/sa1_ending_gfx.c",
        "tile_sha256": sha256_ints(st["end_clouds_tiles"] + st["end_clouds_map"]),
    }, clouds_im)

    fd_im = render_indexed_grid_rgba(st["end_few_days_tiles"], 14, 2, pals["end_few_days"])
    save_entry({
        "id": "endings/few_days_later",
        "group": "end_few_days",
        "rel_path": "endings/few_days_later.png",
        "width": 112,
        "height": 16,
        "origin_x": 0,
        "origin_y": 0,
        "cell_count": 28,
        "max_cells": 28,
        "pal_slots": [0],
        "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in pals["end_few_days"][1:]]],
        "source_c": "build/gen_assets/sa1_ending_gfx.c",
        "tile_sha256": sha256_ints(st["end_few_days_tiles"]),
    }, fd_im)

    for sid, cells in enumerate(st["end_spr_frames"]):
        short_name = st["end_spr_names"].get(sid, f"SPR_{sid:02d}")
        allowed = list(END_SPR_ALLOWED_PALS.get(short_name, tuple(sorted({c["pal"] for c in cells}))))
        im, ox, oy = render_cells_rgba(cells, pals["end_spr"])
        max_c = min(32, max(len(cells) + 4, 8))
        save_entry({
            "id": f"endings/spr_{sid:02d}_{short_name.lower()}",
            "group": "end_spr",
            "spr_id": sid,
            "macro": f"END_SPR_{short_name}",
            "rel_path": f"endings/spr_{sid:02d}_{short_name.lower()}.png",
            "width": im.width,
            "height": im.height,
            "origin_x": ox,
            "origin_y": oy,
            "cell_count": len(cells),
            "max_cells": max_c,
            "pal_slots": allowed,
            "pal_rgbs": [[list(k2ge_to_rgb8(c)) for c in pals["end_spr"][ps][1:]] for ps in allowed],
            "source_c": "build/gen_assets/sa1_ending_gfx.c",
            "tile_sha256": cells_digest(cells),
        }, im)

    for ak in END_ART_KEYS:
        art = st["end_arts"][ak]
        aim = render_dual_plane_art_rgba(
            pals[f"end_art_{ak}_s1"], pals[f"end_art_{ak}_s2"],
            art["tiles"], art["s1_map"], art["s2_map"], pals[f"end_art_{ak}_bg"],
        )
        save_entry({
            "id": f"endings/art_{ak}",
            "group": "end_art",
            "art_key": ak,
            "rel_path": f"endings/art_{ak}.png",
            "width": 160,
            "height": 120,
            "origin_x": 0,
            "origin_y": 0,
            "cell_count": len(art["tiles"]) // 8,
            "max_cells": END_ART_MAX_TILES,
            "pal_slots": list(range(16)),
            "backdrop_k2ge": pals[f"end_art_{ak}_bg"],
            "source_c": "build/gen_assets/sa1_ending_gfx.c",
            "tile_sha256": sha256_ints(art["tiles"] + art["s1_map"] + art["s2_map"]),
        }, aim)

    SPRITES_DIR.mkdir(parents=True, exist_ok=True)
    manifest = {
        "schema_version": 1,
        "total_sprites": len(entries),
        "sprites": entries,
    }
    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"[sprite_studio] Exported {written}/{len(entries)} sprites -> {SPRITES_DIR}")
    print(f"[sprite_studio] Wrote manifest ({len(entries)} entries) -> {MANIFEST_PATH}")
    return 0


# ---------------------------------------------------------------------------
# Patchers & Override Persistence (Used by --import AND by extract_*.py hooks)
# ---------------------------------------------------------------------------

def patch_nghz_gfx_tables(
    sonic_overrides: Dict[int, List[Dict[str, Any]]],
    ring_overrides: Dict[int, List[int]],
) -> None:
    if not sonic_overrides and not ring_overrides:
        return
    gfx_h = NGHZ_GFX_H.read_text(encoding="utf-8")
    gfx_c = NGHZ_GFX_C.read_text(encoding="utf-8")

    if sonic_overrides:
        s_start = parse_c_int_array(gfx_c, "g_nghz1_sonic_frame_start")
        s_count = parse_c_int_array(gfx_c, "g_nghz1_sonic_frame_count")
        s_dx = parse_c_int_array(gfx_c, "g_nghz1_sonic_cell_dx")
        s_dy = parse_c_int_array(gfx_c, "g_nghz1_sonic_cell_dy")
        s_pal = parse_c_int_array(gfx_c, "g_nghz1_sonic_cell_pal")
        s_tiles = parse_c_int_array(gfx_c, "g_nghz1_sonic_tiles")

        frames: List[List[Dict[str, Any]]] = []
        for fi in range(len(s_start)):
            st_i, cnt = s_start[fi], s_count[fi]
            frames.append([
                {
                    "dx": s_dx[st_i + k],
                    "dy": s_dy[st_i + k],
                    "pal": s_pal[st_i + k],
                    "words": s_tiles[(st_i + k) * 8 : (st_i + k + 1) * 8],
                }
                for k in range(cnt)
            ])
        for fi, cells in sonic_overrides.items():
            frames[fi] = cells

        new_start, new_count, new_dx, new_dy, new_pal, new_tiles = [], [], [], [], [], []
        for cells in frames:
            new_start.append(len(new_dx))
            new_count.append(len(cells))
            for c in cells:
                new_dx.append(c["dx"])
                new_dy.append(c["dy"])
                new_pal.append(c["pal"])
                new_tiles.extend(c["words"])

        gfx_c = replace_c_array(gfx_c, "sn_u16", "g_nghz1_sonic_frame_start", new_start, "u16", 16)
        gfx_c = replace_c_array(gfx_c, "sn_u8", "g_nghz1_sonic_frame_count", new_count, "u8", 16)
        gfx_c = replace_c_array(gfx_c, "sn_s8", "g_nghz1_sonic_cell_dx", new_dx, "s8", 16)
        gfx_c = replace_c_array(gfx_c, "sn_s8", "g_nghz1_sonic_cell_dy", new_dy, "s8", 16)
        gfx_c = replace_c_array(gfx_c, "sn_u8", "g_nghz1_sonic_cell_pal", new_pal, "u8", 16)
        gfx_c = replace_c_array(gfx_c, "sn_u16", "g_nghz1_sonic_tiles", new_tiles, "hex16", 8)

        gfx_h = replace_h_extern_len(gfx_h, "sn_s8", "g_nghz1_sonic_cell_dx", len(new_dx))
        gfx_h = replace_h_extern_len(gfx_h, "sn_s8", "g_nghz1_sonic_cell_dy", len(new_dy))
        gfx_h = replace_h_extern_len(gfx_h, "sn_u8", "g_nghz1_sonic_cell_pal", len(new_pal))
        gfx_h = replace_h_extern_len(gfx_h, "sn_u16", "g_nghz1_sonic_tiles", len(new_tiles))
        max_cells = max(new_count)
        gfx_h = replace_h_define(gfx_h, "NGHZ1_SONIC_MAX_CELLS", max_cells, True)

    if ring_overrides:
        ring_tiles = parse_c_int_array(gfx_c, "g_nghz1_ring_tiles")
        for rf, rw in ring_overrides.items():
            ring_tiles[rf * 32 : (rf + 1) * 32] = rw
        gfx_c = replace_c_array(gfx_c, "sn_u16", "g_nghz1_ring_tiles", ring_tiles, "hex16", 8)

    NGHZ_GFX_H.write_text(gfx_h, encoding="utf-8", newline="\n")
    NGHZ_GFX_C.write_text(gfx_c, encoding="utf-8", newline="\n")


def patch_nghz_ent_tables(obj_overrides: Dict[int, List[Dict[str, Any]]]) -> None:
    if not obj_overrides:
        return
    ent_h = NGHZ_ENT_H.read_text(encoding="utf-8")
    ent_c = NGHZ_ENT_C.read_text(encoding="utf-8")

    o_start = parse_c_int_array(ent_c, "g_nghz1_obj_frame_start")
    o_count = parse_c_int_array(ent_c, "g_nghz1_obj_frame_count")
    o_dx = parse_c_int_array(ent_c, "g_nghz1_obj_cell_dx")
    o_dy = parse_c_int_array(ent_c, "g_nghz1_obj_cell_dy")
    o_pal = parse_c_int_array(ent_c, "g_nghz1_obj_cell_pal")
    o_tiles = parse_c_int_array(ent_c, "g_nghz1_obj_tiles")

    frames: List[List[Dict[str, Any]]] = []
    for sid in range(len(o_start)):
        st_i, cnt = o_start[sid], o_count[sid]
        frames.append([
            {
                "dx": o_dx[st_i + k],
                "dy": o_dy[st_i + k],
                "pal": o_pal[st_i + k],
                "words": o_tiles[(st_i + k) * 8 : (st_i + k + 1) * 8],
            }
            for k in range(cnt)
        ])
    for sid, cells in obj_overrides.items():
        frames[sid] = cells

    new_start, new_count, new_dx, new_dy, new_pal, new_tiles = [], [], [], [], [], []
    for cells in frames:
        new_start.append(len(new_dx))
        new_count.append(len(cells))
        for c in cells:
            new_dx.append(c["dx"])
            new_dy.append(c["dy"])
            new_pal.append(c["pal"])
            new_tiles.extend(c["words"])

    ent_c = replace_c_array(ent_c, "sn_u16", "g_nghz1_obj_frame_start", new_start, "u16", 16)
    ent_c = replace_c_array(ent_c, "sn_u8", "g_nghz1_obj_frame_count", new_count, "u8", 16)
    ent_c = replace_c_array(ent_c, "sn_s8", "g_nghz1_obj_cell_dx", new_dx, "s8", 16)
    ent_c = replace_c_array(ent_c, "sn_s8", "g_nghz1_obj_cell_dy", new_dy, "s8", 16)
    ent_c = replace_c_array(ent_c, "sn_u8", "g_nghz1_obj_cell_pal", new_pal, "u8", 16)
    ent_c = replace_c_array(ent_c, "sn_u16", "g_nghz1_obj_tiles", new_tiles, "hex16", 8)

    ent_h = replace_h_extern_len(ent_h, "sn_s8", "g_nghz1_obj_cell_dx", len(new_dx))
    ent_h = replace_h_extern_len(ent_h, "sn_s8", "g_nghz1_obj_cell_dy", len(new_dy))
    ent_h = replace_h_extern_len(ent_h, "sn_u8", "g_nghz1_obj_cell_pal", len(new_pal))
    ent_h = replace_h_extern_len(ent_h, "sn_u16", "g_nghz1_obj_tiles", len(new_tiles))

    NGHZ_ENT_H.write_text(ent_h, encoding="utf-8", newline="\n")
    NGHZ_ENT_C.write_text(ent_c, encoding="utf-8", newline="\n")


def patch_boss_xtra_scr1(tiles_words: List[int], map_entries: List[int]) -> None:
    xtra_h = BOSS_XTRA_H.read_text(encoding="utf-8")
    xtra_c = BOSS_XTRA_C.read_text(encoding="utf-8")
    tile_count = len(tiles_words) // 8
    xtra_c = replace_c_array(xtra_c, "sn_u16", "g_boss_xtra_scr1_tiles", tiles_words, "hex16", 8)
    xtra_c = replace_c_array(xtra_c, "sn_u16", "g_boss_xtra_scr1_map", map_entries, "hex16", 9)
    xtra_h = replace_h_define(xtra_h, "BOSS_XTRA_SCR1_TILE_COUNT", tile_count, True)
    xtra_h = replace_h_extern_len(xtra_h, "sn_u16", "g_boss_xtra_scr1_tiles", len(tiles_words))
    BOSS_XTRA_H.write_text(xtra_h, encoding="utf-8", newline="\n")
    BOSS_XTRA_C.write_text(xtra_c, encoding="utf-8", newline="\n")


def render_boss3_pipes_scr1(
    pal4: Tuple[int, int, int, int],
    tiles_words: List[int],
    h_map: List[int],
    v_map: List[int],
    vram_base: int,
) -> Image.Image:
    """Render CPZ Act 2 Boss 3 SCR1 pipes (top 56x32 H pipe, bottom-left 32x56 V pipe)."""
    im = Image.new("RGBA", (56, 88), (0, 0, 0, 0))
    px = im.load()
    lut = [None] + [k2ge_to_rgb8(c) for c in pal4[1:]]

    def draw_map(entries: List[int], tw: int, th: int, oy_px: int) -> None:
        for ty in range(th):
            for tx in range(tw):
                e = entries[ty * tw + tx]
                if e == 0:
                    continue
                vram_tid = (e & 0xFF) | (((e >> 8) & 1) << 8)
                tid = vram_tid - vram_base
                hf = (e >> 15) & 1
                vf = (e >> 14) & 1
                if tid < 0 or (tid + 1) * 8 > len(tiles_words):
                    continue
                w8 = tiles_words[tid * 8 : (tid + 1) * 8]
                for r in range(8):
                    sr = (7 - r) if vf else r
                    word = w8[sr]
                    for c in range(8):
                        sc = (7 - c) if hf else c
                        ci = (word >> (14 - sc * 2)) & 3
                        if ci != 0:
                            px[tx * 8 + c, oy_px + ty * 8 + r] = (*lut[ci], 255)

    draw_map(h_map, 7, 4, 0)
    draw_map(v_map, 4, 7, 32)
    return im


def encode_boss3_pipes_scr1(
    im: Image.Image,
    pal4: Tuple[int, int, int, int],
    vram_base: int,
    pal_slot: int,
    quantize: bool,
    label: str,
) -> Tuple[List[int], List[int], List[int]]:
    """Encode a 56x88 RGBA sheet back into deduplicated Boss 3 SCR1 pipe tiles + H/V maps."""
    if im.size != (56, 88):
        raise ValueError(f"{label}: expected 56x88 RGBA PNG, got {im.size[0]}x{im.size[1]}")
    rgba = im.convert("RGBA")
    px = rgba.load()
    lut = [k2ge_to_rgb8(c) for c in pal4[1:]]

    def flip_idx(idx64: Tuple[int, ...], hf: int, vf: int) -> Tuple[int, ...]:
        out = [0] * 64
        for r in range(8):
            sr = (7 - r) if vf else r
            for c in range(8):
                sc = (7 - c) if hf else c
                out[r * 8 + c] = idx64[sr * 8 + sc]
        return tuple(out)

    uniq_tiles: List[Tuple[int, ...]] = []
    lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}

    def encode_region(tw: int, th: int, oy_px: int) -> List[int]:
        entries: List[int] = []
        for ty in range(th):
            for tx in range(tw):
                idx = [0] * 64
                for r in range(8):
                    for c in range(8):
                        r8, g8, b8, a8 = px[tx * 8 + c, oy_px + ty * 8 + r]
                        if a8 < 128:
                            continue
                        rgb = (r8, g8, b8)
                        ci = -1
                        for j, prgb in enumerate(lut, start=1):
                            if rgb == prgb:
                                ci = j
                                break
                        if ci < 0:
                            if not quantize:
                                raise ValueError(
                                    f"{label}: pixel ({tx*8+c},{oy_px+ty*8+r}) RGB {rgb} not in CPZ SCR1 PAL {pal_slot}"
                                )
                            best_j, best_d = 1, 10**9
                            for j, prgb in enumerate(lut, start=1):
                                d = (r8 - prgb[0]) ** 2 * 2 + (g8 - prgb[1]) ** 2 * 4 + (b8 - prgb[2]) ** 2 * 3
                                if d < best_d:
                                    best_d, best_j = d, j
                            ci = best_j
                        idx[r * 8 + c] = ci
                t = tuple(idx)
                if all(v == 0 for v in t):
                    entries.append(0)
                    continue
                hit = lookup.get(t)
                if hit is None:
                    tid = len(uniq_tiles)
                    if tid >= BOSS3_PIPE_MAX_TILES:
                        raise ValueError(
                            f"{label}: Boss 3 SCR1 pipe tiles ({tid + 1}) exceed max ({BOSS3_PIPE_MAX_TILES})"
                        )
                    uniq_tiles.append(t)
                    for hf in (0, 1):
                        for vf in (0, 1):
                            ft = flip_idx(t, hf, vf)
                            if ft not in lookup:
                                lookup[ft] = (tid, hf, vf)
                    tid, hf, vf = tid, 0, 0
                else:
                    tid, hf, vf = hit
                vram_tid = vram_base + tid
                entry = (
                    (vram_tid & 0xFF)
                    | ((hf & 1) << 15)
                    | ((vf & 1) << 14)
                    | ((pal_slot & 0xF) << 9)
                    | (((vram_tid >> 8) & 1) << 8)
                )
                entries.append(entry)
        return entries

    h_map = encode_region(7, 4, 0)
    v_map = encode_region(4, 7, 32)
    flat_words: List[int] = []
    for t in uniq_tiles:
        flat_words.extend(encode_tile_words(t))
    return flat_words, h_map, v_map


def patch_cpz_boss3_pipes(tiles_words: List[int], h_map: List[int], v_map: List[int]) -> None:
    cpz2_h = CPZ2_GFX_H.read_text(encoding="utf-8")
    cpz2_c = CPZ2_GFX_C.read_text(encoding="utf-8")
    tile_count = len(tiles_words) // 8
    cpz2_c = replace_c_array(cpz2_c, "sn_u16", "g_cpz_act2_boss3_pipe_tiles", tiles_words, "hex16", 16)
    cpz2_c = replace_c_array(cpz2_c, "sn_u16", "g_cpz_act2_boss3_pipe_h_map", h_map, "hex16", 16)
    cpz2_c = replace_c_array(cpz2_c, "sn_u16", "g_cpz_act2_boss3_pipe_v_map", v_map, "hex16", 16)
    cpz2_h = replace_h_define(cpz2_h, "CPZ2_BOSS3_PIPE_TILE_COUNT", tile_count, True)
    cpz2_h = replace_h_extern_len(cpz2_h, "sn_u16", "g_cpz_act2_boss3_pipe_tiles", len(tiles_words))
    CPZ2_GFX_H.write_text(cpz2_h, encoding="utf-8", newline="\n")
    CPZ2_GFX_C.write_text(cpz2_c, encoding="utf-8", newline="\n")


def patch_sa1_menu_tables(
    char_overrides: Dict[int, List[int]],
    emerald_override: Optional[List[int]],
    banner_overrides: Dict[int, List[Tuple[int, ...]]],
) -> None:
    if not char_overrides and emerald_override is None and not banner_overrides:
        return
    menu_h = SA1_MENU_H.read_text(encoding="utf-8")
    menu_c = SA1_MENU_C.read_text(encoding="utf-8")

    if char_overrides:
        ctiles = parse_c_int_array(menu_c, "g_sa1_menu_char_tiles")
        for ci, cw in char_overrides.items():
            ctiles[ci * 96 : (ci + 1) * 96] = cw
        menu_c = replace_c_array(menu_c, "sn_u16", "g_sa1_menu_char_tiles", ctiles, "hex16", 16)

    if emerald_override is not None:
        menu_c = replace_c_array(menu_c, "sn_u16", "g_sa1_menu_emerald_tile", emerald_override, "hex16", 8)

    if banner_overrides:
        cur_btiles = parse_c_int_array(menu_c, "g_sa1_menu_banner_tiles")
        cur_bmaps = parse_c_int_array(menu_c, "g_sa1_menu_banner_maps")
        all_banners: List[List[Tuple[int, ...]]] = []
        for bi in range(len(BANNER_NAMES)):
            if bi in banner_overrides:
                all_banners.append(banner_overrides[bi])
            else:
                bmap = cur_bmaps[bi * 36 : (bi + 1) * 36]
                tiles_36: List[Tuple[int, ...]] = []
                for tid in bmap:
                    if tid == 0:
                        tiles_36.append((0,) * 64)
                    else:
                        twords = cur_btiles[(tid - 1) * 8 : tid * 8]
                        tiles_36.append(tuple(decode_tile_words(twords)))
                all_banners.append(tiles_36)

        uniq: List[Tuple[int, ...]] = []
        lookup: Dict[Tuple[int, ...], int] = {}
        new_maps: List[int] = []
        for tiles_36 in all_banners:
            for t in tiles_36:
                if all(v == 0 for v in t):
                    new_maps.append(0)
                else:
                    uid = lookup.get(t)
                    if uid is None:
                        uid = len(uniq)
                        if uid + 1 > BANNER_MAX_TILES:
                            raise ValueError(
                                f"menus/banner_*: unique banner tiles ({uid+1}) exceeds budget ({BANNER_MAX_TILES})"
                            )
                        uniq.append(t)
                        lookup[t] = uid
                    new_maps.append(uid + 1)
        new_words = [w for t in uniq for w in encode_tile_words(t)]
        menu_c = replace_c_array(menu_c, "sn_u16", "g_sa1_menu_banner_tiles", new_words, "hex16", 16)
        menu_c = replace_c_array(menu_c, "sn_u16", "g_sa1_menu_banner_maps", new_maps, "hex16", 18)
        menu_h = replace_h_define(menu_h, "SA1_MENU_BANNER_TILES", len(uniq), True)
        menu_h = replace_h_extern_len(menu_h, "sn_u16", "g_sa1_menu_banner_tiles", len(new_words))

    SA1_MENU_H.write_text(menu_h, encoding="utf-8", newline="\n")
    SA1_MENU_C.write_text(menu_c, encoding="utf-8", newline="\n")


def patch_char_gfx_tables(
    char_name: str,
    frame_overrides: Dict[int, List[Dict[str, Any]]],
    life_override: Optional[List[List[int]]],
) -> None:
    if not frame_overrides and life_override is None:
        return
    cfg = CHAR_GFX_REGISTRY[char_name]
    h_path, c_path = cfg["h_path"], cfg["c_path"]
    pfx, mpfx = cfg["prefix"], cfg["macro_prefix"]
    gh = h_path.read_text(encoding="utf-8")
    gc = c_path.read_text(encoding="utf-8")

    if frame_overrides:
        c_start = parse_c_int_array(gc, f"{pfx}_frame_start")
        c_count = parse_c_int_array(gc, f"{pfx}_frame_count")
        c_dx = parse_c_int_array(gc, f"{pfx}_cell_dx")
        c_dy = parse_c_int_array(gc, f"{pfx}_cell_dy")
        c_pal = parse_c_int_array(gc, f"{pfx}_cell_pal")
        c_tiles = parse_c_int_array(gc, f"{pfx}_tiles")

        frames: List[List[Dict[str, Any]]] = []
        for fi in range(len(c_start)):
            st_i, cnt = c_start[fi], c_count[fi]
            frames.append([
                {
                    "dx": c_dx[st_i + k],
                    "dy": c_dy[st_i + k],
                    "pal": c_pal[st_i + k],
                    "words": c_tiles[(st_i + k) * 8 : (st_i + k + 1) * 8],
                }
                for k in range(cnt)
            ])
        for fi, cells in frame_overrides.items():
            frames[fi] = cells

        new_start, new_count, new_dx, new_dy, new_pal, new_tiles = [], [], [], [], [], []
        for cells in frames:
            new_start.append(len(new_dx))
            new_count.append(len(cells))
            for c in cells:
                new_dx.append(c["dx"])
                new_dy.append(c["dy"])
                new_pal.append(c["pal"])
                new_tiles.extend(c["words"])

        gc = replace_c_array(gc, "sn_u16", f"{pfx}_frame_start", new_start, "u16", 16)
        gc = replace_c_array(gc, "sn_u8", f"{pfx}_frame_count", new_count, "u8", 16)
        gc = replace_c_array(gc, "sn_s8", f"{pfx}_cell_dx", new_dx, "s8", 16)
        gc = replace_c_array(gc, "sn_s8", f"{pfx}_cell_dy", new_dy, "s8", 16)
        gc = replace_c_array(gc, "sn_u8", f"{pfx}_cell_pal", new_pal, "u8", 16)
        gc = replace_c_array(gc, "sn_u16", f"{pfx}_tiles", new_tiles, "hex16", 8)

        gh = replace_h_define(gh, f"{mpfx}_MAX_CELLS", max(new_count), True)
        gh = replace_h_define(gh, f"{mpfx}_TOTAL_CELLS", len(new_dx), True)
        gh = replace_h_define(gh, f"{mpfx}_TOTAL_WORDS", len(new_tiles), True)
        gh = replace_h_extern_len(gh, "sn_s8", f"{pfx}_cell_dx", len(new_dx))
        gh = replace_h_extern_len(gh, "sn_s8", f"{pfx}_cell_dy", len(new_dy))
        gh = replace_h_extern_len(gh, "sn_u8", f"{pfx}_cell_pal", len(new_pal))
        gh = replace_h_extern_len(gh, "sn_u16", f"{pfx}_tiles", len(new_tiles))

    if life_override is not None:
        flat_life = [w for t in life_override for w in t]
        gc = replace_c_array(gc, "sn_u16", cfg["life_icon_array"], flat_life, "hex16", 8)

    h_path.write_text(gh, encoding="utf-8", newline="\n")
    c_path.write_text(gc, encoding="utf-8", newline="\n")


def patch_title_screen_gfx(tiles_words: List[int], map_entries: List[int]) -> None:
    th = TITLE_GFX_H.read_text(encoding="utf-8")
    tc = TITLE_GFX_C.read_text(encoding="utf-8")
    tile_count = len(tiles_words) // 8
    tc = replace_c_array(tc, "sn_u16", "g_title_gfx_tiles", tiles_words, "hex16", 16)
    tc = replace_c_array(tc, "sn_u16", "g_title_gfx_map", map_entries, "hex16", 16)
    th = replace_h_define(th, "TITLE_GFX_TILE_COUNT", tile_count, True)
    th = replace_h_extern_len(th, "sn_u16", "g_title_gfx_tiles", len(tiles_words))
    TITLE_GFX_H.write_text(th, encoding="utf-8", newline="\n")
    TITLE_GFX_C.write_text(tc, encoding="utf-8", newline="\n")


def patch_sa1_ending_gfx(
    sky_ov: Optional[Tuple[List[int], List[int]]],
    clouds_ov: Optional[Tuple[List[int], List[int]]],
    few_days_ov: Optional[List[int]],
    spr_ov: Dict[int, List[Dict[str, Any]]],
    art_ov: Dict[str, Tuple[List[int], List[int], List[int]]],
) -> None:
    if not (sky_ov or clouds_ov or few_days_ov is not None or spr_ov or art_ov):
        return
    eh = ENDING_GFX_H.read_text(encoding="utf-8")
    ec = ENDING_GFX_C.read_text(encoding="utf-8")

    if sky_ov is not None:
        tiles_w, map_e = sky_ov
        ec = replace_c_array(ec, "sn_u16", "g_end_sky_tiles", tiles_w, "hex16", 16)
        ec = replace_c_array(ec, "sn_u16", "g_end_sky_map", map_e, "hex16", 20)
        eh = replace_h_define(eh, "END_SKY_TILE_COUNT", len(tiles_w) // 8, True)
        eh = replace_h_extern_len(eh, "sn_u16", "g_end_sky_tiles", len(tiles_w))

    if clouds_ov is not None:
        tiles_w, map_e = clouds_ov
        ec = replace_c_array(ec, "sn_u16", "g_end_clouds_tiles", tiles_w, "hex16", 16)
        ec = replace_c_array(ec, "sn_u16", "g_end_clouds_map", map_e, "hex16", 16)
        eh = replace_h_define(eh, "END_CLOUDS_TILE_COUNT", len(tiles_w) // 8, True)
        eh = replace_h_extern_len(eh, "sn_u16", "g_end_clouds_tiles", len(tiles_w))

    if few_days_ov is not None:
        ec = replace_c_array(ec, "sn_u16", "g_end_few_days_tiles", few_days_ov, "hex16", 16)

    if spr_ov:
        es_start = parse_c_int_array(ec, "g_end_spr_frame_start")
        es_count = parse_c_int_array(ec, "g_end_spr_frame_count")
        es_dx = parse_c_int_array(ec, "g_end_spr_cell_dx")
        es_dy = parse_c_int_array(ec, "g_end_spr_cell_dy")
        es_pal = parse_c_int_array(ec, "g_end_spr_cell_pal")
        es_tiles = parse_c_int_array(ec, "g_end_spr_tiles")

        frames: List[List[Dict[str, Any]]] = []
        for sid in range(len(es_start)):
            st_i, cnt = es_start[sid], es_count[sid]
            frames.append([
                {
                    "dx": es_dx[st_i + k],
                    "dy": es_dy[st_i + k],
                    "pal": es_pal[st_i + k],
                    "words": es_tiles[(st_i + k) * 8 : (st_i + k + 1) * 8],
                }
                for k in range(cnt)
            ])
        for sid, cells in spr_ov.items():
            frames[sid] = cells

        new_start, new_count, new_dx, new_dy, new_pal, new_tiles = [], [], [], [], [], []
        for cells in frames:
            new_start.append(len(new_dx))
            new_count.append(len(cells))
            for c in cells:
                new_dx.append(c["dx"])
                new_dy.append(c["dy"])
                new_pal.append(c["pal"])
                new_tiles.extend(c["words"])

        for ci in range(4):
            pilot_i = 3 if ci == 0 else 2
            cbase = 9 + ci * 3
            res_tiles = (
                new_count[0] + new_count[1] + new_count[8] + new_count[pilot_i]
                + new_count[cbase] + new_count[cbase + 1] + new_count[cbase + 2]
            )
            if res_tiles > END_SPR_MAX_TOTAL_TILES:
                raise ValueError(
                    f"endings/spr_*: char {ci} resident ending OAM tiles ({res_tiles}) exceeds K2GE VRAM budget "
                    f"({END_SPR_MAX_TOTAL_TILES}, VRAM 256..438)"
                )

        ec = replace_c_array(ec, "sn_u16", "g_end_spr_tiles", new_tiles, "hex16", 16)
        ec = replace_c_array(ec, "sn_u16", "g_end_spr_frame_start", new_start, "u16", 16)
        ec = replace_c_array(ec, "sn_u8", "g_end_spr_frame_count", new_count, "u8", 16)
        ec = replace_c_array(ec, "sn_s8", "g_end_spr_cell_dx", new_dx, "s8", 16)
        ec = replace_c_array(ec, "sn_s8", "g_end_spr_cell_dy", new_dy, "s8", 16)
        ec = replace_c_array(ec, "sn_u8", "g_end_spr_cell_pal", new_pal, "u8", 16)

        eh = replace_h_define(eh, "END_SPR_TOTAL_TILES", len(new_dx), True)
        eh = replace_h_extern_len(eh, "sn_u16", "g_end_spr_tiles", len(new_tiles))
        eh = replace_h_extern_len(eh, "sn_s8", "g_end_spr_cell_dx", len(new_dx))
        eh = replace_h_extern_len(eh, "sn_s8", "g_end_spr_cell_dy", len(new_dy))
        eh = replace_h_extern_len(eh, "sn_u8", "g_end_spr_cell_pal", len(new_pal))

    for ak, (tiles_w, s1_map, s2_map) in art_ov.items():
        ec = replace_c_array(ec, "sn_u16", f"g_end_art_{ak}_tiles", tiles_w, "hex16", 16)
        ec = replace_c_array(ec, "sn_u16", f"g_end_art_{ak}_s1_map", s1_map, "hex16", 20)
        ec = replace_c_array(ec, "sn_u16", f"g_end_art_{ak}_s2_map", s2_map, "hex16", 20)
        eh = replace_h_define(eh, f"END_ART_{ak.upper()}_TILES", len(tiles_w) // 8, True)
        eh = replace_h_extern_len(eh, "sn_u16", f"g_end_art_{ak}_tiles", len(tiles_w))

    ENDING_GFX_H.write_text(eh, encoding="utf-8", newline="\n")
    ENDING_GFX_C.write_text(ec, encoding="utf-8", newline="\n")


def patch_life_icon(tiles: List[List[int]], array_name: str = "g_sonic_life_icon_tiles") -> None:
    gfx_c = NGHZ_GFX_C.read_text(encoding="utf-8")
    flat = [w for t in tiles for w in t]
    if len(flat) != 40:
        raise RuntimeError(f"Expected 40 words for {array_name}, got {len(flat)}")
    gfx_c = replace_c_array(gfx_c, "sn_u16", array_name, flat, "hex16", 8)
    NGHZ_GFX_C.write_text(gfx_c, encoding="utf-8", newline="\n")


def load_saved_overrides() -> Dict[str, Any]:
    if not OVERRIDES_PATH.is_file():
        return {}
    return json.loads(OVERRIDES_PATH.read_text(encoding="utf-8"))


def save_overrides(ov: Dict[str, Any]) -> None:
    if not ov:
        if OVERRIDES_PATH.is_file():
            OVERRIDES_PATH.unlink()
        return
    SPRITES_DIR.mkdir(parents=True, exist_ok=True)
    OVERRIDES_PATH.write_text(json.dumps(ov, indent=2) + "\n", encoding="utf-8", newline="\n")


def apply_saved_overrides(
    targets: Sequence[str] = (
        "nghz_gfx", "nghz_ent", "boss_xtra", "cpz_boss3", "sa1_menu", "hud_life",
        "knuckles_gfx", "tails_gfx", "amy_gfx", "title_gfx", "sa1_ending",
    )
) -> int:
    """Re-apply any local user edits stored in assets/sprites/overrides.json after re-extraction."""
    ov = load_saved_overrides()
    if not ov:
        return 0
    applied = 0
    if "nghz_gfx" in targets:
        s_ov = {int(k): v for k, v in ov.get("sonic", {}).items()}
        r_ov = {int(k): v for k, v in ov.get("hud_ring", {}).items()}
        if s_ov or r_ov:
            patch_nghz_gfx_tables(s_ov, r_ov)
            applied += len(s_ov) + len(r_ov)
    if "nghz_ent" in targets:
        o_ov = {int(k): v for k, v in ov.get("obj_spr", {}).items()}
        if o_ov:
            patch_nghz_ent_tables(o_ov)
            applied += len(o_ov)
    if "boss_xtra" in targets and "boss_xtra_scr1" in ov:
        bx = ov["boss_xtra_scr1"]
        patch_boss_xtra_scr1(bx["tiles"], bx["map"])
        applied += 1
    if "cpz_boss3" in targets and "cpz_boss3" in ov:
        b3 = ov["cpz_boss3"]
        patch_cpz_boss3_pipes(b3["tiles"], b3["h_map"], b3["v_map"])
        applied += 1
    if "sa1_menu" in targets:
        c_ov = {int(k): v for k, v in ov.get("menu_char", {}).items()}
        e_ov = ov.get("menu_emerald")
        b_ov = {int(k): [tuple(t) for t in v] for k, v in ov.get("menu_banner", {}).items()}
        if c_ov or e_ov is not None or b_ov:
            patch_sa1_menu_tables(c_ov, e_ov, b_ov)
            applied += len(c_ov) + (1 if e_ov is not None else 0) + len(b_ov)
    if "hud_life" in targets and "hud_life" in ov:
        patch_life_icon(ov["hud_life"])
        applied += 1
    for cname in CHAR_GFX_REGISTRY:
        tkey = f"{cname}_gfx"
        if tkey in targets:
            cf_ov = {int(k): v for k, v in ov.get(f"char_{cname}", {}).items()}
            cl_ov = ov.get(f"hud_life_{cname}")
            if cf_ov or cl_ov is not None:
                patch_char_gfx_tables(cname, cf_ov, cl_ov)
                applied += len(cf_ov) + (1 if cl_ov is not None else 0)
    if "title_gfx" in targets and "title_scr1" in ov:
        ts = ov["title_scr1"]
        patch_title_screen_gfx(ts["tiles"], ts["map"])
        applied += 1
    if "sa1_ending" in targets:
        sky_d = ov.get("end_sky")
        clouds_d = ov.get("end_clouds")
        fd_d = ov.get("end_few_days")
        spr_d = {int(k): v for k, v in ov.get("end_spr", {}).items()}
        art_d = {
            ak: (v["tiles"], v["s1_map"], v["s2_map"])
            for ak, v in ov.get("end_art", {}).items()
        }
        if sky_d or clouds_d or fd_d is not None or spr_d or art_d:
            patch_sa1_ending_gfx(
                (sky_d["tiles"], sky_d["map"]) if sky_d else None,
                (clouds_d["tiles"], clouds_d["map"]) if clouds_d else None,
                fd_d,
                spr_d,
                art_d,
            )
            applied += (
                (1 if sky_d else 0)
                + (1 if clouds_d else 0)
                + (1 if fd_d is not None else 0)
                + len(spr_d)
                + len(art_d)
            )
    if applied:
        print(f"[sprite_studio] Re-applied {applied} saved sprite override(s) from {OVERRIDES_PATH.name}")
    return applied


# ---------------------------------------------------------------------------
# Check & Import Commands
# ---------------------------------------------------------------------------

def cmd_check_or_import(
    do_import: bool,
    only: Optional[str] = None,
    force_all: bool = False,
    quantize: bool = False,
    strict_roundtrip: bool = False,
) -> int:
    if not MANIFEST_PATH.is_file():
        print(f"[ERROR] Missing {MANIFEST_PATH}. Run 'python tools/sprite_studio.py --export' first.", file=sys.stderr)
        return 1

    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    st = load_workspace_state()
    pals = st["pals"]

    sonic_ov: Dict[int, List[Dict[str, Any]]] = {}
    ring_ov: Dict[int, List[int]] = {}
    obj_ov: Dict[int, List[Dict[str, Any]]] = {}
    xtra_ov: Optional[Tuple[List[int], List[int]]] = None
    b3_ov: Optional[Tuple[List[int], List[int], List[int]]] = None
    char_ov: Dict[int, List[int]] = {}
    emerald_ov: Optional[List[int]] = None
    banner_ov: Dict[int, List[Tuple[int, ...]]] = {}
    life_ov: Optional[List[List[int]]] = None
    char_frame_ov: Dict[str, Dict[int, List[Dict[str, Any]]]] = {}
    char_life_ov: Dict[str, List[List[int]]] = {}
    title_ov: Optional[Tuple[List[int], List[int]]] = None
    end_sky_ov: Optional[Tuple[List[int], List[int]]] = None
    end_clouds_ov: Optional[Tuple[List[int], List[int]]] = None
    end_few_days_ov: Optional[List[int]] = None
    end_spr_ov: Dict[int, List[Dict[str, Any]]] = {}
    end_art_ov: Dict[str, Tuple[List[int], List[int], List[int]]] = {}

    checked = 0
    changed = 0
    errors: List[str] = []

    for entry in manifest["sprites"]:
        eid = entry["id"]
        rel = entry["rel_path"]
        if not matches_pattern(eid, rel, only):
            continue
        png_path = SPRITES_DIR / rel
        if not png_path.is_file():
            continue
        checked += 1
        grp = entry["group"]
        try:
            im = Image.open(png_path)
            if grp in ("sonic", "super_sonic"):
                fi = int(entry["frame_index"])
                is_super = 69 <= fi <= 79
                pal0 = pals["super_a"] if is_super else pals["nghz"][0]
                pal1 = pals["super_b"] if is_super else pals["nghz"][1]
                orig_cells = st["sonic_frames"][fi]
                new_cells = encode_dual_layer_sonic(
                    im, orig_cells, int(entry["origin_x"]), int(entry["origin_y"]),
                    pal0, pal1, quantize, rel,
                )
                is_diff = cells_digest(new_cells) != cells_digest(orig_cells)
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs current C table")
                elif is_diff or force_all:
                    sonic_ov[fi] = new_cells
                    if is_diff:
                        changed += 1

            elif grp == "hud_life":
                new_tiles = encode_life_icon_rgba(im, pals["nghz"][0], pals["nghz"][1], quantize, rel)
                is_diff = new_tiles != st["life_tiles"]
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_sonic_life_icon_tiles")
                elif is_diff or force_all:
                    life_ov = new_tiles
                    if is_diff:
                        changed += 1

            elif grp == "hud_ring":
                rf = int(entry["frame_index"])
                t4 = encode_fixed_grid_rgba(im, 2, 2, pals["nghz"][2], quantize, rel)
                words = [w for t in t4 for w in encode_tile_words(t)]
                orig_w = st["ring_tiles"][rf * 32 : (rf + 1) * 32]
                is_diff = words != orig_w
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_nghz1_ring_tiles")
                elif is_diff or force_all:
                    ring_ov[rf] = words
                    if is_diff:
                        changed += 1

            elif grp == "obj_spr":
                sid = int(entry["spr_id"])
                orig_cells = st["obj_frames"][sid]
                pal_key = entry["pal_table"]
                pslots = [int(x) for x in entry["pal_slots"]]
                if len(pslots) >= 2:
                    new_cells = encode_multi_layer_obj(
                        im, orig_cells, int(entry["origin_x"]), int(entry["origin_y"]),
                        pslots, pals[pal_key], int(entry["max_cells"]), quantize, rel,
                    )
                else:
                    pal_slot = pslots[0]
                    pal_k2ge = pals[pal_key][pal_slot]
                    new_cells = encode_single_layer_obj(
                        im, orig_cells, int(entry["origin_x"]), int(entry["origin_y"]),
                        pal_slot, pal_k2ge, int(entry["max_cells"]), bool(entry.get("fixed_cells", False)),
                        quantize, rel,
                    )
                is_diff = cells_digest(new_cells) != cells_digest(orig_cells)
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_nghz1_obj_tiles")
                elif is_diff or force_all:
                    obj_ov[sid] = new_cells
                    if is_diff:
                        changed += 1

            elif grp == "boss_xtra_scr1":
                new_tiles, new_map = encode_boss_xtra_scr1(
                    im, pals["boss_xtra_scr1"], st["xtra_map"], quantize, rel,
                )
                is_diff = (new_tiles != st["xtra_tiles"]) or (new_map != st["xtra_map"])
                if strict_roundtrip and is_diff:
                    # Visual round-trip check (tile deduplication order may permute IDs identically)
                    im_a = render_boss_xtra_scr1(pals["boss_xtra_scr1"], st["xtra_tiles"], st["xtra_map"])
                    im_b = render_boss_xtra_scr1(pals["boss_xtra_scr1"], new_tiles, new_map)
                    if im_a.tobytes() != im_b.tobytes():
                        errors.append(f"{rel}: visual round-trip mismatch vs boss_xtra_scr1")
                elif is_diff or force_all:
                    xtra_ov = (new_tiles, new_map)
                    if is_diff:
                        changed += 1

            elif grp == "cpz_boss3":
                b3_pal = pals["cpz_scr1"][st["b3_pal_slot"]]
                new_tiles, new_h, new_v = encode_boss3_pipes_scr1(
                    im, b3_pal, st["b3_vram_base"], st["b3_pal_slot"], quantize, rel,
                )
                is_diff = (
                    new_tiles != st["b3_tiles"]
                    or new_h != st["b3_h_map"]
                    or new_v != st["b3_v_map"]
                )
                if strict_roundtrip and is_diff:
                    im_a = render_boss3_pipes_scr1(
                        b3_pal, st["b3_tiles"], st["b3_h_map"], st["b3_v_map"], st["b3_vram_base"]
                    )
                    im_b = render_boss3_pipes_scr1(
                        b3_pal, new_tiles, new_h, new_v, st["b3_vram_base"]
                    )
                    if im_a.tobytes() != im_b.tobytes():
                        errors.append(f"{rel}: visual round-trip mismatch vs cpz_boss3")
                elif is_diff or force_all:
                    b3_ov = (new_tiles, new_h, new_v)
                    if is_diff:
                        changed += 1

            elif grp == "menu_char":
                ci = int(entry["char_index"])
                t12 = encode_fixed_grid_rgba(im, 3, 4, pals["menu_chars"][ci], quantize, rel)
                words = [w for t in t12 for w in encode_tile_words(t)]
                orig_w = st["menu_char_tiles"][ci * 96 : (ci + 1) * 96]
                is_diff = words != orig_w
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_sa1_menu_char_tiles")
                elif is_diff or force_all:
                    char_ov[ci] = words
                    if is_diff:
                        changed += 1

            elif grp == "menu_emerald":
                em_pal = pals["menu_emeralds"][4]
                t1 = encode_fixed_grid_rgba(
                    im, 1, 1, em_pal, quantize, rel,
                    transparent_maps_to=1, allowed_indices=(1, 2, 3),
                )
                words = encode_tile_words(t1[0])
                is_diff = words != st["menu_em_tile"]
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_sa1_menu_emerald_tile")
                elif is_diff or force_all:
                    emerald_ov = words
                    if is_diff:
                        changed += 1

            elif grp == "menu_banner":
                bi = int(entry["banner_index"])
                bpal = pals["menu_banner"]
                t36 = encode_fixed_grid_rgba(im, 18, 2, bpal, quantize, rel)
                # Compare visually against current banner
                cur_bmap = st["menu_banner_maps"][bi * 36 : (bi + 1) * 36]
                orig_t36 = [
                    (0,) * 64 if tid == 0 else tuple(decode_tile_words(st["menu_banner_tiles"][(tid - 1) * 8 : tid * 8]))
                    for tid in cur_bmap
                ]
                is_diff = t36 != orig_t36
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_sa1_menu_banner_tiles")
                elif is_diff or force_all:
                    banner_ov[bi] = t36
                    if is_diff:
                        changed += 1

            elif grp == "char_frame":
                cname = entry["char_name"]
                cfg = CHAR_GFX_REGISTRY[cname]
                fi = int(entry["frame_index"])
                orig_cells = st["char_states"][cname]["frames"][fi]
                new_cells = encode_dual_layer_sonic(
                    im, orig_cells, int(entry["origin_x"]), int(entry["origin_y"]),
                    pals[cfg["pal_a_key"]], pals[cfg["pal_b_key"]], quantize, rel,
                )
                is_diff = cells_digest(new_cells) != cells_digest(orig_cells)
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs {cfg['source_c']}")
                elif is_diff or force_all:
                    char_frame_ov.setdefault(cname, {})[fi] = new_cells
                    if is_diff:
                        changed += 1

            elif grp == "char_life":
                cname = entry["char_name"]
                cfg = CHAR_GFX_REGISTRY[cname]
                new_tiles = encode_life_icon_rgba(
                    im, pals[cfg["pal_a_key"]], pals[cfg["pal_b_key"]], quantize, rel
                )
                is_diff = new_tiles != st["char_states"][cname]["life_tiles"]
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs {cfg['life_icon_array']}")
                elif is_diff or force_all:
                    char_life_ov[cname] = new_tiles
                    if is_diff:
                        changed += 1

            elif grp == "title_scr1":
                orig_im = render_scr_plane_rgba(
                    pals["title_scr1"], st["title_tiles"], st["title_map"], 20, 19,
                    vram_base=1, pal_base=0, backdrop_k2ge=pals["title_bg"],
                )
                new_tiles, new_map = encode_scr_plane_rgba(
                    im, pals["title_scr1"], st["title_tiles"], st["title_map"], 20, 19,
                    TITLE_MAX_TILES, quantize, rel,
                    vram_base=1, pal_base=0, backdrop_k2ge=pals["title_bg"], allow_flip=False,
                )
                re_im = render_scr_plane_rgba(
                    pals["title_scr1"], new_tiles, new_map, 20, 19,
                    vram_base=1, pal_base=0, backdrop_k2ge=pals["title_bg"],
                )
                is_diff = re_im.tobytes() != orig_im.tobytes()
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: visual round-trip mismatch vs title_screen_gfx")
                elif is_diff or force_all:
                    title_ov = (new_tiles, new_map)
                    if is_diff:
                        changed += 1

            elif grp == "end_sky":
                orig_im = render_scr_plane_rgba(
                    pals["end_sky"], st["end_sky_tiles"], st["end_sky_map"], 20, 32,
                    vram_base=1, pal_base=4, backdrop_k2ge=0x0000,
                )
                new_tiles, new_map = encode_scr_plane_rgba(
                    im, pals["end_sky"], st["end_sky_tiles"], st["end_sky_map"], 20, 32,
                    END_SKY_MAX_TILES, quantize, rel,
                    vram_base=1, pal_base=4, backdrop_k2ge=0x0000, allow_flip=True,
                )
                re_im = render_scr_plane_rgba(
                    pals["end_sky"], new_tiles, new_map, 20, 32,
                    vram_base=1, pal_base=4, backdrop_k2ge=0x0000,
                )
                is_diff = re_im.tobytes() != orig_im.tobytes()
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: visual round-trip mismatch vs g_end_sky_tiles")
                elif is_diff or force_all:
                    end_sky_ov = (new_tiles, new_map)
                    if is_diff:
                        changed += 1

            elif grp == "end_clouds":
                vb = st["end_clouds_vram_base"]
                orig_im = render_scr_plane_rgba(
                    [pals["end_clouds"]], st["end_clouds_tiles"], st["end_clouds_map"], 32, 16,
                    vram_base=vb, pal_base=0, backdrop_k2ge=None,
                )
                new_tiles, new_map = encode_scr_plane_rgba(
                    im, [pals["end_clouds"]], st["end_clouds_tiles"], st["end_clouds_map"], 32, 16,
                    END_CLOUDS_MAX_TILES, quantize, rel,
                    vram_base=vb, pal_base=0, backdrop_k2ge=None, allow_flip=True,
                )
                re_im = render_scr_plane_rgba(
                    [pals["end_clouds"]], new_tiles, new_map, 32, 16,
                    vram_base=vb, pal_base=0, backdrop_k2ge=None,
                )
                is_diff = re_im.tobytes() != orig_im.tobytes()
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: visual round-trip mismatch vs g_end_clouds_tiles")
                elif is_diff or force_all:
                    end_clouds_ov = (new_tiles, new_map)
                    if is_diff:
                        changed += 1

            elif grp == "end_few_days":
                t28 = encode_fixed_grid_rgba(im, 14, 2, pals["end_few_days"], quantize, rel)
                words = [w for t in t28 for w in encode_tile_words(t)]
                is_diff = words != st["end_few_days_tiles"]
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_end_few_days_tiles")
                elif is_diff or force_all:
                    end_few_days_ov = words
                    if is_diff:
                        changed += 1

            elif grp == "end_spr":
                sid = int(entry["spr_id"])
                orig_cells = st["end_spr_frames"][sid]
                pslots = [int(x) for x in entry["pal_slots"]]
                new_cells = encode_multi_pal_metacells(
                    im, orig_cells, int(entry["origin_x"]), int(entry["origin_y"]),
                    pslots, pals["end_spr"], int(entry["max_cells"]), quantize, rel,
                )
                is_diff = cells_digest(new_cells) != cells_digest(orig_cells)
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: round-trip mismatch vs g_end_spr_tiles")
                elif is_diff or force_all:
                    end_spr_ov[sid] = new_cells
                    if is_diff:
                        changed += 1

            elif grp == "end_art":
                ak = entry["art_key"]
                art = st["end_arts"][ak]
                s1p = pals[f"end_art_{ak}_s1"]
                s2p = pals[f"end_art_{ak}_s2"]
                bgk = pals[f"end_art_{ak}_bg"]
                orig_im = render_dual_plane_art_rgba(
                    s1p, s2p, art["tiles"], art["s1_map"], art["s2_map"], bgk
                )
                new_tiles, new_s1, new_s2 = encode_dual_plane_art_rgba(
                    im, s1p, s2p, art["tiles"], art["s1_map"], art["s2_map"], bgk, quantize, rel
                )
                re_im = render_dual_plane_art_rgba(s1p, s2p, new_tiles, new_s1, new_s2, bgk)
                is_diff = re_im.tobytes() != orig_im.tobytes()
                if strict_roundtrip and is_diff:
                    errors.append(f"{rel}: visual round-trip mismatch vs g_end_art_{ak}")
                elif is_diff or force_all:
                    end_art_ov[ak] = (new_tiles, new_s1, new_s2)
                    if is_diff:
                        changed += 1
        except Exception as exc:
            errors.append(str(exc))

    if errors:
        for e in errors[:25]:
            print(f"[FAIL] {e}", file=sys.stderr)
        if len(errors) > 25:
            print(f"[FAIL] ... and {len(errors) - 25} more error(s)", file=sys.stderr)
        return 1

    if not do_import:
        mode = "strict round-trip" if strict_roundtrip else "validation"
        print(f"[PASS] sprite_studio --check ({mode}): {checked} PNG(s) valid, {changed} modified, 0 errors.")
        return 0

    # Apply overrides to C/H files and persist in assets/sprites/overrides.json
    ov = load_saved_overrides()
    if sonic_ov:
        ov.setdefault("sonic", {})
        for fi, cells in sonic_ov.items():
            ov["sonic"][str(fi)] = cells
    if ring_ov:
        ov.setdefault("hud_ring", {})
        for rf, rw in ring_ov.items():
            ov["hud_ring"][str(rf)] = rw
    if obj_ov:
        ov.setdefault("obj_spr", {})
        for sid, cells in obj_ov.items():
            ov["obj_spr"][str(sid)] = cells
    if xtra_ov is not None:
        ov["boss_xtra_scr1"] = {"tiles": xtra_ov[0], "map": xtra_ov[1]}
    if b3_ov is not None:
        ov["cpz_boss3"] = {"tiles": b3_ov[0], "h_map": b3_ov[1], "v_map": b3_ov[2]}
    if char_ov:
        ov.setdefault("menu_char", {})
        for ci, cw in char_ov.items():
            ov["menu_char"][str(ci)] = cw
    if emerald_ov is not None:
        ov["menu_emerald"] = emerald_ov
    if banner_ov:
        ov.setdefault("menu_banner", {})
        for bi, t36 in banner_ov.items():
            ov["menu_banner"][str(bi)] = [list(t) for t in t36]
    if life_ov is not None:
        ov["hud_life"] = life_ov
    for cname, fmap in char_frame_ov.items():
        ov.setdefault(f"char_{cname}", {})
        for fi, cells in fmap.items():
            ov[f"char_{cname}"][str(fi)] = cells
    for cname, ltiles in char_life_ov.items():
        ov[f"hud_life_{cname}"] = ltiles
    if title_ov is not None:
        ov["title_scr1"] = {"tiles": title_ov[0], "map": title_ov[1]}
    if end_sky_ov is not None:
        ov["end_sky"] = {"tiles": end_sky_ov[0], "map": end_sky_ov[1]}
    if end_clouds_ov is not None:
        ov["end_clouds"] = {"tiles": end_clouds_ov[0], "map": end_clouds_ov[1]}
    if end_few_days_ov is not None:
        ov["end_few_days"] = end_few_days_ov
    if end_spr_ov:
        ov.setdefault("end_spr", {})
        for sid, cells in end_spr_ov.items():
            ov["end_spr"][str(sid)] = cells
    if end_art_ov:
        ov.setdefault("end_art", {})
        for ak, (tw, s1m, s2m) in end_art_ov.items():
            ov["end_art"][ak] = {"tiles": tw, "s1_map": s1m, "s2_map": s2m}

    patch_nghz_gfx_tables(sonic_ov, ring_ov)
    patch_nghz_ent_tables(obj_ov)
    if xtra_ov is not None:
        patch_boss_xtra_scr1(xtra_ov[0], xtra_ov[1])
    if b3_ov is not None:
        patch_cpz_boss3_pipes(b3_ov[0], b3_ov[1], b3_ov[2])
    patch_sa1_menu_tables(char_ov, emerald_ov, banner_ov)
    if life_ov is not None:
        patch_life_icon(life_ov)
    for cname in CHAR_GFX_REGISTRY:
        patch_char_gfx_tables(cname, char_frame_ov.get(cname, {}), char_life_ov.get(cname))
    if title_ov is not None:
        patch_title_screen_gfx(title_ov[0], title_ov[1])
    patch_sa1_ending_gfx(end_sky_ov, end_clouds_ov, end_few_days_ov, end_spr_ov, end_art_ov)

    if changed > 0 or force_all:
        save_overrides(ov)
    print(f"[OK] sprite_studio --import: checked {checked} PNG(s), repacked {changed} modified sprite(s).")
    return 0


def cmd_list(only: Optional[str] = None) -> int:
    if not MANIFEST_PATH.is_file():
        print(f"[INFO] No manifest yet; run --export first.")
        return 0
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    shown = 0
    for e in manifest["sprites"]:
        if matches_pattern(e["id"], e["rel_path"], only):
            print(f"  {e['rel_path']:52s} {e['width']:3d}x{e['height']:<3d} cells={e['cell_count']}/{e['max_cells']}  pals={e['pal_slots']}")
            shown += 1
    print(f"Total listed: {shown} / {manifest['total_sprites']}")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="NGPC K2GE Sprite Export / Validate / Repack Studio")
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--export", action="store_true", help="Export NGPC sprites to assets/sprites/ PNGs + manifest.json")
    g.add_argument("--check", action="store_true", help="Validate exported/edited PNGs without writing C files")
    g.add_argument("--import", dest="do_import", action="store_true", help="Repack edited PNGs into C tables + overrides.json")
    g.add_argument("--apply-overrides", action="store_true", help="Re-apply saved assets/sprites/overrides.json across all targets")
    g.add_argument("--list", action="store_true", help="List sprites in assets/sprites/manifest.json")
    ap.add_argument("--only", default=None, help="Filter by substring or glob pattern (e.g. 'sonic/*', '*boss5*', '*emerald*')")
    ap.add_argument("--all", dest="force_all", action="store_true", help="With --import, repack all matched sprites even if unchanged")
    ap.add_argument("--quantize", action="store_true", help="Snap non-exact RGB pixels to nearest valid K2GE palette color")
    ap.add_argument("--strict-roundtrip", action="store_true", help="With --check, assert every PNG matches current C tables identically")
    args = ap.parse_args()

    if args.export:
        return cmd_export(only=args.only)
    if args.check:
        return cmd_check_or_import(
            do_import=False, only=args.only, quantize=args.quantize, strict_roundtrip=args.strict_roundtrip
        )
    if args.do_import:
        return cmd_check_or_import(
            do_import=True, only=args.only, force_all=args.force_all, quantize=args.quantize
        )
    if args.apply_overrides:
        n = apply_saved_overrides()
        if n == 0:
            print("[sprite_studio] No saved sprite overrides to apply.")
        return 0
    if args.list:
        return cmd_list(only=args.only)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
