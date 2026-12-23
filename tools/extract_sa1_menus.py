#!/usr/bin/env python3
"""
extract_sa1_menus.py - Extract Sonic Advance 1 menu artwork strictly in memory
from sa2-main.zip into Chip 1 (f_const2) K2GE 2bpp tiles and palettes:
  - 4 Character Select 16x16 portraits (Sonic, Tails, Knuckles, Amy)
  - 1 Chaos Emerald 8x8 mini badge tile
  - 9 SA1 Stage Intro Title Card zone banners (18x2 tiles = 144x16 px each)

All generated arrays are placed in Chip 1 (f_const2) and stamped with SHA-256
provenance headers.
"""
from __future__ import annotations

import io
import pathlib
import sys
import zipfile
from typing import Dict, List, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import k2ge_palette_from_gba as kpal
import provenance

SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

BANNER_W_TILES = 18
BANNER_H_TILES = 2

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""

ZONE_BANNERS: List[Tuple[str, str, int]] = [
    ("nghz",  "NeoGreenHillZone",   224),
    ("sbz",   "SecretBaseZone",     224),
    ("cpz",   "CasinoParadiseZone", 224),
    ("imz",   "IceMountainZone",    224),
    ("aiz",   "AngelIslandZone",    224),
    ("erz",   "EggRocketZone",      224),
    ("caz",   "CosmicAngelZone",    224),
    ("xzone", "XZone",               96),  # Strip repeats X-ZONE twice; take first copy
    ("moon",  "TheMoonZone",        224),
]

CHAR_NAMES = ("Sonic", "Tails", "Knuckles", "Amy")


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr * 2 + dg * dg * 4 + db * db * 3


def encode_k2ge_tile(idx64: Tuple[int, ...]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            w |= (idx64[y * 8 + x] & 3) << (14 - x * 2)
        words.append(w)
    return words


def load_jasc_pal(data: bytes) -> List[Tuple[int, int, int]]:
    lines = [l.strip() for l in data.decode("ascii", errors="ignore").splitlines() if l.strip()]
    if len(lines) >= 3 and lines[0] == "JASC-PAL":
        n = int(lines[2])
        return [tuple(int(x) for x in lines[3 + i].split()[:3]) for i in range(n)]
    return []


def quantize_icon_to_k2ge(
    im: Image.Image,
    pal_rgb: List[Tuple[int, int, int]],
    forced_k2ge: Tuple[int, int, int],
) -> Tuple[List[int], List[int]]:
    """Quantize a 16x16 palette-indexed icon into 4 K2GE 2bpp tiles using forced_k2ge."""
    rgba = im.convert("RGBA")
    p_mode = im.mode == "P"
    idx_px = im.load()
    rgba_px = rgba.load()
    p3 = [kpal.k2ge_to_rgb8(c) for c in forced_k2ge]

    tile_words: List[int] = []
    out_indices: List[int] = [0] * 256
    for ty in range(2):
        for tx in range(2):
            idx64: List[int] = []
            for y in range(8):
                for x in range(8):
                    gx, gy = tx * 8 + x, ty * 8 + y
                    ci_src = idx_px[gx, gy] if p_mode else 1
                    r, g, b, a = rgba_px[gx, gy]
                    if (p_mode and ci_src == 0) or a < 128:
                        bi = 0
                    else:
                        rgb = pal_rgb[ci_src] if (p_mode and ci_src < len(pal_rgb)) else (r, g, b)
                        d1 = rgb_dist2(rgb, p3[0])
                        d2 = rgb_dist2(rgb, p3[1])
                        d3 = rgb_dist2(rgb, p3[2])
                        bi = 1
                        m = d1
                        if d2 < m:
                            m, bi = d2, 2
                        if d3 < m:
                            bi = 3
                    idx64.append(bi)
                    out_indices[gy * 16 + gx] = bi
            tile_words.extend(encode_k2ge_tile(tuple(idx64)))
    return tile_words, out_indices


def extract_banner_18x2(zf: zipfile.ZipFile, stem: str, max_src_w: int) -> Tuple[List[Tuple[int, ...]], List[int]]:
    """Decode an SA1 stage_intro 32x112 4bpp sprite strip into a centered 144x16 (18x2 tile) 2bpp banner.

    Index mapping in K2GE 2bpp:
      0 = transparent
      1 = dark shadow / outline
      2 = gold / accent shading
      3 = crisp bright white letter face
    """
    im = Image.open(io.BytesIO(zf.read(f"sa2-main/graphics/sa1/ui/stage_intro/{stem}.png")))
    raw = im.load()
    n_chunks = im.height // 16
    strip_w = min(n_chunks * 32, max_src_w)

    # Unwrap vertical 32x16 GBA sprite chunks horizontally into a grayscale foreground mask.
    # In gbagfx 4bpp indexed PNGs, index 0 is transparent/background (white in embedded palette),
    # while non-zero indices draw the crisp letter silhouette.
    mask = Image.new("L", (strip_w, 16), 0)
    mpx = mask.load()
    min_x, max_x = strip_w, -1
    for ci in range(n_chunks):
        for y in range(16):
            for x in range(32):
                gx = ci * 32 + x
                if gx >= strip_w:
                    continue
                v = raw[x, ci * 16 + y]
                if v != 0:
                    mpx[gx, y] = 255
                    if gx < min_x:
                        min_x = gx
                    if gx > max_x:
                        max_x = gx

    if max_x < min_x:
        min_x, max_x = 0, 15
    cropped = mask.crop((min_x, 0, max_x + 1, 16))
    cw = cropped.width
    max_w = BANNER_W_TILES * 8 - 2  # leave 1px right drop-shadow headroom
    if cw > max_w:
        # Downscale horizontally to fit 142px cleanly while keeping crisp 16px letter height
        cropped = cropped.resize((max_w, 16), Image.BILINEAR)
        cw = max_w

    canvas = [[0] * (BANNER_W_TILES * 8) for _ in range(16)]
    ox = (BANNER_W_TILES * 8 - cw) // 2
    cpx = cropped.load()
    for y in range(16):
        for x in range(cw):
            if cpx[x, y] >= 110:
                canvas[y][ox + x] = 3

    # Add SA1-style metallic gold lower highlight (index 2) and crisp 1px dark drop shadow (index 1)
    for y in range(16):
        for x in range(BANNER_W_TILES * 8):
            if canvas[y][x] == 3 and y >= 10:
                canvas[y][x] = 2
    for y in range(15, 0, -1):
        for x in range(BANNER_W_TILES * 8 - 1, 0, -1):
            if canvas[y][x] == 0 and canvas[y - 1][x - 1] >= 2:
                canvas[y][x] = 1

    tiles: List[Tuple[int, ...]] = []
    for ty in range(BANNER_H_TILES):
        for tx in range(BANNER_W_TILES):
            t = tuple(canvas[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8))
            tiles.append(t)
    flat = [canvas[y][x] for y in range(16) for x in range(BANNER_W_TILES * 8)]
    return tiles, flat


def extract_mini_emerald(zf: zipfile.ZipFile) -> Tuple[List[int], List[int]]:
    """Extract an 8x8 Chaos Emerald mini badge from sa1/ui/special_stage/ChaosEmerald.png.

    Index mapping for opaque SCR2 UI boxes (no SCR1 gameplay bleed-through):
      1 = solid UI panel background (0x0410 navy)
      2 = vivid emerald body facet (per-emerald SA1 color)
      3 = bright specular facet highlight
    """
    im = Image.open(io.BytesIO(zf.read("sa2-main/graphics/sa1/ui/special_stage/ChaosEmerald.png")))
    # First 32x32 frame in the 32x96 strip; crop tight non-zero bbox and scale cleanly to 8x8
    raw = im.load()
    xs, ys = [], []
    for y in range(32):
        for x in range(32):
            if raw[x, y] != 0:
                xs.append(x)
                ys.append(y)
    bx0, bx1 = min(xs), max(xs) + 1
    by0, by1 = min(ys), max(ys) + 1
    rgba = im.crop((bx0, by0, bx1, by1)).convert("RGBA").resize((8, 8), Image.BILINEAR)
    px = rgba.load()
    idx64: List[int] = []
    for y in range(8):
        for x in range(8):
            r, g, b, a = px[x, y]
            if a < 96:
                idx64.append(1)  # solid navy UI box background
            else:
                luma = r * 2 + g * 4 + b
                if y <= 2 and luma >= 900:
                    idx64.append(3)  # bright specular facet
                else:
                    idx64.append(2)  # vivid emerald body facet
    return encode_k2ge_tile(tuple(idx64)), idx64


def fmt_u16(name: str, arr: List[int], per_line: int = 16) -> str:
    lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main() -> int:
    if not SA2_ZIP.is_file():
        raise FileNotFoundError(f"Missing {SA2_ZIP}")
    zip_sha = provenance.sha256_file(SA2_ZIP)
    sources = [(SA2_ZIP, zip_sha)]

    # Authentic character 3-color K2GE palettes (BGR444: 0x0BGR)
    char_pals = [
        (0x0000, 0x0211, 0x0F40, 0x08BF),  # Sonic: dark outline, vibrant blue, peach/white
        (0x0000, 0x0136, 0x009F, 0x0FFF),  # Tails: dark brown, golden orange, white
        (0x0000, 0x0115, 0x012E, 0x08BF),  # Knuckles: dark red, bright red, peach
        (0x0000, 0x0315, 0x0A5F, 0x0FFF),  # Amy: dark rose, pink, white
        (0x0000, 0x0222, 0x0555, 0x0888),  # Locked greyscale palette (index 4)
    ]
    # Banner palette: transparent, deep navy shadow, SA1 gold accent, pure white face
    banner_pal = (0x0000, 0x0310, 0x00CF, 0x0FFF)
    # Mini emerald SCR2 palettes (8 slots = 1 empty socket + 7 authentic SA1 Chaos Emeralds):
    #   Index 1 = 0x0410 navy panel bg, Index 2 = vivid emerald color, Index 3 = bright facet.
    #   SA1 order: bit 0 Z1A1 Red, bit 1 Z2A2 Blue, bit 2 Z3A1 Yellow, bit 3 Z4A1 Green,
    #              bit 4 Z4A2 Cyan, bit 5 Z5A2 Purple, bit 6 Z6A2 White.
    emerald_pals = [
        (0x0000, 0x0410, 0x0632, 0x0754),  # 0 (PAL 3): Empty uncollected slot
        (0x0000, 0x0410, 0x002F, 0x09AF),  # 1 (PAL 4): bit 0 Z1A1 Red
        (0x0000, 0x0410, 0x0F51, 0x0FD9),  # 2 (PAL 5): bit 1 Z2A2 Blue
        (0x0000, 0x0410, 0x00DF, 0x0BFF),  # 3 (PAL 6): bit 2 Z3A1 Yellow
        (0x0000, 0x0410, 0x02E2, 0x0BFB),  # 4 (PAL 7): bit 3 Z4A1 Green
        (0x0000, 0x0410, 0x0FE2, 0x0FFB),  # 5 (PAL 8): bit 4 Z4A2 Cyan / Light Blue
        (0x0000, 0x0410, 0x0E3A, 0x0FBF),  # 6 (PAL 9): bit 5 Z5A2 Purple
        (0x0000, 0x0410, 0x0CCB, 0x0FFF),  # 7 (PAL 10): bit 6 Z6A2 White
    ]
    # In-stage collectible OBJ_SPR_CHAOS_EMERALD sprite palettes (loaded into boss-only PAL 11):
    #   Index 1 = dark bevel outline, Index 2 = vivid emerald body, Index 3 = crisp white specular.
    emerald_spr_pals = [
        (0x0000, 0x0006, 0x002F, 0x0FFF),  # bit 0 Z1A1 Red
        (0x0000, 0x0600, 0x0F40, 0x0FFF),  # bit 1 Z2A2 Blue
        (0x0000, 0x0058, 0x00EF, 0x0FFF),  # bit 2 Z3A1 Yellow
        (0x0000, 0x0040, 0x02E2, 0x0FFF),  # bit 3 Z4A1 Green
        (0x0000, 0x0750, 0x0FE2, 0x0FFF),  # bit 4 Z4A2 Cyan / Light Blue
        (0x0000, 0x0604, 0x0E3A, 0x0FFF),  # bit 5 Z5A2 Purple
        (0x0000, 0x0655, 0x0CCB, 0x0FFF),  # bit 6 Z6A2 White
    ]

    char_tile_words: List[int] = []
    char_previews: List[List[int]] = []

    banner_uniq: List[Tuple[int, ...]] = []
    banner_lookup: Dict[Tuple[int, ...], int] = {}
    banner_maps: List[List[int]] = []
    banner_previews: List[List[int]] = []

    with zipfile.ZipFile(SA2_ZIP, "r") as zf:
        for ci, cname in enumerate(CHAR_NAMES):
            im = Image.open(io.BytesIO(zf.read(f"sa2-main/graphics/sa1/ui/icon_lives/{cname}.png")))
            pal = load_jasc_pal(zf.read(f"sa2-main/graphics/sa1/ui/icon_lives/{cname}.pal"))
            tw, flat = quantize_icon_to_k2ge(im, pal, char_pals[ci][1:])
            char_tile_words.extend(tw)
            char_previews.append(flat)

        em_words, em_flat = extract_mini_emerald(zf)

        for _zkey, stem, max_w in ZONE_BANNERS:
            tiles, flat = extract_banner_18x2(zf, stem, max_w)
            bmap: List[int] = []
            for t in tiles:
                if all(v == 0 for v in t):
                    bmap.append(0)
                else:
                    uid = banner_lookup.get(t)
                    if uid is None:
                        uid = len(banner_uniq)
                        banner_uniq.append(t)
                        banner_lookup[t] = uid
                    bmap.append(uid + 1)  # 1-based tile ID (0 = empty)
            banner_maps.append(bmap)
            banner_previews.append(flat)

    banner_tile_words: List[int] = []
    for t in banner_uniq:
        banner_tile_words.extend(encode_k2ge_tile(t))

    flat_char_pals = [c for p in char_pals for c in p]
    flat_em_pals = [c for p in emerald_pals for c in p]
    flat_em_spr_pals = [c for p in emerald_spr_pals for c in p]
    flat_banner_maps = [v for bm in banner_maps for v in bm]

    # Render 3x visual verification sheet
    PREV_DIR.mkdir(parents=True, exist_ok=True)
    pw, ph = 184, 34 + len(ZONE_BANNERS) * 20
    prev = Image.new("RGB", (pw, ph), (0, 17, 68))
    ppx = prev.load()
    for ci in range(4):
        prgb = [kpal.k2ge_to_rgb8(c) for c in char_pals[ci]]
        for y in range(16):
            for x in range(16):
                v = char_previews[ci][y * 16 + x]
                if v != 0:
                    ppx[8 + ci * 24 + x, 6 + y] = prgb[v]
    for ei, epal in enumerate(emerald_pals):
        ergb = [kpal.k2ge_to_rgb8(c) for c in epal]
        ex0 = 104 + ei * 9
        for y in range(8):
            for x in range(8):
                v = em_flat[y * 8 + x]
                ppx[ex0 + x, 10 + y] = ergb[v]
    b_rgb = [kpal.k2ge_to_rgb8(c) for c in banner_pal]
    for bi, bflat in enumerate(banner_previews):
        by0 = 32 + bi * 20
        for y in range(16):
            for x in range(BANNER_W_TILES * 8):
                v = bflat[y * (BANNER_W_TILES * 8) + x]
                if v != 0:
                    ppx[8 + x, by0 + y] = b_rgb[v]
    prev.resize((pw * 3, ph * 3), Image.NEAREST).save(PREV_DIR / "sa1_menus_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "sa1_menu_gfx.h"
    c_path = GEN_DIR / "sa1_menu_gfx.c"

    h_text = f"""#ifndef SA1_MENU_GFX_H
#define SA1_MENU_GFX_H

#include "../../src/core/sn_types.h"

#define SA1_MENU_CHAR_COUNT      4u
#define SA1_MENU_CHAR_TILES      16u  /* 4 chars x 4 tiles (16x16 each) */
#define SA1_MENU_EMERALD_COUNT   7u   /* 7 authentic SA1 Chaos Emerald colors */
#define SA1_MENU_BANNER_COUNT    {len(ZONE_BANNERS)}u
#define SA1_MENU_BANNER_W        {BANNER_W_TILES}u
#define SA1_MENU_BANNER_H        {BANNER_H_TILES}u
#define SA1_MENU_BANNER_CELLS    {BANNER_W_TILES * BANNER_H_TILES}u
#define SA1_MENU_BANNER_TILES    {len(banner_uniq)}u

extern const sn_u16 g_sa1_menu_char_pals[{len(flat_char_pals)}];
extern const sn_u16 g_sa1_menu_char_tiles[{len(char_tile_words)}];
extern const sn_u16 g_sa1_menu_emerald_pals[{len(flat_em_pals)}];
extern const sn_u16 g_sa1_emerald_spr_pals[{len(flat_em_spr_pals)}];
extern const sn_u16 g_sa1_menu_emerald_tile[{len(em_words)}];
extern const sn_u16 g_sa1_menu_banner_pal[4];
extern const sn_u16 g_sa1_menu_banner_tiles[{len(banner_tile_words)}];
extern const sn_u16 g_sa1_menu_banner_maps[{len(flat_banner_maps)}];

#endif /* SA1_MENU_GFX_H */
"""
    h_path.write_text(h_text, encoding="utf-8", newline="\n")
    provenance.stamp(
        h_path,
        sources,
        generator="tools/extract_sa1_menus.py",
        notes=[f"banner_tiles={len(banner_uniq)} deduplicated across {len(ZONE_BANNERS)} SA1 zones"],
    )

    c_parts = [
        '#include "sa1_menu_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        fmt_u16("g_sa1_menu_char_pals", flat_char_pals, 4),
        fmt_u16("g_sa1_menu_char_tiles", char_tile_words, 16),
        fmt_u16("g_sa1_menu_emerald_pals", flat_em_pals, 4),
        fmt_u16("g_sa1_emerald_spr_pals", flat_em_spr_pals, 4),
        fmt_u16("g_sa1_menu_emerald_tile", em_words, 8),
        fmt_u16("g_sa1_menu_banner_pal", list(banner_pal), 4),
        fmt_u16("g_sa1_menu_banner_tiles", banner_tile_words, 16),
        fmt_u16("g_sa1_menu_banner_maps", flat_banner_maps, 18),
        CHIP1_PRAGMA_END,
    ]
    c_path.write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")
    total_b = 2 * (
        len(flat_char_pals) + len(char_tile_words) + len(flat_em_pals) + len(flat_em_spr_pals)
        + len(em_words) + 4 + len(banner_tile_words) + len(flat_banner_maps)
    )
    provenance.stamp(
        c_path,
        sources,
        generator="tools/extract_sa1_menus.py",
        notes=[f"chip1:f_const2 total={total_b} B"],
    )

    print(f"[sa1_menus] 4 char portraits (16 tiles), 1 mini emerald (7+1 pals), {len(ZONE_BANNERS)} zone banners ({len(banner_uniq)} uniq tiles) -> {total_b} B [chip1:f_const2]")
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("sa1_menu",))
    except Exception as exc:
        print(f"[sa1_menus] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
