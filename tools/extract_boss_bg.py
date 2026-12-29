#!/usr/bin/env python3
"""
extract_boss_bg.py - Extract canonical 1:1 retail Sonic Advance / SonicN boss
chassis frames directly from SHA-256 verified sonicn.app + action_char4.bin
into multi-palette K2GE 2bpp SCR2 tiles (SCR2 palettes 4..11, matching
extract_parallax_bg.py) with per-boss tile deduplication across frames.

Inputs (SHA-256 verified against manifests/canonical_sonicn_v1.0.14.sha256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin

Outputs:
  - build/gen_assets/boss_scr2_gfx.h
  - build/gen_assets/boss_scr2_gfx.c (data arrays in Chip 1 f_const2)
  - build/ngpc_preview/boss_scr2_3x.png (side-by-side Retail GBA vs K2GE 2bpp)
"""

from __future__ import annotations

import itertools
import pathlib
import re
import struct
import sys
from typing import Dict, List, Optional, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_nghz_assets as ex  # noqa: E402
import k2ge_art_standard as kstd  # noqa: E402
import k2ge_palette_from_gba as kpal  # noqa: E402
import provenance  # noqa: E402

GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

SCR2_PAL_BASE = 4   # SCR2 palettes 4..11 (8 palettes); 0..2 reserved for ui_overlay
SCR2_PAL_COUNT = 8
VRAM_BG_END = 320   # SCR2 tiles occupy free zone slots ..319 (320+ reserved for FG/OBJ/UI)

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""

# Verified per-zone SCR1 FG gfx files + special SCR1 slot ceilings (must match extract_parallax_bg.py)
ZONE_SCR1_GUARDS: Dict[str, Tuple[List[str], int, int]] = {
    # zone_key: (gfx_files, special_scr1_ceil, preview_backdrop_k2ge)
    "z1_nghz":  (["nghz_act1_gfx.c", "nghz_act2_gfx.c"], 0,   0x0FC4),
    "z2_sbz":   (["sbz_act1_gfx.c", "sbz_act2_gfx.c"],   0,   0x0211),
    "z3_cpz":   (["cpz_act1_gfx.c", "cpz_act2_gfx.c"],   202, 0x0301),  # CPZ2_BOSS3_PIPE 166..202
    "z4_imz":   (["imz_act1_gfx.c", "imz_act2_gfx.c"],   0,   0x0FC4),
    "z6_caz":   (["z6_act2_gfx.c"],                      0,   0x0323),
    "z7_xzone": (["z7_act1_gfx.c"],                      106, 0x0410),  # SN_Z7_FALL 101..106
}

# Ordered to match SnBossScr2Id in src/core/sn_boss_scr2.h:
#   0: SN_BOSS_SCR2_Z1
#   1: SN_BOSS_SCR2_Z3
#   2: SN_BOSS_SCR2_Z4
#   3: SN_BOSS_SCR2_Z6
#   4: SN_BOSS_SCR2_Z7_X1
#   5: SN_BOSS_SCR2_Z7_X2
#   6: SN_BOSS_SCR2_Z7_X3
#   7: SN_BOSS_SCR2_Z2
#
# All 8 bosses (Z1, Z2, Z3, Z4, Z6, Z7-X1, Z7-X2, Z7-X3) are exported at 1:1 native scale.
# Each frame entry is (aid, var, fi) or (aid, var, fi, dy_shift) for tile-aligned compositing.
BOSS_SCR2_SPECS: List[Dict[str, object]] = [
    {
        "enum_name": "SN_BOSS_SCR2_Z1",
        "c_name":    "z1",
        "label":     "Z1 Egg Hammer Tank II",
        "zone_key":  "z1_nghz",
        "frames":    [
            (607, 0, 0),  # SA1_ANIM_BOSS_1_BODY (72x56, ox=40, oy=56)
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z3",
        "c_name":    "z3",
        "label":     "Z3 Egg Ball",
        "zone_key":  "z3_cpz",
        "frames":    [
            (624, 0, 0),  # SA1_ANIM_BOSS_3_MOBILE (48x48, ox=24, oy=24)
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z4",
        "c_name":    "z4",
        "label":     "Z4 Egg Spider",
        "zone_key":  "z4_imz",
        "frames":    [
            (628, 0, 0),  # frame 0: SA1_ANIM_BOSS_4 walk 0 (64x64, ox=32, oy=0)
            (628, 0, 2),  # frame 1: SA1_ANIM_BOSS_4 walk 1 (64x64, ox=32, oy=0)
            (628, 1, 0),  # frame 2: SA1_ANIM_BOSS_4 ceiling shake (64x64, ox=32, oy=0)
            (626, 0, 0),  # frame 3: SA1_ANIM_BOSS_4_BODY defeated body (64x48, ox=32, oy=-16 -> y=16..63)
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z6",
        "c_name":    "z6",
        "label":     "Z6 Egg Snake",
        "zone_key":  "z6_caz",
        "frames":    [
            (662, 2, 0),  # frame 0: SA1_ANIM_BOSS_6_BODY v2 normal (V-flip for v3)
            (662, 0, 0),  # frame 1: SA1_ANIM_BOSS_6_BODY v0 mid-flip armor
            (662, 1, 0),  # frame 2: SA1_ANIM_BOSS_6_BODY v1 mid-flip dome
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z7_X1",
        "c_name":    "z7_x1",
        "label":     "Z7-X1 Egg Wrecker",
        "zone_key":  "z7_xzone",
        "frames":    [
            (684, 0, 0),  # SA1_ANIM_BOSS_X1_EGGMOBILE (48x40, ox=23, oy=20)
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z7_X2",
        "c_name":    "z7_x2",
        "label":     "Z7-X2 Egg Drillster",
        "zone_key":  "z7_xzone",
        "frames":    [
            (682, 0, 0),  # SA1_ANIM_BOSS_X2_EGGDRILLSTER (72x48, ox=36, oy=24)
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z7_X3",
        "c_name":    "z7_x3",
        "label":     "Z7-X3 Egg X",
        "zone_key":  "z7_xzone",
        "frames":    [
            (687, 0, 0),  # frame 0: SA1_ANIM_EGGX_BODY f0 (48x56, ox=24, oy=30)
            (687, 0, 1),  # frame 1: SA1_ANIM_EGGX_BODY f1 (48x56, ox=24, oy=30)
        ],
    },
    {
        "enum_name": "SN_BOSS_SCR2_Z2",
        "c_name":    "z2",
        "label":     "Z2 Egg Press",
        "zone_key":  "z2_sbz",
        "frames":    [
            (620, 0, 0,   0),  # frame 0: stand (48x72, ox=24, oy=70, rel_y=-67..+1)
            (620, 1, 2,   0),  # frame 1: coil  (48x56, ox=24, oy=54 -> y=16..71, rel_y=-47..+1)
            (620, 1, 0,   0),  # frame 2: jump  (48x72, ox=24, oy=70, rel_y=-70..+1)
            (621, 0, 0, -14),  # frame 3: nospr (48x40, ox=24, oy=24, dy_shift=-14 -> y=32..71, rel_y=-35..+1; caller passes wy+14)
            (620, 1, 1,   0),  # frame 4: mid_coil (48x56, ox=24, oy=54 -> y=16..71, rel_y=-54..+1)
        ],
    },
]


def detect_zone_vram_base(zone_key: str) -> Tuple[int, int]:
    """
    Compute exact free SCR2 VRAM base (vram_base..319) directly from generated
    zone FG gfx files and special SCR1 slot ceilings. Never guesses.
    Returns (vram_base, free_tile_budget).
    """
    gfx_files, special_ceil, _bd = ZONE_SCR1_GUARDS[zone_key]
    max_used = special_ceil
    found_any = False
    for fn in gfx_files:
        p = GEN_DIR / fn
        if not p.is_file():
            raise FileNotFoundError(
                f"[extract_boss_bg] Missing zone FG gfx file required to verify VRAM budget: {p}"
            )
        txt = p.read_text(encoding="utf-8", errors="ignore")
        m = re.search(r"rom_to_slot\[\d+\]\s*=\s*\{([^}]+)\}", txt)
        if not m:
            raise RuntimeError(f"[extract_boss_bg] Could not find rom_to_slot table in {p}")
        nums = [int(x.rstrip("uU"), 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", m.group(1))]
        if nums:
            found_any = True
            max_used = max(max_used, max(nums))
    if not found_any:
        raise RuntimeError(f"[extract_boss_bg] No SCR1 tile slots found for zone {zone_key}")
    vram_base = max_used + 1
    free_budget = VRAM_BG_END - vram_base
    if vram_base < 1 or free_budget <= 0:
        raise RuntimeError(
            f"[extract_boss_bg] {zone_key}: invalid VRAM base {vram_base} (max_used={max_used})"
        )
    return vram_base, free_budget


def encode_tile_words(idx64: Sequence[int]) -> List[int]:
    """Encode 64 2bpp pixel indices (row-major 8x8) into 8 big-endian-pixel K2GE u16 words."""
    words: List[int] = []
    for r in range(8):
        w = 0
        for c in range(8):
            w |= (idx64[r * 8 + c] & 3) << (14 - 2 * c)
        words.append(w)
    return words


def flip_idx64(idx64: Sequence[int], hf: int, vf: int) -> Tuple[int, ...]:
    out = [0] * 64
    for r in range(8):
        sr = (7 - r) if vf else r
        for c in range(8):
            sc = (7 - c) if hf else c
            out[r * 8 + c] = idx64[sr * 8 + sc]
    return tuple(out)


def _pixel_weight(k12: int) -> int:
    """Slightly boost dark silhouette outlines so 1px edges never drop during 2bpp palette selection."""
    if kstd.k2ge_perceptual_luma(k12) <= kstd.OUTLINE_MAX_PERCEPTUAL_LUMA:
        return 2
    return 1


def choose_8_boss_palettes(
    tile_hists: List[List[Tuple[int, int]]],
) -> List[Tuple[int, int, int, int]]:
    """
    Pick 8 K2GE 3-color+transparent palettes directly in 12-bit K2GE space
    minimizing weighted perceptual k2ge_dist2 across all non-empty 8x8 tiles.
    """
    non_empty = [items for items in tile_hists if items]
    if not non_empty:
        return [(0, 0x000, 0x777, 0xFFF)] * SCR2_PAL_COUNT

    freq: Dict[int, int] = {}
    cand_set = set()
    weighted_tiles: List[List[Tuple[int, int]]] = []

    for items in non_empty:
        w_items = [(ck, cnt * _pixel_weight(ck)) for ck, cnt in items]
        weighted_tiles.append(w_items)
        counts = dict(items)
        for ck, cnt in items:
            freq[ck] = freq.get(ck, 0) + cnt

        cols_unique = [c for c, _ in items]
        if len(cols_unique) <= 3:
            tri = sorted(cols_unique, key=kpal.k2ge_luma)
            while len(tri) < 3:
                tri.append(tri[-1])
            cand_set.add((0, tri[0], tri[1], tri[2]))
        else:
            cand_set.add(kpal.reduce_color_hist_to_3(counts))
            # Enumerate triples from the tile's top-5 colors (including darkest outline)
            top_cols = cols_unique[:5]
            darkest = min(cols_unique, key=kpal.k2ge_luma)
            if darkest not in top_cols:
                top_cols = top_cols[:4] + [darkest]
            for comb in itertools.combinations(top_cols, 3):
                tri = sorted(comb, key=kpal.k2ge_luma)
                cand_set.add((0, tri[0], tri[1], tri[2]))

    # Also include all 3-color combinations of the boss's 12 most frequent colors
    # (small set since a single 4bpp boss has <= 15 opaque colors total)
    global_cols = [c for c, _ in sorted(freq.items(), key=lambda kv: (-kv[1], kv[0]))]
    for comb in itertools.combinations(global_cols[:12], 3):
        tri = sorted(comb, key=kpal.k2ge_luma)
        cand_set.add((0, tri[0], tri[1], tri[2]))

    candidates = sorted(cand_set)
    all_k = sorted(freq.keys())
    dist_cache: Dict[Tuple[int, int], int] = {}
    for a in all_k:
        for b in all_k:
            dist_cache[(a, b)] = kstd.k2ge_dist2(a, b)

    def tile_err(w_items: List[Tuple[int, int]], p: Tuple[int, int, int, int]) -> int:
        p1, p2, p3 = p[1], p[2], p[3]
        tot = 0
        for ck, wcnt in w_items:
            d1 = dist_cache[(ck, p1)]
            d2 = dist_cache[(ck, p2)]
            d3 = dist_cache[(ck, p3)]
            m = d1 if d1 < d2 else d2
            if d3 < m:
                m = d3
            tot += m * wcnt
        return tot

    cand_costs = [[tile_err(wt, p) for wt in weighted_tiles] for p in candidates]
    n_tiles = len(weighted_tiles)
    best_per_tile = [1 << 60] * n_tiles
    chosen_idx: List[int] = []
    chosen_set = set()

    # Greedy facility-location selection of up to 8 palettes
    for _ in range(min(SCR2_PAL_COUNT, len(candidates))):
        best_ci = -1
        best_tot = 1 << 62
        for ci in range(len(candidates)):
            if ci in chosen_set:
                continue
            costs = cand_costs[ci]
            tot = 0
            for ti in range(n_tiles):
                c = costs[ti]
                b = best_per_tile[ti]
                tot += c if c < b else b
            if tot < best_tot:
                best_tot = tot
                best_ci = ci
        if best_ci < 0:
            break
        chosen_set.add(best_ci)
        chosen_idx.append(best_ci)
        costs = cand_costs[best_ci]
        for ti in range(n_tiles):
            if costs[ti] < best_per_tile[ti]:
                best_per_tile[ti] = costs[ti]

    # Single-swap local search refinement (very fast, guarantees near-optimal 8-palette set)
    if len(chosen_idx) == SCR2_PAL_COUNT and len(candidates) > SCR2_PAL_COUNT:
        for _pass in range(3):
            improved = False
            for slot in range(SCR2_PAL_COUNT):
                # Best cost per tile excluding `slot`
                other_best = [1 << 60] * n_tiles
                for s2, ci2 in enumerate(chosen_idx):
                    if s2 == slot:
                        continue
                    costs2 = cand_costs[ci2]
                    for ti in range(n_tiles):
                        if costs2[ti] < other_best[ti]:
                            other_best[ti] = costs2[ti]

                cur_ci = chosen_idx[slot]
                cur_costs = cand_costs[cur_ci]
                cur_tot = sum(
                    cur_costs[ti] if cur_costs[ti] < other_best[ti] else other_best[ti]
                    for ti in range(n_tiles)
                )
                best_ci = cur_ci
                best_tot = cur_tot
                for ci in range(len(candidates)):
                    if ci in chosen_set:
                        continue
                    costs = cand_costs[ci]
                    tot = 0
                    for ti in range(n_tiles):
                        c = costs[ti]
                        b = other_best[ti]
                        tot += c if c < b else b
                    if tot < best_tot:
                        best_tot = tot
                        best_ci = ci
                if best_ci != cur_ci:
                    chosen_set.remove(cur_ci)
                    chosen_set.add(best_ci)
                    chosen_idx[slot] = best_ci
                    improved = True
            if not improved:
                break

    chosen = [candidates[ci] for ci in chosen_idx]
    # Pad unused palette slots with 3 distinct global colors if < 8 unique palettes exist
    fallback = sorted(global_cols[:3], key=kpal.k2ge_luma)
    while len(fallback) < 3:
        fallback.append(fallback[-1] if fallback else 0xFFF)
    while len(chosen) < SCR2_PAL_COUNT:
        chosen.append((0, fallback[0], fallback[1], fallback[2]))
    return chosen


def extract_boss_dataset(
    app: bytes,
    code_off: int,
    chr4: bytes,
    spec: Dict[str, object],
) -> Dict[str, object]:
    """Extract one boss's 1:1 SCR2 chassis tiles, palettes, and frame maps."""
    c_name = str(spec["c_name"])
    enum_name = str(spec["enum_name"])
    label = str(spec["label"])
    zone_key = str(spec["zone_key"])
    frames_spec = spec["frames"]

    vram_base, free_budget = detect_zone_vram_base(zone_key)

    if frames_spec is None:
        return {
            "enum_name": enum_name,
            "c_name": c_name,
            "label": label,
            "zone_key": zone_key,
            "populated": False,
            "vram_base": vram_base,
            "free_budget": free_budget,
        }

    decoded: List[Tuple[List[List[int]], List[int], int, int, int]] = []
    for f_entry in frames_spec:  # type: ignore[union-attr]
        if len(f_entry) == 4:
            aid, var, fi, dy_shift = f_entry
        else:
            aid, var, fi = f_entry
            dy_shift = 0
        g, pal, ox, oy = ex.decode_sonicn_oam_sprite(
            app, code_off, chr4, aid, var, fi, return_origin=True, apply_frame_flip=True
        )
        decoded.append((g, pal, ox, oy, dy_shift))

    # Preserve exact native SonicN 8x8 tile grid anchored on frame 0's (w, h, ox, oy).
    pw = len(decoded[0][0][0])
    ph = len(decoded[0][0])
    if (pw & 7) != 0 or (ph & 7) != 0:
        raise RuntimeError(f"[extract_boss_bg] {label}: raw size {pw}x{ph} not a multiple of 8")
    map_w = pw // 8
    map_h = ph // 8
    anchor_ox = decoded[0][2]
    anchor_oy = decoded[0][3]
    if not (-128 <= anchor_ox <= 127 and -128 <= anchor_oy <= 127):
        raise RuntimeError(
            f"[extract_boss_bg] {label}: anchor ({anchor_ox},{anchor_oy}) exceeds s8 range"
        )

    # Composite every frame onto the unified (pw x ph) 12-bit K2GE canvas (-1 = transparent)
    frame_grids: List[List[List[int]]] = []
    tile_hists: List[List[Tuple[int, int]]] = []
    tight_min_x, tight_max_x = pw, -1
    tight_min_y, tight_max_y = ph, -1

    for fi, (g, pal, ox, oy, dy_shift) in enumerate(decoded):
        fh = len(g)
        fw = len(g[0])
        cv = [[-1] * pw for _ in range(ph)]
        for y in range(fh):
            for x in range(fw):
                ci = g[y][x]
                if ci != 0:
                    cx = (x - ox) + anchor_ox
                    cy = (y - oy) + dy_shift + anchor_oy
                    if not (0 <= cx < pw and 0 <= cy < ph):
                        raise RuntimeError(
                            f"[extract_boss_bg] {label} f{fi}: pixel ({cx},{cy}) outside {pw}x{ph}"
                        )
                    cv[cy][cx] = pal[ci]
                    if cx < tight_min_x:
                        tight_min_x = cx
                    if cx > tight_max_x:
                        tight_max_x = cx
                    if cy < tight_min_y:
                        tight_min_y = cy
                    if cy > tight_max_y:
                        tight_max_y = cy
        frame_grids.append(cv)

        for ty in range(map_h):
            for tx in range(map_w):
                cnt: Dict[int, int] = {}
                for r in range(8):
                    for c in range(8):
                        k = cv[ty * 8 + r][tx * 8 + c]
                        if k >= 0:
                            cnt[k] = cnt.get(k, 0) + 1
                tile_hists.append(sorted(cnt.items(), key=lambda kv: (-kv[1], kv[0])))

    pals = choose_8_boss_palettes(tile_hists)

    # Quantize every 8x8 tile to its minimum-error palette in 12-bit K2GE space and
    # deduplicate across all frames with H/V flip equivalence.
    # Intermediate records store (local_tid, pal_idx, hf, vf) or None for empty tiles.
    unique_tiles: List[List[int]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    raw_frame_maps: List[List[Optional[Tuple[int, int, int, int]]]] = []
    total_err = 0
    total_opaque_px = 0

    for cv in frame_grids:
        fmap: List[Optional[Tuple[int, int, int, int]]] = []
        for ty in range(map_h):
            for tx in range(map_w):
                has_px = False
                for r in range(8):
                    for c in range(8):
                        if cv[ty * 8 + r][tx * 8 + c] >= 0:
                            has_px = True
                            break
                    if has_px:
                        break
                if not has_px:
                    fmap.append(None)
                    continue

                best_pi = 0
                best_err = 1 << 60
                best_idx64: List[int] = [0] * 64
                for pi, p in enumerate(pals):
                    p1, p2, p3 = p[1], p[2], p[3]
                    err = 0
                    idx64 = [0] * 64
                    for r in range(8):
                        for c in range(8):
                            k = cv[ty * 8 + r][tx * 8 + c]
                            if k < 0:
                                idx64[r * 8 + c] = 0
                            else:
                                w_px = _pixel_weight(k)
                                d1 = kstd.k2ge_dist2(k, p1)
                                d2 = kstd.k2ge_dist2(k, p2)
                                d3 = kstd.k2ge_dist2(k, p3)
                                if d1 <= d2 and d1 <= d3:
                                    idx64[r * 8 + c] = 1
                                    err += d1 * w_px
                                elif d2 <= d3:
                                    idx64[r * 8 + c] = 2
                                    err += d2 * w_px
                                else:
                                    idx64[r * 8 + c] = 3
                                    err += d3 * w_px
                    if err < best_err:
                        best_err = err
                        best_pi = pi
                        best_idx64 = idx64

                total_err += best_err
                for r in range(8):
                    for c in range(8):
                        if cv[ty * 8 + r][tx * 8 + c] >= 0:
                            total_opaque_px += 1

                key = tuple(best_idx64)
                if key in tile_lookup:
                    ltid, hf, vf = tile_lookup[key]
                else:
                    ltid = len(unique_tiles)
                    unique_tiles.append(encode_tile_words(best_idx64))
                    hf, vf = 0, 0
                    for f_v in (0, 1):
                        for f_h in (0, 1):
                            fk = flip_idx64(key, f_h, f_v)
                            if fk not in tile_lookup:
                                tile_lookup[fk] = (ltid, f_h, f_v)
                fmap.append((ltid, best_pi, hf, vf))
        raw_frame_maps.append(fmap)

    n_frames = len(frame_grids)
    n_unique = len(unique_tiles)

    # Check if all deduplicated tiles fit statically inside the zone's free SCR2 VRAM window.
    # If not (e.g. Z4 Egg Spider 4 frames inside 65-tile window in Milestone 2), partition into
    # shared resident tiles + per-frame streamed dynamic tiles.
    static_tiles: List[List[int]] = []
    dyn_tiles: List[List[int]] = []
    dyn_frame_off: List[int] = []
    dyn_frame_cnt: List[int] = []
    dyn_vram_base = 0
    encoded_maps: List[int] = []

    if n_unique <= free_budget:
        static_tiles = unique_tiles
        for fmap in raw_frame_maps:
            for cell in fmap:
                if cell is None:
                    encoded_maps.append(0)
                else:
                    ltid, pi, hf, vf = cell
                    vram_tid = vram_base + ltid
                    pal_slot = SCR2_PAL_BASE + pi
                    entry = (
                        (vram_tid & 0x1FF)
                        | ((pal_slot & 0xF) << 9)
                        | ((vf & 1) << 14)
                        | ((hf & 1) << 15)
                    )
                    encoded_maps.append(entry)
    else:
        # Partition: tiles appearing in >= 2 frames stay static; single-frame tiles stream per frame
        tile_frame_mask: Dict[int, int] = {}
        for fi, fmap in enumerate(raw_frame_maps):
            for cell in fmap:
                if cell is not None:
                    ltid = cell[0]
                    tile_frame_mask[ltid] = tile_frame_mask.get(ltid, 0) | (1 << fi)

        shared_lids = sorted(t for t, m in tile_frame_mask.items() if (m & (m - 1)) != 0)
        static_remap: Dict[int, int] = {}
        for ltid in shared_lids:
            static_remap[ltid] = len(static_tiles)
            static_tiles.append(unique_tiles[ltid])

        dyn_vram_base = vram_base + len(static_tiles)
        max_dyn_per_frame = 0

        for fi, fmap in enumerate(raw_frame_maps):
            frame_dyn_lids: List[int] = []
            frame_dyn_remap: Dict[int, int] = {}
            for cell in fmap:
                if cell is None:
                    continue
                ltid = cell[0]
                if ltid in static_remap or ltid in frame_dyn_remap:
                    continue
                frame_dyn_remap[ltid] = len(frame_dyn_lids)
                frame_dyn_lids.append(ltid)

            dyn_frame_off.append(len(dyn_tiles))
            dyn_frame_cnt.append(len(frame_dyn_lids))
            if len(frame_dyn_lids) > max_dyn_per_frame:
                max_dyn_per_frame = len(frame_dyn_lids)
            for ltid in frame_dyn_lids:
                dyn_tiles.append(unique_tiles[ltid])

            for cell in fmap:
                if cell is None:
                    encoded_maps.append(0)
                else:
                    ltid, pi, hf, vf = cell
                    if ltid in static_remap:
                        vram_tid = vram_base + static_remap[ltid]
                    else:
                        vram_tid = dyn_vram_base + frame_dyn_remap[ltid]
                    pal_slot = SCR2_PAL_BASE + pi
                    entry = (
                        (vram_tid & 0x1FF)
                        | ((pal_slot & 0xF) << 9)
                        | ((vf & 1) << 14)
                        | ((hf & 1) << 15)
                    )
                    encoded_maps.append(entry)

        peak_vram = len(static_tiles) + max_dyn_per_frame
        if peak_vram > free_budget:
            raise RuntimeError(
                f"[extract_boss_bg] {label}: peak streamed VRAM {peak_vram} "
                f"(shared {len(static_tiles)} + max_dyn {max_dyn_per_frame}) "
                f"exceeds free budget {free_budget} ({vram_base}..{VRAM_BG_END - 1})"
            )

    peak_tiles = len(static_tiles) + (max(dyn_frame_cnt) if dyn_frame_cnt else 0)
    if vram_base + peak_tiles > VRAM_BG_END:
        raise RuntimeError(
            f"[extract_boss_bg] {label}: VRAM range {vram_base}..{vram_base + peak_tiles - 1} "
            f"exceeds {VRAM_BG_END - 1}"
        )

    tight_w = tight_max_x - tight_min_x + 1
    tight_h = tight_max_y - tight_min_y + 1
    avg_err = (total_err / total_opaque_px) if total_opaque_px else 0.0

    return {
        "enum_name": enum_name,
        "c_name": c_name,
        "label": label,
        "zone_key": zone_key,
        "populated": True,
        "vram_base": vram_base,
        "free_budget": free_budget,
        "map_w": map_w,
        "map_h": map_h,
        "pw": pw,
        "ph": ph,
        "tight_w": tight_w,
        "tight_h": tight_h,
        "tight_bbox": (tight_min_x, tight_min_y, tight_max_x, tight_max_y),
        "ox": anchor_ox,
        "oy": anchor_oy,
        "frame_count": n_frames,
        "pals": pals,
        "static_tiles": static_tiles,
        "dyn_tiles": dyn_tiles,
        "dyn_frame_off": dyn_frame_off,
        "dyn_frame_cnt": dyn_frame_cnt,
        "dyn_vram_base": dyn_vram_base,
        "encoded_maps": encoded_maps,
        "frame_grids": frame_grids,
        "avg_err": avg_err,
    }


def fmt_u16_array(vals: Sequence[int], cols: int = 8) -> str:
    lines: List[str] = []
    for i in range(0, len(vals), cols):
        chunk = vals[i : i + cols]
        lines.append("    " + ", ".join(f"0x{v:04X}u" for v in chunk) + ",")
    return "\n".join(lines)


def fmt_u8_array(vals: Sequence[int], cols: int = 12) -> str:
    lines: List[str] = []
    for i in range(0, len(vals), cols):
        chunk = vals[i : i + cols]
        lines.append("    " + ", ".join(f"{v}u" for v in chunk) + ",")
    return "\n".join(lines)


def render_preview_sheet(datasets: List[Dict[str, object]], out_path: pathlib.Path) -> None:
    """Render 3x side-by-side contact sheet (Retail GBA 4bpp | K2GE 2bpp 8-pal SCR2)."""
    active = [d for d in datasets if d["populated"]]
    if not active:
        return

    rows: List[Tuple[Dict[str, object], int]] = []
    for d in active:
        for fi in range(int(d["frame_count"])):
            rows.append((d, fi))

    max_w = max(int(d["pw"]) for d, _ in rows)
    pad = 8
    col_w = max_w + pad * 2
    total_w = col_w * 2
    total_h = sum(int(d["ph"]) + pad * 2 for d, _ in rows)

    sheet = Image.new("RGB", (total_w, total_h), (24, 24, 32))
    y_cur = 0

    for d, fi in rows:
        pw = int(d["pw"])
        ph = int(d["ph"])
        map_w = int(d["map_w"])
        map_h = int(d["map_h"])
        vram_base = int(d["vram_base"])
        dyn_vram_base = int(d["dyn_vram_base"])
        pals = d["pals"]
        static_tiles = d["static_tiles"]
        dyn_tiles = d["dyn_tiles"]
        dyn_frame_off = d["dyn_frame_off"]
        dyn_frame_cnt = d["dyn_frame_cnt"]
        encoded_maps = d["encoded_maps"]
        cv = d["frame_grids"][fi]
        bd_k = ZONE_SCR1_GUARDS[str(d["zone_key"])][2]
        bd_rgb = kstd.k2ge_to_rgb8(bd_k)

        row_h = ph + pad * 2
        for y in range(row_h):
            for x in range(total_w):
                sheet.putpixel((x, y_cur + y), bd_rgb)

        # Left column: Retail GBA/SonicN 4bpp (converted 1-pass to 12-bit K2GE RGB)
        lx0 = pad
        ly0 = y_cur + pad
        for y in range(ph):
            for x in range(pw):
                k = cv[y][x]
                if k >= 0:
                    sheet.putpixel((lx0 + x, ly0 + y), kstd.k2ge_to_rgb8(k))

        # Right column: K2GE 2bpp SCR2 decoded directly from encoded_maps + tiles + pals
        rx0 = col_w + pad
        ry0 = y_cur + pad
        f_off = fi * map_w * map_h
        for ty in range(map_h):
            for tx in range(map_w):
                e = encoded_maps[f_off + ty * map_w + tx]
                tid = e & 0x1FF
                if tid == 0:
                    continue
                pi = ((e >> 9) & 0xF) - SCR2_PAL_BASE
                vf = (e >> 14) & 1
                hf = (e >> 15) & 1
                if dyn_tiles and tid >= dyn_vram_base:
                    twords = dyn_tiles[dyn_frame_off[fi] + (tid - dyn_vram_base)]
                else:
                    twords = static_tiles[tid - vram_base]
                for r in range(8):
                    sr = (7 - r) if vf else r
                    w = twords[sr]
                    for c in range(8):
                        sc = (7 - c) if hf else c
                        ci = (w >> (14 - 2 * sc)) & 3
                        if ci == 0:
                            continue
                        rgb = kstd.k2ge_to_rgb8(pals[pi][ci])
                        sheet.putpixel((rx0 + tx * 8 + c, ry0 + ty * 8 + r), rgb)

        y_cur += row_h

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.resize((total_w * 3, total_h * 3), Image.NEAREST).save(out_path)


def main() -> int:
    retail_root = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14"
    app_p = retail_root / "system" / "apps" / "sonicn" / "sonicn.app"
    chr4_p = retail_root / "system" / "apps" / "sonicn" / "action_char4.bin"

    app, sha_app = provenance.verify_and_read(app_p, "sonicn")
    chr4, sha_chr4 = provenance.verify_and_read(chr4_p, "sonicn")
    code_off = struct.unpack_from("<I", app, 25 * 4)[0]

    datasets: List[Dict[str, object]] = []
    notes: List[str] = []
    for spec in BOSS_SCR2_SPECS:
        ds = extract_boss_dataset(app, code_off, chr4, spec)
        datasets.append(ds)
        if ds["populated"]:
            n_stat = len(ds["static_tiles"])  # type: ignore[arg-type]
            n_dyn = len(ds["dyn_tiles"])      # type: ignore[arg-type]
            dyn_peak = max(ds["dyn_frame_cnt"]) if ds["dyn_frame_cnt"] else 0  # type: ignore[arg-type]
            notes.append(
                f"{ds['c_name']}: {ds['pw']}x{ds['ph']} (tight {ds['tight_w']}x{ds['tight_h']}), "
                f"map={ds['map_w']}x{ds['map_h']}, anchor=({ds['ox']},{ds['oy']}), "
                f"frames={ds['frame_count']}, vram={ds['vram_base']}..{ds['vram_base'] + n_stat + dyn_peak - 1} "
                f"({n_stat}+{dyn_peak}/{ds['free_budget']} tiles, dyn_pool={n_dyn})"
            )

    sources = [
        (app_p, sha_app),
        (chr4_p, sha_chr4),
    ]
    prov = provenance.format_header(
        "tools/extract_boss_bg.py",
        sources,
        notes=notes,
    )

    h_text = f"""{prov}
#ifndef SN_BOSS_SCR2_GFX_H
#define SN_BOSS_SCR2_GFX_H

#include "../../src/core/sn_types.h"
#include "../../src/core/sn_boss_scr2.h"

#define SN_BOSS_SCR2_PAL_BASE  {SCR2_PAL_BASE}u
#define SN_BOSS_SCR2_PAL_WORDS {SCR2_PAL_COUNT * 4}u

typedef struct SnBossScr2Desc {{
    const sn_u16 *pals;          /* 8 palettes x 4 BGR444 = 32 u16 (loaded to SCR2 PAL 4..11) */
    const sn_u16 *tiles;         /* tile_count x 8 u16 static resident tiles */
    const sn_u16 *frame_maps;    /* frame_count * map_w * map_h pre-encoded SCR2 entries (0=empty) */
    sn_u16        vram_base;     /* First VRAM tile slot (in zone's free ..319 range) */
    sn_u16        tile_count;    /* Static resident tile count uploaded on load() */
    sn_u8         map_w;         /* Tilemap width in 8x8 tiles (<= 12; 0 = unpopulated) */
    sn_u8         map_h;         /* Tilemap height in 8x8 tiles (<= 16) */
    sn_u8         frame_count;   /* Number of animation frames */
    sn_s8         ox;            /* Anchor X offset from tilemap (0,0) in unflipped orientation */
    sn_s8         oy;            /* Anchor Y offset from tilemap (0,0) in unflipped orientation */
    /* Optional per-frame dynamic tile streaming (NULL / 0 for non-streaming bosses, used by Z4 M2) */
    const sn_u16 *dyn_tiles;     /* Dynamic tile pool (8 u16 per tile), or NULL */
    const sn_u16 *dyn_frame_off; /* Per-frame tile index offset into dyn_tiles, or NULL */
    const sn_u8  *dyn_frame_cnt; /* Per-frame tile count to upload to dyn_vram_base, or NULL */
    sn_u16        dyn_vram_base; /* VRAM slot for per-frame streamed tiles (vram_base + tile_count) */
}} SnBossScr2Desc;

extern const SnBossScr2Desc g_boss_scr2_descs[SN_BOSS_SCR2_COUNT];

#endif /* SN_BOSS_SCR2_GFX_H */
"""

    chip1_blocks: List[str] = []
    desc_rows: List[str] = []
    total_chip1_bytes = 0

    for ds in datasets:
        if not ds["populated"]:
            desc_rows.append(
                f"    /* {ds['enum_name']} ({ds['label']}) */\n"
                f"    {{ 0, 0, 0, {ds['vram_base']}u, 0u, 0u, 0u, 0u, 0, 0, 0, 0, 0, 0u }},"
            )
            continue

        cn = str(ds["c_name"])
        flat_pals = [c for p in ds["pals"] for c in p]  # type: ignore[union-attr]
        flat_tiles = [w for t in ds["static_tiles"] for w in t]  # type: ignore[union-attr]
        encoded_maps = ds["encoded_maps"]  # type: ignore[assignment]
        dyn_tiles = ds["dyn_tiles"]        # type: ignore[assignment]
        dyn_frame_off = ds["dyn_frame_off"]
        dyn_frame_cnt = ds["dyn_frame_cnt"]
        map_w = int(ds["map_w"])

        block_parts = [
            f"/* {ds['label']}: {ds['pw']}x{ds['ph']} px ({map_w}x{ds['map_h']} tiles), "
            f"anchor=({ds['ox']},{ds['oy']}), vram_base={ds['vram_base']} */",
            f"static const sn_u16 s_boss_scr2_{cn}_pals[{len(flat_pals)}u] = {{\n"
            f"{fmt_u16_array(flat_pals, 8)}\n}};",
            f"static const sn_u16 s_boss_scr2_{cn}_tiles[{len(flat_tiles)}u] = {{\n"
            f"{fmt_u16_array(flat_tiles, 8)}\n}};",
            f"static const sn_u16 s_boss_scr2_{cn}_maps[{len(encoded_maps)}u] = {{\n"
            f"{fmt_u16_array(encoded_maps, map_w)}\n}};",
        ]
        total_chip1_bytes += (len(flat_pals) + len(flat_tiles) + len(encoded_maps)) * 2

        if dyn_tiles:
            flat_dyn = [w for t in dyn_tiles for w in t]
            block_parts.append(
                f"static const sn_u16 s_boss_scr2_{cn}_dyn_tiles[{len(flat_dyn)}u] = {{\n"
                f"{fmt_u16_array(flat_dyn, 8)}\n}};"
            )
            block_parts.append(
                f"static const sn_u16 s_boss_scr2_{cn}_dyn_off[{len(dyn_frame_off)}u] = {{\n"
                f"{fmt_u16_array(dyn_frame_off, 8)}\n}};"
            )
            block_parts.append(
                f"static const sn_u8 s_boss_scr2_{cn}_dyn_cnt[{len(dyn_frame_cnt)}u] = {{\n"
                f"{fmt_u8_array(dyn_frame_cnt, 12)}\n}};"
            )
            total_chip1_bytes += len(flat_dyn) * 2 + len(dyn_frame_off) * 2 + len(dyn_frame_cnt)
            dyn_ptr_str = (
                f"s_boss_scr2_{cn}_dyn_tiles, s_boss_scr2_{cn}_dyn_off, "
                f"s_boss_scr2_{cn}_dyn_cnt, {ds['dyn_vram_base']}u"
            )
        else:
            dyn_ptr_str = "0, 0, 0, 0u"

        chip1_blocks.append("\n\n".join(block_parts))
        desc_rows.append(
            f"    /* {ds['enum_name']} ({ds['label']}) */\n"
            f"    {{ s_boss_scr2_{cn}_pals, s_boss_scr2_{cn}_tiles, s_boss_scr2_{cn}_maps, "
            f"{ds['vram_base']}u, {len(ds['static_tiles'])}u, {ds['map_w']}u, {ds['map_h']}u, "
            f"{ds['frame_count']}u, {ds['ox']}, {ds['oy']}, {dyn_ptr_str} }},"
        )

    c_text = f"""{prov}
#include "boss_scr2_gfx.h"

/* Place boss SCR2 tile/map/palette arrays in Chip 1 (CS1 f_const2) to preserve Chip 0 headroom. */
{CHIP1_PRAGMA_BEGIN}

{chr(10).join(b + chr(10) for b in chip1_blocks)}
{CHIP1_PRAGMA_END}

const SnBossScr2Desc g_boss_scr2_descs[SN_BOSS_SCR2_COUNT] = {{
{chr(10).join(desc_rows)}
}};
"""

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "boss_scr2_gfx.h"
    c_path = GEN_DIR / "boss_scr2_gfx.c"
    h_path.write_text(h_text, encoding="utf-8", newline="\n")
    c_path.write_text(c_text, encoding="utf-8", newline="\n")

    prev_path = PREV_DIR / "boss_scr2_3x.png"
    render_preview_sheet(datasets, prev_path)

    print(f"[extract_boss_bg] Generated {h_path.relative_to(REPO_ROOT)} and {c_path.relative_to(REPO_ROOT)}")
    for ds in datasets:
        if ds["populated"]:
            n_stat = len(ds["static_tiles"])  # type: ignore[arg-type]
            dyn_peak = max(ds["dyn_frame_cnt"]) if ds["dyn_frame_cnt"] else 0  # type: ignore[arg-type]
            print(
                f"  {ds['enum_name']:18s}: {ds['pw']}x{ds['ph']} (tight {ds['tight_w']}x{ds['tight_h']}, "
                f"bbox={ds['tight_bbox']}), map={ds['map_w']}x{ds['map_h']}, "
                f"anchor=({ds['ox']},{ds['oy']}), frames={ds['frame_count']}, "
                f"vram={ds['vram_base']}..{ds['vram_base'] + n_stat + dyn_peak - 1} "
                f"({n_stat}+{dyn_peak}/{ds['free_budget']} free), avg_k2ge_d2={ds['avg_err']:.2f}"
            )
        else:
            print(
                f"  {ds['enum_name']:18s}: [Milestone 2 placeholder] "
                f"vram_base={ds['vram_base']}, free={ds['free_budget']}"
            )
    print(f"[extract_boss_bg] Chip 1 total={total_chip1_bytes} B -> preview {prev_path.relative_to(REPO_ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
