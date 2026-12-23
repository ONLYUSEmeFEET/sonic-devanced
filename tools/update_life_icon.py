#!/usr/bin/env python3
"""
update_life_icon.py - Export or import the 16x16 NGPC Sonic lives HUD icon PNG.

Integrated with tools/sprite_studio.py and src/ngpc/spr_render.c (live 5-tile
s_life_icon_tiles[5][8] layout at VRAM 459..463).

Usage:
  python tools/update_life_icon.py            # Import assets/sprites/hud/hud_life_sonic.png -> spr_render.c
  python tools/update_life_icon.py --export   # Export s_life_icon_tiles -> assets/sprites/hud/hud_life_sonic.png
  python tools/update_life_icon.py --check    # Verify PNG matches s_life_icon_tiles (no write)
"""

from __future__ import annotations

import argparse
import pathlib
import sys

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "tools"))

import sprite_studio as ss  # noqa: E402

DEFAULT_PNG = REPO_ROOT / "assets" / "sprites" / "hud" / "hud_life_sonic.png"
LEGACY_PNG = REPO_ROOT / "assets" / "sprites" / "hud_life_sonic.png"


def main() -> int:
    ap = argparse.ArgumentParser(description="Export/import 16x16 NGPC Sonic lives HUD icon PNG.")
    ap.add_argument("--png", type=pathlib.Path, default=None, help="Path to 16x16 RGBA PNG")
    ap.add_argument("--export", action="store_true", help="Export s_life_icon_tiles from spr_render.c to PNG")
    ap.add_argument("--check", action="store_true", help="Verify PNG matches spr_render.c without writing")
    ap.add_argument("--quantize", action="store_true", help="Snap non-exact RGB pixels to nearest PAL 0/1 color")
    args = ap.parse_args()

    pals = ss.load_all_palettes()
    pal0, pal1 = pals["nghz"][0], pals["nghz"][1]
    c_text = ss.SPR_RENDER_C.read_text(encoding="utf-8")
    current_tiles = ss.parse_life_icon_tiles(c_text)

    png_path = args.png
    if png_path is None:
        if args.export or DEFAULT_PNG.is_file() or not LEGACY_PNG.is_file():
            png_path = DEFAULT_PNG
        else:
            png_path = LEGACY_PNG

    if args.export:
        im = ss.render_life_icon_rgba(current_tiles, pal0, pal1)
        png_path.parent.mkdir(parents=True, exist_ok=True)
        im.save(png_path)
        print(f"[OK] Exported {png_path} (16x16 RGBA, 5-tile layout)")
        return 0

    im = Image.open(png_path)
    new_tiles = ss.encode_life_icon_rgba(im, pal0, pal1, args.quantize, str(png_path))
    if args.check:
        if new_tiles == current_tiles:
            print(f"[PASS] {png_path} matches s_life_icon_tiles in {ss.SPR_RENDER_C.name} byte-for-byte.")
            return 0
        print(f"[DIFF] {png_path} differs from s_life_icon_tiles in {ss.SPR_RENDER_C.name}.")
        return 1

    ss.patch_life_icon(new_tiles)
    ov = ss.load_saved_overrides()
    ov["hud_life"] = new_tiles
    ss.save_overrides(ov)
    print(f"[OK] Updated s_life_icon_tiles in {ss.SPR_RENDER_C} from {png_path}")
    print("     Next: rebuild with powershell -ExecutionPolicy Bypass -File tools\\build.ps1 -Size 4M")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
