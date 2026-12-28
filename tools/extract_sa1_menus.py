#!/usr/bin/env python3
"""
extract_sa1_menus.py - Extract Sonic Advance 1 menu artwork strictly in memory
from sa2-main.zip into Chip 1 (f_const2) K2GE 2bpp tiles and palettes:
  - 4 Character Select 16x16 portraits (Sonic, Tails, Knuckles, Amy)
  - 1 Chaos Emerald 8x8 mini badge tile
  - 9 SA1 Stage Intro Title Card zone banners (18x2 tiles = 144x16 px each)

All palettes are loaded from assets/palette_overrides.json and all scaling/quantization
complies with tools/k2ge_art_standard.py (ART-09, ART-15).
"""
from __future__ import annotations

import io
import pathlib
import struct
import sys
import zipfile
from typing import Dict, List, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_nghz_assets as ex
import k2ge_art_standard as kstd
import k2ge_palette_from_gba as kpal
import provenance

SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
SONICN_DIR = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14" / "system" / "apps" / "sonicn"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

CHAR_W_TILES = 3
CHAR_H_TILES = 4
CHAR_W_PX = CHAR_W_TILES * 8  # 24 px
CHAR_H_PX = CHAR_H_TILES * 8  # 32 px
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


def encode_k2ge_tile(idx64: Tuple[int, ...]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            w |= (idx64[y * 8 + x] & 3) << (14 - x * 2)
        words.append(w)
    return words


def load_jasc_pal_k2ge(data: bytes) -> List[int]:
    lines = [l.strip() for l in data.decode("ascii", errors="ignore").splitlines() if l.strip()]
    if len(lines) >= 3 and lines[0] == "JASC-PAL":
        n = int(lines[2])
        out: List[int] = []
        for i in range(n):
            r, g, b = (int(x) for x in lines[3 + i].split()[:3])
            out.append(kstd.jasc_rgb8_to_k2ge(r, g, b))
        return out
    return []


def quantize_portrait_24x32(
    grid: List[List[int]],
    src_pal12: List[int],
    forced_pal4: Tuple[int, int, int, int],
) -> Tuple[List[int], List[int]]:
    """Downsample a retail GBA idle sprite grid to 24x32 (3x4 tiles) preserving dark outlines."""
    h = len(grid)
    w = len(grid[0]) if h else 0
    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y
    src_w = max(1, max_x - min_x + 1)
    src_h = max(1, max_y - min_y + 1)
    # Preserve aspect ratio inside 24x32 (centered horizontally, bottom-aligned)
    scale = min(CHAR_W_PX / src_w, CHAR_H_PX / src_h)
    dst_w = max(1, min(CHAR_W_PX, int(round(src_w * scale))))
    dst_h = max(1, min(CHAR_H_PX, int(round(src_h * scale))))
    ds = kstd.downsample_indexed_grid_outline_preserving(grid, src_pal12, dst_w, dst_h, crop_tight=True)

    canvas = [[0] * CHAR_W_PX for _ in range(CHAR_H_PX)]
    ox = (CHAR_W_PX - dst_w) // 2
    oy = CHAR_H_PX - dst_h
    for y in range(dst_h):
        for x in range(dst_w):
            ci_src = ds[y][x]
            if ci_src != 0 and ci_src < len(src_pal12):
                bi, _ = kstd.nearest_k2ge_index(src_pal12[ci_src], forced_pal4)
                canvas[oy + y][ox + x] = bi

    tile_words: List[int] = []
    out_indices: List[int] = [canvas[y][x] for y in range(CHAR_H_PX) for x in range(CHAR_W_PX)]
    for ty in range(CHAR_H_TILES):
        for tx in range(CHAR_W_TILES):
            idx64 = tuple(canvas[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8))
            tile_words.extend(encode_k2ge_tile(idx64))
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

    # Unwrap vertical 32x16 GBA sprite chunks horizontally into a binary foreground mask.
    mask = [[0] * strip_w for _ in range(16)]
    min_x, max_x = strip_w, -1
    for ci in range(n_chunks):
        for y in range(16):
            row = mask[y]
            for x in range(32):
                gx = ci * 32 + x
                if gx >= strip_w:
                    continue
                if raw[x, ci * 16 + y] != 0:
                    row[gx] = 1
                    if gx < min_x:
                        min_x = gx
                    if gx > max_x:
                        max_x = gx

    if max_x < min_x:
        min_x, max_x = 0, 15
    cropped = [row[min_x : max_x + 1] for row in mask]
    cw = max_x - min_x + 1
    max_w = BANNER_W_TILES * 8 - 2  # leave 1px right drop-shadow headroom
    if cw > max_w:
        cropped = kstd.downsample_binary_mask_outline_preserving(cropped, max_w, 16, fg_thresh=0.35)
        cw = max_w

    canvas = [[0] * (BANNER_W_TILES * 8) for _ in range(16)]
    ox = (BANNER_W_TILES * 8 - cw) // 2
    for y in range(16):
        crow = cropped[y]
        dst = canvas[y]
        for x in range(cw):
            if crow[x]:
                dst[ox + x] = 3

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

    Operates strictly in 12-bit K2GE space (zero BILINEAR/RGB8 round-trips).
    Index mapping for transparent SCR2 UI overlays (no solid box background):
      0 = transparent
      1 = 1px black outline around the emerald facets
      2 = vivid emerald body facet (per-emerald SA1 color)
      3 = bright specular facet highlight
    """
    im = Image.open(io.BytesIO(zf.read("sa2-main/graphics/sa1/ui/special_stage/ChaosEmerald.png")))
    raw = im.load()
    pal_raw = im.getpalette() or []
    pal_k2ge = [
        kstd.jasc_rgb8_to_k2ge(pal_raw[i * 3], pal_raw[i * 3 + 1], pal_raw[i * 3 + 2])
        for i in range(min(256, len(pal_raw) // 3))
    ]

    xs, ys = [], []
    for y in range(32):
        for x in range(32):
            if raw[x, y] != 0:
                xs.append(x)
                ys.append(y)
    bx0, bx1 = min(xs), max(xs) + 1
    by0, by1 = min(ys), max(ys) + 1

    src_k2ge: List[List[int]] = []
    for y in range(by0, by1):
        row = []
        for x in range(bx0, bx1):
            ci = raw[x, y]
            if ci == 0 or ci >= len(pal_k2ge):
                row.append(-1)
            else:
                row.append(pal_k2ge[ci])
        src_k2ge.append(row)

    ds_k2ge = kstd.downsample_k2ge_grid_outline_preserving(
        src_k2ge, 8, 8, transparent_val=-1, dark_luma_thresh=-1, op_thresh=0.38
    )

    idx64: List[int] = []
    for y in range(8):
        for x in range(8):
            c = ds_k2ge[y][x]
            if c < 0:
                has_nbr = False
                for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < 8 and 0 <= ny < 8 and ds_k2ge[ny][nx] >= 0:
                        has_nbr = True
                        break
                idx64.append(1 if has_nbr else 0)  # 1px black outline, transparent corners
            else:
                # Perceptual luminance in 0..135; top bright facets map to specular index 3
                if y <= 2 and kstd.k2ge_perceptual_luma(c) >= 85:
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
    sources = [(SA2_ZIP, zip_sha), kpal.DEFAULT_OVERRIDES_PATH]

    # All curated menu palettes are centralized and validated in assets/palette_overrides.json (ART-15)
    char_pals = kpal.get_required_palettes("sa1_menu", "char", 5)
    banner_pal = kpal.get_required_palettes("sa1_menu", "banner", 1)[0]
    emerald_pals = kpal.get_required_palettes("sa1_menu", "emerald_ui", 8)
    emerald_spr_pals = kpal.get_required_palettes("sa1_menu", "emerald_spr", 7)

    char_tile_words: List[int] = []
    char_previews: List[List[int]] = []

    banner_uniq: List[Tuple[int, ...]] = []
    banner_lookup: Dict[Tuple[int, ...], int] = {}
    banner_maps: List[List[int]] = []
    banner_previews: List[List[int]] = []

    app = (SONICN_DIR / "sonicn.app").read_bytes()
    chr4 = (SONICN_DIR / "action_char4.bin").read_bytes()
    etc = (SONICN_DIR / "etcdata.bin").read_bytes()
    code_off = struct.unpack_from("<I", app, 25 * 4)[0]
    sonic_pal12 = [kstd.bgr555_to_k2ge(struct.unpack_from("<H", etc, ex.OFF_SONIC_PAL + c * 2)[0]) for c in range(16)]
    sources.extend([
        (SONICN_DIR / "sonicn.app", provenance.sha256_file(SONICN_DIR / "sonicn.app")),
        (SONICN_DIR / "action_char4.bin", provenance.sha256_file(SONICN_DIR / "action_char4.bin")),
        (SONICN_DIR / "etcdata.bin", provenance.sha256_file(SONICN_DIR / "etcdata.bin")),
    ])

    with zipfile.ZipFile(SA2_ZIP, "r") as zf:
        # ART-04: Crisp 24x32 (3x4 tile) character portraits from retail GBA idle sprites
        portrait_specs = [
            ("Sonic", None),
            ("Tails", (99, 0, 0)),
            ("Knuckles", (199, 0, 0)),
            ("Amy", (298, 0, 0)),
        ]
        for ci, (_cname, oam_spec) in enumerate(portrait_specs):
            if oam_spec is None:
                grid = ex.decode_sprite_frame_4bpp(chr4, 0x000000, 32, 40)
                spal12 = sonic_pal12
            else:
                aid, var, fi = oam_spec
                grid, spal12 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
            tw, flat = quantize_portrait_24x32(grid, spal12, char_pals[ci])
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
    pw, ph = 216, 50 + len(ZONE_BANNERS) * 20
    prev = Image.new("RGB", (pw, ph), (0, 17, 68))
    ppx = prev.load()
    for ci in range(4):
        prgb = [kstd.k2ge_to_rgb8(c) for c in char_pals[ci]]
        for y in range(CHAR_H_PX):
            for x in range(CHAR_W_PX):
                v = char_previews[ci][y * CHAR_W_PX + x]
                if v != 0:
                    ppx[8 + ci * 30 + x, 6 + y] = prgb[v]
    for ei, epal in enumerate(emerald_pals):
        ergb = [kstd.k2ge_to_rgb8(c) for c in epal]
        ex0 = 130 + ei * 9
        for y in range(8):
            for x in range(8):
                v = em_flat[y * 8 + x]
                ppx[ex0 + x, 16 + y] = ergb[v]
    b_rgb = [kstd.k2ge_to_rgb8(c) for c in banner_pal]
    for bi, bflat in enumerate(banner_previews):
        by0 = 46 + bi * 20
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
#define SA1_MENU_CHAR_W          3u
#define SA1_MENU_CHAR_H          4u
#define SA1_MENU_CHAR_TILES      48u  /* 4 chars x 12 tiles (24x32 each) */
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
