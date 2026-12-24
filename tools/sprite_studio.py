#!/usr/bin/env python3
"""
sprite_studio.py - Full NGPC Sprite Export / Edit / Validate / Repack Studio.

Exports every NGPC sprite from the generated C tables as normal assembled
transparent RGBA PNGs under assets/sprites/, validates K2GE 2bpp palette and
VRAM/OAM hardware limits, and repacks edited PNGs back into the build via a
persistent local override layer (assets/sprites/overrides.json) so re-running
extract_nghz_assets.py, extract_boss_xtra_bg.py, or extract_sa1_menus.py never
wipes out your pixel touch-ups.

Covered sprite groups:
  - sonic/            69 dual-layer Sonic frames (nghz_act1_gfx.{h,c})
  - super_sonic/      11 dual-layer Super Sonic frames (nghz_act1_gfx.{h,c})
  - hud/              hud_life_sonic.png (spr_render.c 5-tile icon) + ring_0..3.png
  - common/           shared OBJ_SPR_* objects, items, shields, VFX (nghz_act1_entities.{h,c})
  - zones/z1_nghz..   zone-specific OBJ_SPR_* badniks, props, bosses
  - zones/z7_xzone_moon/boss_xtra_scr1_body.png (Moon Zone Giant Super Egg Robo SCR1)
  - menus/            4 char portraits, mini emerald, 9 zone banners (sa1_menu_gfx.{h,c})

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
SA1_MENU_H = GEN_DIR / "sa1_menu_gfx.h"
SA1_MENU_C = GEN_DIR / "sa1_menu_gfx.c"
SPR_RENDER_C = REPO_ROOT / "src" / "ngpc" / "spr_render.c"
SN_PLAYER_H = REPO_ROOT / "src" / "core" / "sn_player.h"

SONIC_MAX_CELLS = 31
SONIC_MAX_PER_SCANLINE = 16
BOSS_XTRA_MAX_TILES = 255
BANNER_MAX_TILES = 256
BANNER_NAMES = ("nghz", "sbz", "cpz", "imz", "aiz", "erz", "caz", "xzone", "moon")
CHAR_NAMES = ("sonic", "tails", "knuckles", "amy")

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
    return ("common", "nghz")


# ---------------------------------------------------------------------------
# Palette Loading from Current Generated C Tables
# ---------------------------------------------------------------------------

def load_all_palettes() -> Dict[str, Any]:
    gfx_c = NGHZ_GFX_C.read_text(encoding="utf-8")
    menu_c = SA1_MENU_C.read_text(encoding="utf-8")
    xtra_c = BOSS_XTRA_C.read_text(encoding="utf-8")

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
        "menu_chars": split16(parse_c_int_array(menu_c, "g_sa1_menu_char_pals")),
        "menu_emeralds": split16(parse_c_int_array(menu_c, "g_sa1_menu_emerald_pals")),
        "emerald_spr": split16(parse_c_int_array(menu_c, "g_sa1_emerald_spr_pals")),
        "menu_banner": tuple(parse_c_int_array(menu_c, "g_sa1_menu_banner_pal")),
        "boss_xtra_scr1": split16(parse_c_int_array(xtra_c, "g_boss_xtra_scr1_pals")),
    }
    # For Chaos Emerald preview, map PAL 11 to vivid emerald green (bit 3) so it edits intuitively
    em_preview = list(pals["nghz"])
    em_preview[11] = pals["emerald_spr"][3]
    pals["emerald_preview"] = em_preview
    return pals


# ---------------------------------------------------------------------------
# Life Icon (5-tile layout in src/ngpc/spr_render.c)
# ---------------------------------------------------------------------------

LIFE_ARRAY_RE = re.compile(
    r"(static const sn_u16 s_life_icon_tiles\[5\]\[8\]\s*=\s*\{)(.*?)(\};)",
    re.S,
)


def parse_life_icon_tiles(spr_c_text: str) -> List[List[int]]:
    m = LIFE_ARRAY_RE.search(spr_c_text)
    if not m:
        raise RuntimeError("Could not find s_life_icon_tiles[5][8] in src/ngpc/spr_render.c")
    rows = re.findall(r"\{([^}]+)\}", m.group(2))
    if len(rows) != 5:
        raise RuntimeError(f"Expected 5 tiles in s_life_icon_tiles, found {len(rows)}")
    tiles = []
    for row in rows:
        vals = [int(v.strip().rstrip("uU"), 0) for v in row.split(",") if v.strip()]
        if len(vals) != 8:
            raise RuntimeError(f"Expected 8 words per life icon tile, found {len(vals)}")
        tiles.append(vals)
    return tiles


def format_life_icon_c(tiles: List[List[int]]) -> str:
    lines = ["static const sn_u16 s_life_icon_tiles[5][8] = {"]
    for tidx, (_, _, _, comment) in enumerate(LIFE_ICON_LAYOUT):
        lines.append(f"    /* {comment} */")
        wstr = ", ".join(f"0x{w:04X}u" for w in tiles[tidx])
        comma = "," if tidx < 4 else ""
        lines.append(f"    {{ {wstr} }}{comma}")
    lines.append("};")
    return "\n".join(lines)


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


def encode_dual_layer_obj(
    im: Image.Image,
    orig_cells: List[Dict[str, Any]],
    origin_x: int,
    origin_y: int,
    pal_a_slot: int,
    pal_b_slot: int,
    pal_a: Tuple[int, ...],
    pal_b: Tuple[int, ...],
    max_cells: int,
    quantize: bool,
    label: str,
) -> List[Dict[str, Any]]:
    mapped_orig = [
        {**oc, "pal": 0 if oc["pal"] == pal_a_slot else 1}
        for oc in orig_cells
    ]
    raw = encode_dual_layer_sonic(
        im, mapped_orig, origin_x, origin_y, pal_a, pal_b, quantize, label
    )
    if len(raw) > max_cells:
        raise ValueError(
            f"{label}: {len(raw)} cells exceeds K2GE object budget ({max_cells})"
        )
    return [
        {**c, "pal": pal_a_slot if c["pal"] == 0 else pal_b_slot}
        for c in raw
    ]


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

    # 5. SA1 Menus
    menu_char_tiles = parse_c_int_array(menu_c, "g_sa1_menu_char_tiles")
    menu_em_tile = parse_c_int_array(menu_c, "g_sa1_menu_emerald_tile")
    menu_banner_tiles = parse_c_int_array(menu_c, "g_sa1_menu_banner_tiles")
    menu_banner_maps = parse_c_int_array(menu_c, "g_sa1_menu_banner_maps")

    # 6. HUD Sonic Life Icon (5 tiles)
    life_tiles = parse_life_icon_tiles(spr_c)

    return {
        "pals": pals,
        "sonic_frames": sonic_frames,
        "ring_tiles": ring_tiles,
        "obj_names": obj_names,
        "obj_frames": obj_frames,
        "xtra_tiles": xtra_tiles,
        "xtra_map": xtra_map,
        "menu_char_tiles": menu_char_tiles,
        "menu_em_tile": menu_em_tile,
        "menu_banner_tiles": menu_banner_tiles,
        "menu_banner_maps": menu_banner_maps,
        "life_tiles": life_tiles,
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
        "source_c": "src/ngpc/spr_render.c",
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

    # 5. SA1 Menu portraits (4), mini emerald (1), and zone banners (9)
    for ci, cname in enumerate(CHAR_NAMES):
        cw = st["menu_char_tiles"][ci * 32 : (ci + 1) * 32]
        cpal = pals["menu_chars"][ci]
        cim = render_indexed_grid_rgba(cw, 2, 2, cpal)
        save_entry({
            "id": f"menus/char_{cname}",
            "group": "menu_char",
            "char_index": ci,
            "rel_path": f"menus/char_{cname}.png",
            "width": 16,
            "height": 16,
            "origin_x": 0,
            "origin_y": 0,
            "cell_count": 4,
            "max_cells": 4,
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
            ctiles[ci * 32 : (ci + 1) * 32] = cw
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


def patch_life_icon(tiles: List[List[int]]) -> None:
    spr_c = SPR_RENDER_C.read_text(encoding="utf-8")
    new_block = format_life_icon_c(tiles)
    updated, n = LIFE_ARRAY_RE.subn(new_block, spr_c, count=1)
    if n != 1:
        raise RuntimeError("Failed to replace s_life_icon_tiles[5][8] in src/ngpc/spr_render.c")
    SPR_RENDER_C.write_text(updated, encoding="utf-8", newline="\n")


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


def apply_saved_overrides(targets: Sequence[str] = ("nghz_gfx", "nghz_ent", "boss_xtra", "sa1_menu", "hud_life")) -> int:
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
    char_ov: Dict[int, List[int]] = {}
    emerald_ov: Optional[List[int]] = None
    banner_ov: Dict[int, List[Tuple[int, ...]]] = {}
    life_ov: Optional[List[List[int]]] = None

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
                    errors.append(f"{rel}: round-trip mismatch vs s_life_icon_tiles")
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
                    new_cells = encode_dual_layer_obj(
                        im, orig_cells, int(entry["origin_x"]), int(entry["origin_y"]),
                        pslots[0], pslots[1], pals[pal_key][pslots[0]], pals[pal_key][pslots[1]],
                        int(entry["max_cells"]), quantize, rel,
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
                    if list(im_a.getdata()) != list(im_b.getdata()):
                        errors.append(f"{rel}: visual round-trip mismatch vs boss_xtra_scr1")
                elif is_diff or force_all:
                    xtra_ov = (new_tiles, new_map)
                    if is_diff:
                        changed += 1

            elif grp == "menu_char":
                ci = int(entry["char_index"])
                t4 = encode_fixed_grid_rgba(im, 2, 2, pals["menu_chars"][ci], quantize, rel)
                words = [w for t in t4 for w in encode_tile_words(t)]
                orig_w = st["menu_char_tiles"][ci * 32 : (ci + 1) * 32]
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

    patch_nghz_gfx_tables(sonic_ov, ring_ov)
    patch_nghz_ent_tables(obj_ov)
    if xtra_ov is not None:
        patch_boss_xtra_scr1(xtra_ov[0], xtra_ov[1])
    patch_sa1_menu_tables(char_ov, emerald_ov, banner_ov)
    if life_ov is not None:
        patch_life_icon(life_ov)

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
    if args.list:
        return cmd_list(only=args.only)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
