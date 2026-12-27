#!/usr/bin/env python3
"""
k2ge_art_standard.py - Canonical NGPC K2GE Art Conversion Standard (Section 6.2 / ART-09, ART-15).

Single source of truth for all Sonic Devanced asset extractors:
  1. Single-pass GBA BGR555 -> 12-bit K2GE 0x0BGR conversion (c5 >> 1, zero RGB8 round-trips).
  2. Universal 2:4:3 perceptual distance in 4-bit K2GE channel space:
       dist2(a, b) = 2*(dr4^2) + 4*(dg4^2) + 3*(db4^2)
  3. Palette invariants:
       - pal[0] == 0x0000 (hardware transparent)
       - len({c1, c2, c3}) == 3 (zero wasted duplicate slots)
       - Dark silhouette anchor check L = 2*r4 + 4*g4 + 3*b4 <= 18 (0x0222) for active
         character, enemy, boss, and hazard palettes
  4. Locked 16-slot in-stage sprite palette partition (SHARED vs ZONE_OWNED).
  5. Outline-preserving area-box downsamplers operating directly in palette-index,
     12-bit K2GE, or binary-mask space (banning PIL Image.LANCZOS / Image.BILINEAR
     and RGB8 round-trips on pixel art).

Run `python tools/k2ge_art_standard.py --self-test` to validate all invariants,
assets/palette_overrides.json, and extractor compliance.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Dict, Iterable, List, Sequence, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_OVERRIDES_PATH = REPO_ROOT / "assets" / "palette_overrides.json"

# Perceptual luminance ceiling for dark silhouette outlines (0x0222 -> 2*2 + 4*2 + 3*2 = 18)
OUTLINE_MAX_PERCEPTUAL_LUMA = 18

# Canonical 16-slot in-stage sprite palette partition (AUDIT_REPORT.md Section 6.2 #7)
LOCKED_SHARED_SPR_SLOTS = frozenset({0, 1, 2, 3, 5, 7, 8, 11, 12, 14})
ZONE_OWNED_SPR_SLOTS = frozenset({4, 6, 9, 10, 13, 15})

# Extractors audited under ART-09 for banning RGB8 + LANCZOS/BILINEAR round-trips
ART09_COMPLIANT_EXTRACTORS = (
    REPO_ROOT / "tools" / "extract_title_screen.py",
    REPO_ROOT / "tools" / "extract_sa1_menus.py",
    REPO_ROOT / "tools" / "extract_sa1_endings.py",
)

_BANNED_SCALING_RE = re.compile(r"\bImage\.(?:LANCZOS|BILINEAR)\b|\brgb8_to_k2ge\b")


def bgr555_to_k2ge(c15: int) -> int:
    """Convert 15-bit GBA/SonicN BGR555 color to 12-bit NGPC K2GE 0x0BGR in one pass."""
    r4 = (c15 & 0x1F) >> 1
    g4 = ((c15 >> 5) & 0x1F) >> 1
    b4 = ((c15 >> 10) & 0x1F) >> 1
    return (b4 << 8) | (g4 << 4) | r4


def gba_jasc_chan8_to_k2ge4(v8: int) -> int:
    """Recover exact 5-bit GBA channel from sa2-main gbagfx JASC-PAL ((c5 * 255) // 31) and shift >> 1."""
    if v8 <= 0:
        return 0
    if v8 >= 255:
        return 15
    c5 = (v8 * 31 + 254) // 255
    if c5 > 31:
        c5 = 31
    return c5 >> 1


def jasc_rgb8_to_k2ge(r8: int, g8: int, b8: int) -> int:
    """Convert a gbagfx JASC-PAL RGB8 triplet directly to 12-bit K2GE 0x0BGR via c5 >> 1."""
    r4 = gba_jasc_chan8_to_k2ge4(r8)
    g4 = gba_jasc_chan8_to_k2ge4(g8)
    b4 = gba_jasc_chan8_to_k2ge4(b8)
    return (b4 << 8) | (g4 << 4) | r4


def k2ge_channels(c12: int) -> Tuple[int, int, int]:
    """Return 4-bit (r4, g4, b4) channels in 0..15 from a 12-bit K2GE 0x0BGR word."""
    return (c12 & 0xF, (c12 >> 4) & 0xF, (c12 >> 8) & 0xF)


def k2ge_to_rgb8(c12: int) -> Tuple[int, int, int]:
    """Preview-only linear expansion from 12-bit K2GE 0x0BGR to sRGB 8-bit channels."""
    return ((c12 & 0xF) * 17, ((c12 >> 4) & 0xF) * 17, ((c12 >> 8) & 0xF) * 17)


def k2ge_dist2(a: int, b: int) -> int:
    """Universal 2:4:3 weighted squared distance in 4-bit K2GE channel space."""
    dr = (a & 0xF) - (b & 0xF)
    dg = ((a >> 4) & 0xF) - ((b >> 4) & 0xF)
    db = ((a >> 8) & 0xF) - ((b >> 8) & 0xF)
    return 2 * dr * dr + 4 * dg * dg + 3 * db * db


def rgb8_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    """Weighted 2:4:3 squared distance in 8-bit RGB space (identical ratio to k2ge_dist2)."""
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return 2 * dr * dr + 4 * dg * dg + 3 * db * db


def k2ge_perceptual_luma(c12: int) -> int:
    """Section 6.2 perceptual luminance L = 2*r4 + 4*g4 + 3*b4 (range 0..135; 0x0222 == 18)."""
    r4 = c12 & 0xF
    g4 = (c12 >> 4) & 0xF
    b4 = (c12 >> 8) & 0xF
    return 2 * r4 + 4 * g4 + 3 * b4


def k2ge_luma(c12: int) -> int:
    """Fine-grained luminance 30*r4 + 59*g4 + 11*b4 for deterministic dark-to-bright sorting."""
    r4 = c12 & 0xF
    g4 = (c12 >> 4) & 0xF
    b4 = (c12 >> 8) & 0xF
    return r4 * 30 + g4 * 59 + b4 * 11


def nearest_k2ge_index(
    c12: int,
    pal4: Sequence[int],
    *,
    include_bg: bool = False,
    bg_k2ge: int = 0,
) -> Tuple[int, int]:
    """Return (best_index, best_dist2) mapping c12 to pal4[1..3] (and optionally 0=bg_k2ge)."""
    d1 = k2ge_dist2(c12, pal4[1])
    d2 = k2ge_dist2(c12, pal4[2])
    d3 = k2ge_dist2(c12, pal4[3])
    if include_bg:
        best_i = 0
        best_d = k2ge_dist2(c12, bg_k2ge)
        if d1 < best_d:
            best_d, best_i = d1, 1
        if d2 < best_d:
            best_d, best_i = d2, 2
        if d3 < best_d:
            best_d, best_i = d3, 3
        return best_i, best_d
    if d1 <= d2 and d1 <= d3:
        return 1, d1
    if d2 <= d3:
        return 2, d2
    return 3, d3


def assert_distinct_opaque_palette(pal4: Sequence[int], label: str) -> None:
    """Assert pal4 is a valid 4-entry K2GE palette with transparent [0] and 3 distinct opaque colors."""
    if len(pal4) != 4:
        raise ValueError(f"{label}: expected 4 palette entries, got {len(pal4)}")
    if (pal4[0] & 0x0FFF) != 0:
        raise ValueError(f"{label}: slot 0 must be transparent 0x0000, got 0x{pal4[0]:04X}")
    opaque = (pal4[1] & 0x0FFF, pal4[2] & 0x0FFF, pal4[3] & 0x0FFF)
    if len(set(opaque)) != 3:
        raise ValueError(
            f"{label}: opaque colors must be 3 distinct K2GE values, got "
            f"({', '.join(f'0x{c:04X}' for c in opaque)})"
        )


def assert_dark_outline(
    pal4: Sequence[int],
    label: str,
    max_luma: int = OUTLINE_MAX_PERCEPTUAL_LUMA,
) -> None:
    """Assert c1 is a dark silhouette anchor with L = 2*r4 + 4*g4 + 3*b4 <= max_luma (default 18)."""
    assert_distinct_opaque_palette(pal4, label)
    luma = k2ge_perceptual_luma(pal4[1])
    if luma > max_luma:
        raise ValueError(
            f"{label}: outline color c1=0x{pal4[1]:04X} has perceptual luma {luma} > {max_luma}"
        )


def downsample_indexed_grid_outline_preserving(
    grid: Sequence[Sequence[int]],
    src_pal12: Sequence[int],
    dst_w: int,
    dst_h: int,
    *,
    crop_tight: bool = True,
    dark_luma_thresh: int = 24,
    dark_ratio: float = 0.30,
    op_thresh: float = 0.38,
) -> List[List[int]]:
    """
    Area-box downsampler operating strictly in GBA palette-index + 12-bit K2GE space.
    Preserves dark silhouette outlines and resolves non-outline pixels by snapping the
    area-weighted 4-bit K2GE mean to the closest observed source index under 2:4:3 dist2.
    """
    h = len(grid)
    w = len(grid[0]) if h else 0
    if h == 0 or w == 0 or dst_w <= 0 or dst_h <= 0:
        return [[0] * max(0, dst_w) for _ in range(max(0, dst_h))]

    if crop_tight:
        min_x, max_x, min_y, max_y = w, -1, h, -1
        for y in range(h):
            row = grid[y]
            for x in range(w):
                if row[x] != 0:
                    if x < min_x:
                        min_x = x
                    if x > max_x:
                        max_x = x
                    if y < min_y:
                        min_y = y
                    if y > max_y:
                        max_y = y
        if max_x < min_x:
            return [[0] * dst_w for _ in range(dst_h)]
    else:
        min_x, max_x, min_y, max_y = 0, w - 1, 0, h - 1

    src_w = max_x - min_x + 1
    src_h = max_y - min_y + 1
    if src_w == dst_w and src_h == dst_h:
        return [
            [grid[min_y + y][min_x + x] for x in range(dst_w)]
            for y in range(dst_h)
        ]

    pchan = [k2ge_channels(c) for c in src_pal12]
    pluma = [k2ge_perceptual_luma(c) for c in src_pal12]

    out = [[0] * dst_w for _ in range(dst_h)]
    for dy in range(dst_h):
        sy0 = min_y + (dy * src_h) / dst_h
        sy1 = min_y + ((dy + 1) * src_h) / dst_h
        iy0 = int(sy0)
        iy1 = min(max_y + 1, max(iy0 + 1, int(sy1 + 0.9999)))
        for dx in range(dst_w):
            sx0 = min_x + (dx * src_w) / dst_w
            sx1 = min_x + ((dx + 1) * src_w) / dst_w
            ix0 = int(sx0)
            ix1 = min(max_x + 1, max(ix0 + 1, int(sx1 + 0.9999)))

            opaque: List[Tuple[int, float]] = []
            tot_area = 0.0
            op_area = 0.0
            for sy in range(iy0, iy1):
                wy = min(sy + 1.0, sy1) - max(float(sy), sy0)
                if wy <= 0.0:
                    continue
                row = grid[sy]
                for sx in range(ix0, ix1):
                    wx = min(sx + 1.0, sx1) - max(float(sx), sx0)
                    if wx <= 0.0:
                        continue
                    a = wx * wy
                    tot_area += a
                    v = row[sx]
                    if v != 0:
                        op_area += a
                        opaque.append((v, a))

            if op_area < tot_area * op_thresh or not opaque:
                out[dy][dx] = 0
                continue

            dark_w = sum(a for v, a in opaque if pluma[v] <= dark_luma_thresh)
            if dark_w >= op_area * dark_ratio:
                dark_cands: Dict[int, float] = {}
                for v, a in opaque:
                    if pluma[v] <= dark_luma_thresh:
                        dark_cands[v] = dark_cands.get(v, 0.0) + a
                out[dy][dx] = max(dark_cands.items(), key=lambda kv: (kv[1], -kv[0]))[0]
                continue

            ar = sum(pchan[v][0] * a for v, a in opaque) / op_area
            ag = sum(pchan[v][1] * a for v, a in opaque) / op_area
            ab = sum(pchan[v][2] * a for v, a in opaque) / op_area
            seen_vs = sorted({v for v, _ in opaque})
            out[dy][dx] = min(
                seen_vs,
                key=lambda v: (
                    2.0 * (pchan[v][0] - ar) ** 2
                    + 4.0 * (pchan[v][1] - ag) ** 2
                    + 3.0 * (pchan[v][2] - ab) ** 2
                ),
            )
    return out


def downsample_k2ge_grid_outline_preserving(
    grid_k2ge: Sequence[Sequence[int]],
    dst_w: int,
    dst_h: int,
    *,
    transparent_val: int = -1,
    dark_luma_thresh: int = 24,
    dark_ratio: float = 0.40,
    op_thresh: float = 0.38,
) -> List[List[int]]:
    """
    Area-box resampler operating directly on a 2D grid of 12-bit K2GE colors (with
    transparent_val=-1 for transparent pixels). Every output pixel is guaranteed to be
    an exact observed source 12-bit K2GE color (zero RGB8/LANCZOS/BILINEAR halos).
    """
    src_h = len(grid_k2ge)
    src_w = len(grid_k2ge[0]) if src_h else 0
    if src_h == 0 or src_w == 0 or dst_w <= 0 or dst_h <= 0:
        return [[transparent_val] * max(0, dst_w) for _ in range(max(0, dst_h))]
    if src_w == dst_w and src_h == dst_h:
        return [list(row) for row in grid_k2ge]

    out = [[transparent_val] * dst_w for _ in range(dst_h)]
    chan_cache: Dict[int, Tuple[int, int, int]] = {}
    luma_cache: Dict[int, int] = {}

    def get_chan(c: int) -> Tuple[int, int, int]:
        ch = chan_cache.get(c)
        if ch is None:
            ch = k2ge_channels(c)
            chan_cache[c] = ch
        return ch

    def get_luma(c: int) -> int:
        lm = luma_cache.get(c)
        if lm is None:
            lm = k2ge_perceptual_luma(c)
            luma_cache[c] = lm
        return lm

    for dy in range(dst_h):
        sy0 = (dy * src_h) / dst_h
        sy1 = ((dy + 1) * src_h) / dst_h
        iy0 = int(sy0)
        iy1 = min(src_h, max(iy0 + 1, int(sy1 + 0.9999)))
        for dx in range(dst_w):
            sx0 = (dx * src_w) / dst_w
            sx1 = ((dx + 1) * src_w) / dst_w
            ix0 = int(sx0)
            ix1 = min(src_w, max(ix0 + 1, int(sx1 + 0.9999)))

            weights: Dict[int, float] = {}
            tot_area = 0.0
            op_area = 0.0
            for sy in range(iy0, iy1):
                wy = min(sy + 1.0, sy1) - max(float(sy), sy0)
                if wy <= 0.0:
                    continue
                row = grid_k2ge[sy]
                for sx in range(ix0, ix1):
                    wx = min(sx + 1.0, sx1) - max(float(sx), sx0)
                    if wx <= 0.0:
                        continue
                    a = wx * wy
                    tot_area += a
                    c = row[sx]
                    if c != transparent_val:
                        op_area += a
                        weights[c] = weights.get(c, 0.0) + a

            if op_area < tot_area * op_thresh or not weights:
                out[dy][dx] = transparent_val
                continue

            if len(weights) == 1:
                out[dy][dx] = next(iter(weights))
                continue

            if dark_luma_thresh >= 0:
                dark_w = 0.0
                best_dark = -1
                best_dark_w = -1.0
                for c, w in weights.items():
                    if get_luma(c) <= dark_luma_thresh:
                        dark_w += w
                        if w > best_dark_w or (w == best_dark_w and c < best_dark):
                            best_dark_w = w
                            best_dark = c
                if dark_w >= op_area * dark_ratio and best_dark >= 0:
                    out[dy][dx] = best_dark
                    continue

            ar = 0.0
            ag = 0.0
            ab = 0.0
            for c, w in weights.items():
                r4, g4, b4 = get_chan(c)
                ar += r4 * w
                ag += g4 * w
                ab += b4 * w
            ar /= op_area
            ag /= op_area
            ab /= op_area

            best_c = -1
            best_d = 1e18
            best_w = -1.0
            for c, w in weights.items():
                r4, g4, b4 = get_chan(c)
                d = 2.0 * (r4 - ar) ** 2 + 4.0 * (g4 - ag) ** 2 + 3.0 * (b4 - ab) ** 2
                if d < best_d - 1e-9 or (abs(d - best_d) <= 1e-9 and (w > best_w or (w == best_w and c < best_c))):
                    best_d = d
                    best_c = c
                    best_w = w
            out[dy][dx] = best_c
    return out


def downsample_binary_mask_outline_preserving(
    mask_grid: Sequence[Sequence[int]],
    dst_w: int,
    dst_h: int,
    *,
    fg_thresh: float = 0.35,
) -> List[List[int]]:
    """
    Area-box binary foreground mask resampler for 1px-stroke UI banners and silhouettes.
    Avoids PIL BILINEAR blur holes while preserving crisp stroke coverage.
    """
    src_h = len(mask_grid)
    src_w = len(mask_grid[0]) if src_h else 0
    if src_h == 0 or src_w == 0 or dst_w <= 0 or dst_h <= 0:
        return [[0] * max(0, dst_w) for _ in range(max(0, dst_h))]
    if src_w == dst_w and src_h == dst_h:
        return [[1 if v else 0 for v in row] for row in mask_grid]

    out = [[0] * dst_w for _ in range(dst_h)]
    for dy in range(dst_h):
        sy0 = (dy * src_h) / dst_h
        sy1 = ((dy + 1) * src_h) / dst_h
        iy0 = int(sy0)
        iy1 = min(src_h, max(iy0 + 1, int(sy1 + 0.9999)))
        for dx in range(dst_w):
            sx0 = (dx * src_w) / dst_w
            sx1 = ((dx + 1) * src_w) / dst_w
            ix0 = int(sx0)
            ix1 = min(src_w, max(ix0 + 1, int(sx1 + 0.9999)))
            tot_area = 0.0
            fg_area = 0.0
            for sy in range(iy0, iy1):
                wy = min(sy + 1.0, sy1) - max(float(sy), sy0)
                if wy <= 0.0:
                    continue
                row = mask_grid[sy]
                for sx in range(ix0, ix1):
                    wx = min(sx + 1.0, sx1) - max(float(sx), sx0)
                    if wx <= 0.0:
                        continue
                    a = wx * wy
                    tot_area += a
                    if row[sx]:
                        fg_area += a
            out[dy][dx] = 1 if (tot_area > 0.0 and fg_area >= tot_area * fg_thresh) else 0
    return out


def _parse_hex_k2ge(v) -> int:
    if isinstance(v, int):
        val = v
    else:
        val = int(str(v), 0)
    if val < 0 or val > 0x0FFF:
        raise ValueError(f"K2GE color out of 12-bit range 0x0000..0x0FFF: {v!r}")
    return val


def validate_palette_overrides(path: pathlib.Path = DEFAULT_OVERRIDES_PATH) -> List[str]:
    """Validate schema, 12-bit K2GE range, distinct opaque colors, and outline anchors."""
    errors: List[str] = []
    if not path.is_file():
        return [f"Missing overrides file: {path}"]
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except Exception as exc:
        return [f"Failed to parse {path}: {exc}"]

    entries = data.get("overrides", [])
    if not isinstance(entries, list) or not entries:
        return [f"{path}: 'overrides' must be a non-empty list"]

    seen_keys = set()
    for idx, entry in enumerate(entries):
        for req in ("zone", "layer", "slot", "colors", "reason"):
            if req not in entry:
                errors.append(f"entry[{idx}] missing required field '{req}'")
                continue
        if any(req not in entry for req in ("zone", "layer", "slot", "colors", "reason")):
            continue
        key = (str(entry["zone"]), str(entry["layer"]), int(entry["slot"]))
        label = f"{key[0]}/{key[1]}/{key[2]}"
        if key in seen_keys:
            errors.append(f"{label}: duplicate override entry")
        seen_keys.add(key)

        if not str(entry["reason"]).strip():
            errors.append(f"{label}: empty reason string")

        raw_colors = entry["colors"]
        if not isinstance(raw_colors, list) or len(raw_colors) not in (1, 4):
            errors.append(f"{label}: colors must have length 1 (backdrop) or 4 (K2GE subpalette)")
            continue
        try:
            colors = tuple(_parse_hex_k2ge(c) for c in raw_colors)
        except Exception as exc:
            errors.append(f"{label}: {exc}")
            continue

        if len(colors) == 4:
            try:
                assert_distinct_opaque_palette(colors, label)
            except ValueError as exc:
                errors.append(str(exc))
            if entry.get("outline_required", False):
                try:
                    assert_dark_outline(colors, label)
                except ValueError as exc:
                    errors.append(str(exc))
    return errors


def check_art09_extractors(paths: Iterable[pathlib.Path] = ART09_COMPLIANT_EXTRACTORS) -> List[str]:
    """Verify Title, Menus, and Endings extractors contain zero LANCZOS/BILINEAR/rgb8_to_k2ge calls."""
    errors: List[str] = []
    for p in paths:
        if not p.is_file():
            errors.append(f"Missing extractor: {p}")
            continue
        for lineno, line in enumerate(p.read_text(encoding="utf-8").splitlines(), start=1):
            code = line.split("#", 1)[0]
            m = _BANNED_SCALING_RE.search(code)
            if m:
                errors.append(f"{p.name}:{lineno}: banned ART-09 construct '{m.group(0)}'")
    return errors


def run_self_test() -> int:
    # 1. Single-pass c5 >> 1 check for all 32 channel levels
    for c5 in range(32):
        k = bgr555_to_k2ge(c5 | (c5 << 5) | (c5 << 10))
        exp = c5 >> 1
        assert k2ge_channels(k) == (exp, exp, exp), f"bgr555_to_k2ge failed at c5={c5}"
        v8 = (c5 * 255) // 31
        assert gba_jasc_chan8_to_k2ge4(v8) == exp, f"gba_jasc_chan8_to_k2ge4 failed at c5={c5} (v8={v8})"

    # 2. Universal 2:4:3 perceptual distance and luma checks
    assert k2ge_dist2(0x0000, 0x0001) == 2
    assert k2ge_dist2(0x0000, 0x0010) == 4
    assert k2ge_dist2(0x0000, 0x0100) == 3
    assert k2ge_perceptual_luma(0x0222) == OUTLINE_MAX_PERCEPTUAL_LUMA
    assert LOCKED_SHARED_SPR_SLOTS | ZONE_OWNED_SPR_SLOTS == frozenset(range(16))
    assert not (LOCKED_SHARED_SPR_SLOTS & ZONE_OWNED_SPR_SLOTS)

    # 3. Palette assertions catch duplicate opaque colors and bright outlines
    assert_distinct_opaque_palette((0x0000, 0x0112, 0x0F40, 0x0FFF), "ok_pal")
    assert_distinct_opaque_palette((0x0000, 0x0000, 0x00A0, 0x0FFF), "ok_black_outline")
    assert_dark_outline((0x0000, 0x0222, 0x00BF, 0x0FFF), "ok_outline")
    try:
        assert_distinct_opaque_palette((0x0000, 0x0CFC, 0x0FFF, 0x0FFF), "dup_pal")
        raise AssertionError("Duplicate opaque color was not rejected")
    except ValueError:
        pass
    try:
        assert_dark_outline((0x0000, 0x0333, 0x0777, 0x0FFF), "bright_outline")
        raise AssertionError("Bright outline > 18 was not rejected")
    except ValueError:
        pass

    # 4. Downsampler preserves 1px dark outline and emits strictly observed K2GE colors
    grid_k = [
        [0x0112, 0x0F40, 0x0F40, 0x0FFF],
        [0x0112, 0x0F40, 0x0F40, 0x0FFF],
        [0x0112, 0x0F40, 0x0F40, 0x0FFF],
        [0x0112, 0x0F40, 0x0F40, 0x0FFF],
    ]
    ds_k = downsample_k2ge_grid_outline_preserving(grid_k, 2, 2, dark_ratio=0.40)
    assert ds_k[0][0] == 0x0112, f"Expected dark outline preserved, got 0x{ds_k[0][0]:04X}"
    assert all(c in {0x0112, 0x0F40, 0x0FFF} for row in ds_k for c in row)

    # 5. Validate centralized palette_overrides.json
    ov_errs = validate_palette_overrides(DEFAULT_OVERRIDES_PATH)
    if ov_errs:
        for e in ov_errs:
            print(f"[FAIL] palette_overrides.json: {e}", file=sys.stderr)
        return 1

    # 6. Validate ART-09 extractors have zero LANCZOS / BILINEAR / rgb8_to_k2ge
    ex_errs = check_art09_extractors()
    if ex_errs:
        for e in ex_errs:
            print(f"[FAIL] art09: {e}", file=sys.stderr)
        return 1

    ov_count = len(json.loads(DEFAULT_OVERRIDES_PATH.read_text(encoding="utf-8")).get("overrides", []))
    print(
        f"[PASS] k2ge_art_standard self-test: single-pass c5>>1, 2:4:3 dist2, "
        f"palette/outline assertions, {ov_count} palette_overrides.json entries, "
        f"and {len(ART09_COMPLIANT_EXTRACTORS)} ART-09 extractors verified."
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Validate the NGPC K2GE Art Conversion Standard.")
    ap.add_argument("--self-test", action="store_true", help="Run standard self-tests and static checks.")
    args = ap.parse_args()
    if args.self_test or len(sys.argv) == 1:
        return run_self_test()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
