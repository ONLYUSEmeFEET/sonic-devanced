#!/usr/bin/env python3
"""
update_life_icon.py - Export or import the 16x16 NGPC Sonic lives HUD icon PNG.

Usage:
  python tools/update_life_icon.py            # Import assets/sprites/hud_life_sonic.png -> src/ngpc/spr_render.c
  python tools/update_life_icon.py --export   # Export current s_life_icon_tiles -> assets/sprites/hud_life_sonic.png
  python tools/update_life_icon.py --check    # Verify PNG round-trips identically to s_life_icon_tiles (no write)

Palette (exact K2GE NGPC sprite PAL 0 and PAL 1 colors):
  Transparent: alpha == 0
  PAL 0:
    1 = #000066 (0, 0, 102)     dark blue / outline / eye pupil
    2 = #0044EE (0, 68, 238)    Sonic blue
    3 = #FFFFFF (255, 255, 255) white eye
  PAL 1 (overlay on top-right, bottom-left, bottom-right 8x8 quadrants):
    1 = #995511 (153, 85, 17)   brown chin / muzzle shade
    2 = #FFAA55 (255, 170, 85)  peach skin
    3 = #FF2222 (255, 34, 34)   red
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
from typing import List, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
SPR_RENDER_C = REPO_ROOT / "src" / "ngpc" / "spr_render.c"
DEFAULT_PNG = REPO_ROOT / "assets" / "sprites" / "hud_life_sonic.png"

PAL0_RGB = [
    None,
    (0, 0, 102),      # 1: 0x0600 dark blue / outline
    (0, 68, 238),     # 2: 0x0E40 Sonic blue
    (255, 255, 255),  # 3: 0x0FFF white
]
PAL1_RGB = [
    None,
    (153, 85, 17),    # 1: 0x0159 brown shade
    (255, 170, 85),   # 2: 0x05AF peach skin
    (255, 34, 34),    # 3: 0x022F red
]

# Tile layout in s_life_icon_tiles[7][8]: (palette_index, quadrant_x, quadrant_y, label)
TILE_LAYOUT = [
    (0, 0, 0, "0 (tile 435, PAL 0, top-left): quills + crown"),
    (0, 1, 0, "1 (tile 436, PAL 0, top-right): ears + brow + upper white eye"),
    (0, 0, 1, "2 (tile 437, PAL 0, bottom-left): lower quills + cheek outline"),
    (0, 1, 1, "3 (tile 438, PAL 0, bottom-right): white eye + dark pupil + nose"),
    (1, 1, 0, "4 (tile 439, PAL 1, top-right overlay): peach inner ear"),
    (1, 0, 1, "5 (tile 440, PAL 1, bottom-left overlay): left cheek peach/brown"),
    (1, 1, 1, "6 (tile 441, PAL 1, bottom-right overlay): peach muzzle + brown chin shade"),
]

ARRAY_RE = re.compile(
    r"(static const sn_u16 s_life_icon_tiles\[7\]\[8\]\s*=\s*\{)(.*?)(\};)",
    re.S,
)


def parse_tiles_from_c(text: str) -> List[List[int]]:
    m = ARRAY_RE.search(text)
    if not m:
        raise RuntimeError("Could not find s_life_icon_tiles[7][8] in src/ngpc/spr_render.c")
    rows = re.findall(r"\{([^}]+)\}", m.group(2))
    if len(rows) != 7:
        raise RuntimeError(f"Expected 7 tiles in s_life_icon_tiles, found {len(rows)}")
    tiles = []
    for row in rows:
        vals = [int(v.strip().rstrip("uU"), 0) for v in row.split(",") if v.strip()]
        if len(vals) != 8:
            raise RuntimeError(f"Expected 8 words per tile, found {len(vals)}")
        tiles.append(vals)
    return tiles


def export_png(tiles: List[List[int]], png_path: pathlib.Path) -> None:
    im = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    for tidx, (pal, qx, qy, _) in enumerate(TILE_LAYOUT):
        rgb_lut = PAL0_RGB if pal == 0 else PAL1_RGB
        for r in range(8):
            word = tiles[tidx][r]
            for c in range(8):
                ci = (word >> (14 - c * 2)) & 3
                if ci != 0:
                    rgb = rgb_lut[ci]
                    im.putpixel((qx * 8 + c, qy * 8 + r), (rgb[0], rgb[1], rgb[2], 255))
    png_path.parent.mkdir(parents=True, exist_ok=True)
    im.save(png_path)
    print(f"[OK] Exported {png_path} (16x16 RGBA)")


def nearest_color(r: int, g: int, b: int) -> Tuple[int, int]:
    best_dist = 1 << 30
    best = (0, 1)
    for pal_idx, lut in ((0, PAL0_RGB), (1, PAL1_RGB)):
        for ci in (1, 2, 3):
            cr, cg, cb = lut[ci]
            d = (r - cr) ** 2 + (g - cg) ** 2 + (b - cb) ** 2
            if d < best_dist:
                best_dist = d
                best = (pal_idx, ci)
    return best


def import_png(png_path: pathlib.Path) -> List[List[int]]:
    im = Image.open(png_path).convert("RGBA")
    if im.size != (16, 16):
        raise RuntimeError(f"Expected 16x16 PNG, got {im.size[0]}x{im.size[1]}")

    grids = [
        [[0] * 16 for _ in range(16)],  # PAL 0
        [[0] * 16 for _ in range(16)],  # PAL 1
    ]
    for y in range(16):
        for x in range(16):
            r, g, b, a = im.getpixel((x, y))
            if a < 128:
                continue
            pal_idx, ci = nearest_color(r, g, b)
            if pal_idx == 1 and x < 8 and y < 8:
                raise RuntimeError(
                    f"PAL 1 color at ({x},{y}) falls in top-left 8x8 quadrant, "
                    "which has no PAL 1 overlay sprite slot in spr_render.c."
                )
            grids[pal_idx][y][x] = ci

    tiles: List[List[int]] = []
    for pal, qx, qy, _ in TILE_LAYOUT:
        words = []
        for r in range(8):
            w = 0
            for c in range(8):
                w |= (grids[pal][qy * 8 + r][qx * 8 + c] & 3) << (14 - c * 2)
            words.append(w)
        tiles.append(words)
    return tiles


def format_tiles_block(tiles: List[List[int]]) -> str:
    lines = ["\n"]
    for i, (_, _, _, label) in enumerate(TILE_LAYOUT):
        comma = "," if i < len(TILE_LAYOUT) - 1 else ""
        words = ", ".join(f"0x{w:04X}u" for w in tiles[i])
        lines.append(f"    /* {label} */\n")
        lines.append(f"    {{ {words} }}{comma}\n")
    return "".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description="Export/import 16x16 NGPC Sonic lives HUD icon PNG.")
    ap.add_argument("--png", type=pathlib.Path, default=DEFAULT_PNG, help="Path to 16x16 RGBA PNG")
    ap.add_argument("--export", action="store_true", help="Export s_life_icon_tiles from spr_render.c to PNG")
    ap.add_argument("--check", action="store_true", help="Verify PNG matches spr_render.c without writing")
    args = ap.parse_args()

    c_text = SPR_RENDER_C.read_text(encoding="utf-8")
    current_tiles = parse_tiles_from_c(c_text)

    if args.export:
        export_png(current_tiles, args.png)
        return 0

    new_tiles = import_png(args.png)
    if args.check:
        if new_tiles == current_tiles:
            print(f"[PASS] {args.png} matches s_life_icon_tiles in {SPR_RENDER_C.name} byte-for-byte.")
            return 0
        print(f"[DIFF] {args.png} differs from s_life_icon_tiles in {SPR_RENDER_C.name}.")
        return 1

    new_body = format_tiles_block(new_tiles)
    updated = ARRAY_RE.sub(lambda m: m.group(1) + new_body + m.group(3), c_text, count=1)
    SPR_RENDER_C.write_text(updated, encoding="utf-8")
    print(f"[OK] Updated s_life_icon_tiles in {SPR_RENDER_C} from {args.png}")
    print("     Next: rebuild with powershell -ExecutionPolicy Bypass -File tools\\build.ps1 -Size 4M")
    return 0


if __name__ == "__main__":
    sys.exit(main())
