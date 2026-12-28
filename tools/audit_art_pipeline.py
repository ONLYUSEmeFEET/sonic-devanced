#!/usr/bin/env python3
"""
audit_art_pipeline.py - Automated K2GE Art Gate and fresh contact sheet generator.

Reads live generated tables from build/gen_assets/ (never stale historical captures)
and writes fresh visual verification sheets plus art_gate_report.md to
docs/audit/captures/latest/ (local/gitignored).

Usage:
  python tools/audit_art_pipeline.py
  python tools/audit_art_pipeline.py --metrics-only
  python tools/audit_art_pipeline.py --sheets-only
  python tools/audit_art_pipeline.py --out-dir docs/audit/captures/latest
"""

from __future__ import annotations

import argparse
import math
import pathlib
import re
import statistics
import sys
from typing import Dict, List, Optional, Sequence, Tuple

from PIL import Image, ImageDraw

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import k2ge_art_standard as kstd

GEN_DIR = REPO_ROOT / "build" / "gen_assets"
DEFAULT_OUT_DIR = REPO_ROOT / "docs" / "audit" / "captures" / "latest"

ZONE_PAL_SYMBOLS: Tuple[Tuple[str, str], ...] = (
    ("Z1 NGHZ", "g_nghz1_spr_pals"),
    ("Z2 SBZ",  "g_sbz_spr_pals"),
    ("Z3 CPZ",  "g_cpz_spr_pals"),
    ("Z4 IMZ",  "g_imz_spr_pals"),
    ("Z5 AIZ",  "g_aiz_spr_pals"),
    ("Z6 ERZ/CAZ", "g_z6_spr_pals"),
    ("Z7 XZN",  "g_z7_spr_pals"),
    ("Z7 MOON", "g_moon_spr_pals"),
)

PARALLAX_LABELS: Tuple[str, ...] = (
    "0: Z1 NGHZ",
    "1: Z2 SBZ1",
    "2: Z3 CPZ",
    "3: Z4 IMZ",
    "4: Z5 AIZ",
    "5: Z6 ERZ",
    "6: Z6 CAZ",
    "7: Z7 XZONE",
    "8: Z7 MOON",
    "9: Z2 SBZ2",
    "10: Z4 CAVERN",
)

# Thresholds for hard-fail checks and NEEDS_RETHINK flags
WRAP_SEAM_FAIL_RATIO = 2.00
MIRROR_WARN_MATCH_RATIO = 0.78

_ARR_RE = re.compile(
    r"const\s+(?:sn_)?(?:u16|u8|s8|s16)\s+([A-Za-z0-9_]+)\s*\[[^\]]*\]\s*=\s*\{([^;]*)\}\s*;",
    re.MULTILINE | re.DOTALL,
)
_NUM_RE = re.compile(r"-?0[xX][0-9A-Fa-f]+|-?\d+")
_BANNED_RE = re.compile(r"\bImage\.(?:LANCZOS|BILINEAR)\b|\brgb8_to_k2ge\b")


def parse_c_arrays(path: pathlib.Path) -> Dict[str, List[int]]:
    """Parse simple flat numeric C arrays from a generated .c file."""
    text = path.read_text(encoding="utf-8", errors="ignore")
    out: Dict[str, List[int]] = {}
    for m in _ARR_RE.finditer(text):
        name = m.group(1)
        body = re.sub(r"/\*.*?\*/", "", m.group(2), flags=re.DOTALL)
        body = re.sub(r"//[^\n]*", "", body)
        vals = [int(tok, 0) for tok in _NUM_RE.findall(body)]
        out[name] = vals
    return out


def decode_k2ge_tile_8x8(words8: Sequence[int]) -> List[List[int]]:
    """Decode 8 K2GE 2bpp u16 row words (MSB-first 2-bit pixels) into 8x8 indices."""
    grid: List[List[int]] = []
    for y in range(8):
        w = words8[y] if y < len(words8) else 0
        grid.append([(w >> (14 - x * 2)) & 3 for x in range(8)])
    return grid


def k2ge_rgb(c12: int) -> Tuple[int, int, int]:
    return kstd.k2ge_to_rgb8(c12 & 0x0FFF)


def draw_tile_rgba(
    img: Image.Image,
    dx: int,
    dy: int,
    words8: Sequence[int],
    pal4: Sequence[int],
    hflip: bool = False,
    vflip: bool = False,
) -> None:
    px = img.load()
    grid = decode_k2ge_tile_8x8(words8)
    for y in range(8):
        sy = (7 - y) if vflip else y
        for x in range(8):
            sx = (7 - x) if hflip else x
            ci = grid[sy][sx]
            if ci == 0:
                continue
            r, g, b = k2ge_rgb(pal4[ci])
            tx = dx + x
            ty = dy + y
            if 0 <= tx < img.width and 0 <= ty < img.height:
                px[tx, ty] = (r, g, b, 255)


def check_banned_scaling_all_extractors() -> Tuple[List[str], List[str]]:
    """Scan all active tools/extract_*.py files for LANCZOS/BILINEAR/rgb8_to_k2ge."""
    hard_fails: List[str] = []
    warnings: List[str] = []
    art09_names = {p.name for p in kstd.ART09_COMPLIANT_EXTRACTORS}
    for p in sorted((REPO_ROOT / "tools").glob("extract_*.py")):
        for lineno, line in enumerate(p.read_text(encoding="utf-8", errors="ignore").splitlines(), start=1):
            code = line.split("#", 1)[0]
            m = _BANNED_RE.search(code)
            if m:
                msg = f"{p.name}:{lineno}: banned '{m.group(0)}'"
                if p.name in art09_names:
                    hard_fails.append(msg)
                else:
                    warnings.append(msg)
    return hard_fails, warnings


def check_zone_sprite_palettes(nghz_arrays: Dict[str, List[int]]) -> Tuple[List[str], List[str]]:
    """Verify palette invariants and LOCKED_SHARED_SPR_SLOTS across all 8 zone tables."""
    fails: List[str] = []
    warns: List[str] = []
    ref_pals = nghz_arrays.get("g_nghz1_spr_pals", [])
    if len(ref_pals) != 64:
        return [f"nghz_act1_gfx.c: expected 64 words in g_nghz1_spr_pals, got {len(ref_pals)}"], warns

    for zlabel, sym in ZONE_PAL_SYMBOLS:
        pals = nghz_arrays.get(sym, [])
        if len(pals) != 64:
            fails.append(f"{zlabel} ({sym}): expected 64 words, got {len(pals)}")
            continue
        for slot in range(16):
            p4 = tuple(c & 0x0FFF for c in pals[slot * 4 : slot * 4 + 4])
            ref4 = tuple(c & 0x0FFF for c in ref_pals[slot * 4 : slot * 4 + 4])
            if p4[0] != 0:
                fails.append(f"{zlabel} PAL {slot}: index 0 is 0x{p4[0]:04X} (must be 0x0000)")
            if len(set(p4[1:])) != 3:
                warns.append(
                    f"{zlabel} PAL {slot}: duplicate opaque colors "
                    f"({', '.join(f'0x{c:04X}' for c in p4[1:])})"
                )
            if slot in kstd.LOCKED_SHARED_SPR_SLOTS and sym != "g_nghz1_spr_pals" and p4 != ref4:
                # Moon Zone intentionally swaps Super Sonic's palette into PAL 0 (only Super Sonic is playable).
                if sym == "g_moon_spr_pals" and slot == 0:
                    super_a = tuple(c & 0x0FFF for c in nghz_arrays.get("g_supersonic_pal_a", []))
                    if p4 == super_a:
                        continue
                fails.append(
                    f"BLEED {zlabel} locked shared PAL {slot}: "
                    f"{tuple(hex(c) for c in p4)} != Z1 {tuple(hex(c) for c in ref4)}"
                )
    return fails, warns


def check_character_palettes(
    nghz_arrays: Dict[str, List[int]],
    tails_arrays: Dict[str, List[int]],
    knux_arrays: Dict[str, List[int]],
    amy_arrays: Dict[str, List[int]],
) -> Tuple[List[str], List[str]]:
    """Check PAL 0 / PAL 1 invariants and dark silhouette anchors for all 4 playable chars."""
    fails: List[str] = []
    warns: List[str] = []
    checks = [
        ("Sonic PAL 0", nghz_arrays.get("g_nghz1_spr_pals", [])[0:4], True),
        ("Sonic PAL 1", nghz_arrays.get("g_nghz1_spr_pals", [])[4:8], True),
        ("Super Sonic PAL A", nghz_arrays.get("g_supersonic_pal_a", []), True),
        ("Super Sonic PAL B", nghz_arrays.get("g_supersonic_pal_b", []), True),
        ("Tails PAL 0", tails_arrays.get("g_tails_pal_a", []), True),
        ("Tails PAL 1", tails_arrays.get("g_tails_pal_b", []), True),
        ("Knuckles PAL 0", knux_arrays.get("g_knux_pal_a", []), True),
        ("Knuckles PAL 1", knux_arrays.get("g_knux_pal_b", []), True),
        ("Amy PAL 0", amy_arrays.get("g_amy_pal_a", []), True),
        ("Amy PAL 1", amy_arrays.get("g_amy_pal_b", []), True),
    ]
    for label, p_raw, outline_req in checks:
        if len(p_raw) != 4:
            fails.append(f"{label}: missing or invalid length ({len(p_raw)})")
            continue
        p4 = tuple(c & 0x0FFF for c in p_raw)
        if p4[0] != 0:
            fails.append(f"{label}: slot 0 is 0x{p4[0]:04X}, must be 0x0000")
        if len(set(p4[1:])) != 3:
            fails.append(
                f"{label}: duplicate opaque color ({', '.join(f'0x{c:04X}' for c in p4[1:])})"
            )
        if outline_req and min(kstd.k2ge_perceptual_luma(c) for c in p4[1:]) > kstd.OUTLINE_MAX_PERCEPTUAL_LUMA:
            warns.append(
                f"{label}: no dark outline anchor <= {kstd.OUTLINE_MAX_PERCEPTUAL_LUMA} "
                f"(min={min(kstd.k2ge_perceptual_luma(c) for c in p4[1:])})"
            )
    return fails, warns


def check_ui_font_charset() -> List[str]:
    """Verify static string literals passed to draw_text/draw_text_pal in ui_overlay.c."""
    ui_path = REPO_ROOT / "src" / "ngpc" / "ui_overlay.c"
    if not ui_path.is_file():
        return [f"Missing {ui_path}"]
    allowed = set("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:>/- ")
    fails: List[str] = []
    call_re = re.compile(r'draw_text(?:_pal)?\s*\([^)]*"([^"]*)"')
    for lineno, line in enumerate(ui_path.read_text(encoding="utf-8", errors="ignore").splitlines(), start=1):
        for m in call_re.finditer(line):
            s = m.group(1)
            bad = sorted({ch for ch in s if ch not in allowed})
            if bad:
                fails.append(f"ui_overlay.c:{lineno}: unsupported glyph(s) {bad} in {s!r}")
    return fails


def _render_parallax_strip(
    pals32: Sequence[int],
    tiles: Sequence[int],
    map_words: Sequence[int],
) -> Image.Image:
    """Render one 256x256 (32x32 tiles) SCR2 parallax BG map using slot 0 backdrop."""
    bg_col = k2ge_rgb(pals32[0]) if pals32 else (0, 0, 0)
    map_h = 32 if len(map_words) >= 1024 else 16
    img = Image.new("RGB", (256, map_h * 8), bg_col)
    px = img.load()
    for ty in range(map_h):
        for tx in range(32):
            entry = map_words[ty * 32 + tx]
            # NGPC SCR2 map word: bits 0..8 tile idx (relative to SN_BG_VRAM_BASE=256),
            # bits 9..12 palette (relative to SN_BG_PAL_BASE=4), bit 15 hflip, bit 14 vflip
            tid = (entry & 0x01FF) - 256
            pal_slot = ((entry >> 9) & 0x0F) - 4
            vflip = bool(entry & 0x4000)
            hflip = bool(entry & 0x8000)
            if tid < 0 or (tid + 1) * 8 > len(tiles):
                continue
            if pal_slot < 0 or (pal_slot + 1) * 4 > len(pals32):
                pal_slot = 0
            p4 = pals32[pal_slot * 4 : pal_slot * 4 + 4]
            grid = decode_k2ge_tile_8x8(tiles[tid * 8 : tid * 8 + 8])
            for y in range(8):
                sy = (7 - y) if vflip else y
                for x in range(8):
                    sx = (7 - x) if hflip else x
                    ci = grid[sy][sx]
                    if ci != 0:
                        px[tx * 8 + x, ty * 8 + y] = k2ge_rgb(p4[ci])
    return img


def _col_diff(img: Image.Image, x0: int, x1: int) -> float:
    px = img.load()
    total = 0.0
    for y in range(img.height):
        r0, g0, b0 = px[x0, y]
        r1, g1, b1 = px[x1, y]
        total += abs(r0 - r1) + abs(g0 - g1) + abs(b0 - b1)
    return total / (img.height * 3.0)


def _h_mirror_match_ratio(img: Image.Image) -> float:
    """Measure approximate left-right mirror symmetry across the 256px BG width."""
    px = img.load()
    w, h = img.width, img.height
    close = 0
    total = (w // 2) * h
    for y in range(h):
        for x in range(w // 2):
            r0, g0, b0 = px[x, y]
            r1, g1, b1 = px[w - 1 - x, y]
            if abs(r0 - r1) <= 17 and abs(g0 - g1) <= 17 and abs(b0 - b1) <= 17:
                close += 1
    return close / total if total else 0.0


def parse_parallax_descs(bg_arrays: Dict[str, List[int]]) -> List[Tuple[str, List[int], List[int], List[int]]]:
    """Extract ordered (label, pals32, tiles, map512) tuples from zone_parallax_bg.c."""
    c_path = GEN_DIR / "zone_parallax_bg.c"
    text = c_path.read_text(encoding="utf-8", errors="ignore")
    desc_m = re.search(
        r"g_sn_parallax_bgs\s*\[\s*\d+\s*\]\s*=\s*\{(.*?)\};",
        text,
        flags=re.DOTALL,
    )
    if not desc_m:
        return []
    entry_re = re.compile(r"\{\s*([A-Za-z0-9_]+)\s*,\s*([A-Za-z0-9_]+)\s*,\s*\d+u?\s*,\s*([A-Za-z0-9_]+)\s*\}")
    out: List[Tuple[str, List[int], List[int], List[int]]] = []
    for idx, m in enumerate(entry_re.finditer(desc_m.group(1))):
        p_sym, t_sym, m_sym = m.group(1), m.group(2), m.group(3)
        label = PARALLAX_LABELS[idx] if idx < len(PARALLAX_LABELS) else f"{idx}: {t_sym}"
        out.append((label, bg_arrays.get(p_sym, []), bg_arrays.get(t_sym, []), bg_arrays.get(m_sym, [])))
    return out


def check_parallax_bgs(
    descs: Sequence[Tuple[str, List[int], List[int], List[int]]],
    bg_modes: Sequence[int] = (),
) -> Tuple[List[str], List[str], List[Tuple[str, Image.Image, float, float, int]]]:
    fails: List[str] = []
    warns: List[str] = []
    rendered: List[Tuple[str, Image.Image, float, float, int]] = []
    for idx, (label, pals, tiles, mp) in enumerate(descs):
        if len(pals) < 32 or len(mp) < 1024 or not tiles:
            fails.append(f"Parallax {label}: incomplete data (pals={len(pals)}, tiles={len(tiles)//8}, map={len(mp)})")
            continue
        mode = bg_modes[idx] if idx < len(bg_modes) else 0
        img = _render_parallax_strip(pals, tiles, mp)
        interior = sorted(_col_diff(img, x, x + 1) for x in range(img.width - 1))
        med = statistics.median(interior) if interior else 0.0
        p95 = interior[int(len(interior) * 0.95)] if interior else 0.0
        seam = _col_diff(img, img.width - 1, 0)
        ref_edge = max(med, p95) if mode == 1 else med
        ratio = (seam / ref_edge) if ref_edge >= 0.5 else (seam if seam > 1.0 else 1.0)
        sym = _h_mirror_match_ratio(img)
        rendered.append((label, img, ratio, sym, mode))
        # Enforce wrap-seam continuity strictly on repeating walls (SN_BG_MODE_REPEAT = 1)
        if mode == 1 and ratio > WRAP_SEAM_FAIL_RATIO and seam > 4.0:
            fails.append(f"Parallax {label} (REPEAT): wrap seam ratio {ratio:.2f}x (seam={seam:.1f}, p95={p95:.1f})")
        if sym >= MIRROR_WARN_MATCH_RATIO and label not in ("5: Z6 ERZ", "6: Z6 CAZ", "8: Z7 MOON", "9: Z2 SBZ2"):
            warns.append(f"Parallax {label}: high H-mirror symmetry ({sym * 100:.1f}%)")
    return fails, warns, rendered


def render_palette_bleed_sheet(nghz_arrays: Dict[str, List[int]], out_path: pathlib.Path) -> None:
    cell_w, cell_h = 84, 34
    left_w, top_h = 104, 34
    w = left_w + 16 * cell_w + 8
    h = top_h + len(ZONE_PAL_SYMBOLS) * cell_h + 12
    img = Image.new("RGB", (w, h), (18, 20, 26))
    draw = ImageDraw.Draw(img)
    ref = nghz_arrays.get("g_nghz1_spr_pals", [])

    for slot in range(16):
        x0 = left_w + slot * cell_w
        tag = "LOCK" if slot in kstd.LOCKED_SHARED_SPR_SLOTS else "ZONE"
        col = (240, 200, 90) if tag == "LOCK" else (130, 190, 255)
        draw.text((x0 + 6, 4), f"P{slot} {tag}", fill=col)

    for r_idx, (zlabel, sym) in enumerate(ZONE_PAL_SYMBOLS):
        y0 = top_h + r_idx * cell_h
        draw.text((8, y0 + 10), zlabel, fill=(230, 230, 235))
        pals = nghz_arrays.get(sym, [])
        for slot in range(16):
            x0 = left_w + slot * cell_w
            p4 = pals[slot * 4 : slot * 4 + 4] if len(pals) == 64 else [0, 0, 0, 0]
            ref4 = ref[slot * 4 : slot * 4 + 4] if len(ref) == 64 else [0, 0, 0, 0]
            bleed = (
                slot in kstd.LOCKED_SHARED_SPR_SLOTS
                and sym != "g_nghz1_spr_pals"
                and [c & 0xFFF for c in p4] != [c & 0xFFF for c in ref4]
            )
            for ci in range(4):
                sw_x = x0 + 4 + ci * 19
                col = (40, 40, 48) if ci == 0 else k2ge_rgb(p4[ci])
                draw.rectangle([sw_x, y0 + 4, sw_x + 17, y0 + 20], fill=col, outline=(70, 70, 80))
            if bleed:
                draw.rectangle([x0 + 1, y0 + 1, x0 + cell_w - 2, y0 + cell_h - 2], outline=(255, 60, 60), width=2)
            draw.text((x0 + 4, y0 + 21), f"{p4[1]:03X} {p4[2]:03X} {p4[3]:03X}", fill=(190, 195, 205))

    img.save(out_path)


def render_characters_sheet(
    nghz_arrays: Dict[str, List[int]],
    tails_arrays: Dict[str, List[int]],
    knux_arrays: Dict[str, List[int]],
    amy_arrays: Dict[str, List[int]],
    out_path: pathlib.Path,
) -> None:
    sample_frames = (0, 1, 4, 8, 12, 16, 20, 22, 36, 88)
    scale = 2
    box = 72
    row_h = box * scale + 28
    left_w = 180
    w = left_w + len(sample_frames) * (box * scale + 4) + 12
    h = 40 + 4 * row_h + 12
    img = Image.new("RGB", (w, h), (22, 24, 32))
    draw = ImageDraw.Draw(img)
    draw.text((10, 10), "Live Playable Character Sprites (2x K2GE) - Green Line = Physics off_y=14", fill=(240, 240, 245))

    chars = [
        ("Sonic", nghz_arrays, "g_nghz1_sonic", nghz_arrays.get("g_nghz1_spr_pals", [])[0:4], nghz_arrays.get("g_nghz1_spr_pals", [])[4:8]),
        ("Tails", tails_arrays, "g_tails", tails_arrays.get("g_tails_pal_a", []), tails_arrays.get("g_tails_pal_b", [])),
        ("Knuckles", knux_arrays, "g_knux", knux_arrays.get("g_knux_pal_a", []), knux_arrays.get("g_knux_pal_b", [])),
        ("Amy", amy_arrays, "g_amy", amy_arrays.get("g_amy_pal_a", []), amy_arrays.get("g_amy_pal_b", [])),
    ]

    for r_idx, (name, arrs, pfx, pal0, pal1) in enumerate(chars):
        y0 = 36 + r_idx * row_h
        draw.text((10, y0 + 16), f"{name}", fill=(255, 220, 100))
        draw.text((10, y0 + 36), f"P0: {' '.join(f'{c:03X}' for c in pal0)}", fill=(195, 200, 210))
        draw.text((10, y0 + 52), f"P1: {' '.join(f'{c:03X}' for c in pal1)}", fill=(195, 200, 210))
        starts = arrs.get(f"{pfx}_frame_start", [])
        counts = arrs.get(f"{pfx}_frame_count", [])
        dxs = arrs.get(f"{pfx}_cell_dx", [])
        dys = arrs.get(f"{pfx}_cell_dy", [])
        cpals = arrs.get(f"{pfx}_cell_pal", [])
        tiles = arrs.get(f"{pfx}_tiles", [])
        for c_idx, fi in enumerate(sample_frames):
            cx = left_w + c_idx * (box * scale + 4)
            cell = Image.new("RGBA", (box, box), (36, 40, 52, 255))
            # Floor line at anchor + 14
            ax, ay = box // 2, box // 2 + 6
            dcell = ImageDraw.Draw(cell)
            dcell.line([(0, ay + 14), (box - 1, ay + 14)], fill=(40, 190, 90, 255))
            if fi < len(starts) and fi < len(counts):
                st = starts[fi]
                cnt = counts[fi]
                for k in range(cnt):
                    ci = st + k
                    if ci >= len(dxs) or (ci + 1) * 8 > len(tiles):
                        continue
                    pal = pal1 if (cpals[ci] & 1) else pal0
                    draw_tile_rgba(cell, ax + dxs[ci], ay + dys[ci], tiles[ci * 8 : ci * 8 + 8], pal)
            scaled = cell.resize((box * scale, box * scale), Image.NEAREST)
            img.paste(scaled.convert("RGB"), (cx, y0))
            draw.text((cx + 4, y0 + box * scale + 4), f"f{fi}", fill=(200, 205, 215))

    img.save(out_path)


def render_parallax_sheet(
    rendered: Sequence[Tuple[str, Image.Image, float, float, int]],
    out_path: pathlib.Path,
) -> None:
    if not rendered:
        return
    tile_w, tile_h = 512, 256
    row_h = tile_h + 24
    img = Image.new("RGB", (tile_w + 20, 32 + len(rendered) * row_h), (18, 20, 26))
    draw = ImageDraw.Draw(img)
    draw.text((10, 8), "Live 32x32 Parallax BGs - Left: Native 256x256 Map | Right: 2x Wrap Check (REPEAT) or Viewport Span (PROP)", fill=(240, 240, 245))
    for i, (label, strip, ratio, sym, mode) in enumerate(rendered):
        y0 = 28 + i * row_h
        mode_tag = "REPEAT 2D" if mode == 1 else "PROP NON-WRAP"
        col = (255, 110, 110) if (mode == 1 and ratio > WRAP_SEAM_FAIL_RATIO) else (140, 230, 150)
        draw.text((10, y0), f"{label} [{mode_tag}]  |  seam ratio: {ratio:.2f}x  |  H-mirror: {sym * 100:.1f}%", fill=col)
        img.paste(strip, (10, y0 + 16))
        img.paste(strip, (10 + 256, y0 + 16))
        if mode == 1:
            for y in range(y0 + 16, y0 + 16 + strip.height, 6):
                draw.line([(10 + 256, y), (10 + 256, min(y + 2, y0 + 15 + strip.height))], fill=(255, 70, 70))
    img.save(out_path)


def render_menus_banners_sheet(menu_arrays: Dict[str, List[int]], out_path: pathlib.Path) -> None:
    pals = menu_arrays.get("g_sa1_menu_char_pals", [])
    ctiles = menu_arrays.get("g_sa1_menu_char_tiles", [])
    bpal = menu_arrays.get("g_sa1_menu_banner_pal", [0, 0x000, 0x777, 0xFFF])
    btiles = menu_arrays.get("g_sa1_menu_banner_tiles", [])
    bmaps = menu_arrays.get("g_sa1_menu_banner_maps", [])

    w, h = 640, 480
    img = Image.new("RGB", (w, h), (16, 20, 40))
    draw = ImageDraw.Draw(img)
    draw.text((12, 8), "Live Player Select Portraits (24x32 at 3x) - FLAGGED FOR RUNNING-SPRITE OVERHAUL", fill=(255, 200, 90))
    names = ("Sonic", "Tails", "Knuckles", "Amy")
    for i, nm in enumerate(names):
        card = Image.new("RGBA", (24, 32), (24, 30, 60, 255))
        p4 = pals[i * 4 : i * 4 + 4] if len(pals) >= (i + 1) * 4 else [0, 0x000, 0x777, 0xFFF]
        for ty in range(4):
            for tx in range(3):
                ti = i * 12 + ty * 3 + tx
                if (ti + 1) * 8 <= len(ctiles):
                    draw_tile_rgba(card, tx * 8, ty * 8, ctiles[ti * 8 : ti * 8 + 8], p4)
        scaled = card.resize((72, 96), Image.NEAREST)
        x0 = 20 + i * 140
        img.paste(scaled.convert("RGB"), (x0, 32))
        draw.text((x0 + 8, 134), nm, fill=(230, 230, 240))

    draw.text((12, 160), "Live Stage Intro Zone Banners (144x16 at 2x)", fill=(150, 210, 255))
    bnames = ("NGHZ", "SBZ", "CPZ", "IMZ", "AIZ", "ERZ", "CAZ", "X-ZONE", "MOON")
    for bi, bnm in enumerate(bnames):
        col_i = bi % 2
        row_i = bi // 2
        bx = 16 + col_i * 310
        by = 182 + row_i * 56
        strip = Image.new("RGBA", (144, 16), (30, 48, 88, 255))
        for ty in range(2):
            for tx in range(18):
                idx = bi * 36 + ty * 18 + tx
                if idx >= len(bmaps):
                    continue
                tid = bmaps[idx] & 0x03FF
                if tid > 0 and tid * 8 <= len(btiles):
                    draw_tile_rgba(strip, tx * 8, ty * 8, btiles[(tid - 1) * 8 : tid * 8], bpal)
        img.paste(strip.resize((288, 32), Image.NEAREST).convert("RGB"), (bx, by))
        draw.text((bx, by + 34), bnm, fill=(205, 215, 230))
    img.save(out_path)


def render_boss_xtra_reference_sheet(out_path: pathlib.Path) -> None:
    src_prev = REPO_ROOT / "build" / "ngpc_preview" / "boss_xtra_scr1_3x.png"
    if src_prev.is_file():
        img = Image.open(src_prev).convert("RGB")
        img.save(out_path)


def main() -> int:
    ap = argparse.ArgumentParser(description="Automated K2GE Art Gate & fresh contact sheet generator.")
    ap.add_argument("--metrics-only", action="store_true", help="Run checks and report without rendering PNG sheets.")
    ap.add_argument("--sheets-only", action="store_true", help="Render PNG contact sheets without failing exit code.")
    ap.add_argument("--out-dir", type=pathlib.Path, default=DEFAULT_OUT_DIR, help="Output directory for sheets/report.")
    args = ap.parse_args()

    out_dir: pathlib.Path = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    nghz_arrays = parse_c_arrays(GEN_DIR / "nghz_act1_gfx.c") if (GEN_DIR / "nghz_act1_gfx.c").is_file() else {}
    tails_arrays = parse_c_arrays(GEN_DIR / "tails_gfx.c") if (GEN_DIR / "tails_gfx.c").is_file() else {}
    knux_arrays = parse_c_arrays(GEN_DIR / "knuckles_gfx.c") if (GEN_DIR / "knuckles_gfx.c").is_file() else {}
    amy_arrays = parse_c_arrays(GEN_DIR / "amy_gfx.c") if (GEN_DIR / "amy_gfx.c").is_file() else {}
    menu_arrays = parse_c_arrays(GEN_DIR / "sa1_menu_gfx.c") if (GEN_DIR / "sa1_menu_gfx.c").is_file() else {}
    bg_arrays = parse_c_arrays(GEN_DIR / "zone_parallax_bg.c") if (GEN_DIR / "zone_parallax_bg.c").is_file() else {}

    hard_fails: List[str] = []
    warnings: List[str] = []

    ov_errs = kstd.validate_palette_overrides()
    hard_fails.extend([f"palette_overrides.json: {e}" for e in ov_errs])

    sc_fails, sc_warns = check_banned_scaling_all_extractors()
    hard_fails.extend(sc_fails)
    warnings.extend(sc_warns)

    zp_fails, zp_warns = check_zone_sprite_palettes(nghz_arrays)
    hard_fails.extend(zp_fails)
    warnings.extend(zp_warns)

    cp_fails, cp_warns = check_character_palettes(nghz_arrays, tails_arrays, knux_arrays, amy_arrays)
    hard_fails.extend(cp_fails)
    warnings.extend(cp_warns)

    hard_fails.extend(check_ui_font_charset())

    bg_descs = parse_parallax_descs(bg_arrays) if bg_arrays else []
    bg_modes = bg_arrays.get("g_sn_bg_mode", []) if bg_arrays else []
    bg_fails, bg_warns, bg_rendered = check_parallax_bgs(bg_descs, bg_modes)
    hard_fails.extend(bg_fails)
    warnings.extend(bg_warns)

    rethink_items = [
        ("TITLE_SCREEN", "PLACEHOLDER_MOCKUP", "Pending custom user mock-up (assets/title_mockup.png drop-in path)"),
        ("BOSS_7_X3_EGG_X", "UNIFIED_OAM_DONE", "Unified 32x14 composited rotary shield + 24x32 body + strict Rotary->Eggman->Body OAM priority (34/36 cells, X-Zone SCR1 floor preserved)"),
        ("BOSS_6_EGG_SNAKE", "DONE_WITH_LIMIT", "Kept 2 playable catwalks on SCR1; upsized boss6_body to 24x24 and locked z6 PAL 10 dark outline 0x0112 inside 36/36 OAM budget"),
        ("PARALLAX_32X32_SCROLL", "REIMPLEMENTED", "Upgraded SCR2 parallax BGs to full 32x32 maps with retail GBA proportional non-wrapping vistas and 2D repeating SBZ interior wall"),
    ]

    if not args.metrics_only:
        render_palette_bleed_sheet(nghz_arrays, out_dir / "art_gate_palette_bleed_matrix.png")
        render_characters_sheet(nghz_arrays, tails_arrays, knux_arrays, amy_arrays, out_dir / "art_gate_characters.png")
        render_parallax_sheet(bg_rendered, out_dir / "art_gate_parallax_2x_wraps.png")
        render_menus_banners_sheet(menu_arrays, out_dir / "art_gate_menus_banners.png")
        render_boss_xtra_reference_sheet(out_dir / "art_gate_boss_xtra_scr1.png")

    report_lines = [
        "# Automated K2GE Art Gate Report",
        "",
        f"- Hard failures: **{len(hard_fails)}**",
        f"- Warnings: **{len(warnings)}**",
        f"- NEEDS_RETHINK / Placeholder items: **{len(rethink_items)}**",
        "",
        "## Hard Failures",
    ]
    if hard_fails:
        report_lines.extend([f"- [FAIL] {msg}" for msg in hard_fails])
    else:
        report_lines.append("- None")

    report_lines.extend(["", "## Warnings"])
    if warnings:
        report_lines.extend([f"- [WARN] {msg}" for msg in warnings])
    else:
        report_lines.append("- None")

    report_lines.extend(["", "## NEEDS_RETHINK & Placeholder Queue"])
    for item, status, reason in rethink_items:
        report_lines.append(f"- `{item}` (**{status}**): {reason}")

    report_path = out_dir / "art_gate_report.md"
    report_path.write_text("\n".join(report_lines) + "\n", encoding="utf-8")

    print("\n".join(report_lines))
    print(f"\n[art-gate] Report written to {report_path}")
    if not args.metrics_only:
        print(f"[art-gate] Fresh contact sheets written to {out_dir}")

    if args.sheets_only:
        return 0
    return 1 if hard_fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
