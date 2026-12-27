#!/usr/bin/env python3
"""
k2ge_palette_from_gba.py - Algorithmic GBA / SonicN BGR555 to NGPC K2GE 3-color + transparent
palette converter with logged overrides from assets/palette_overrides.json (DV-007).

Replaces all hand-typed SCR1_MATERIAL_PALS, spr_pals, and backdrop constants across the
stage, parallax, and title-screen extractors.
"""

from __future__ import annotations

import hashlib
import json
import pathlib
import struct
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

import k2ge_art_standard as kstd

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_OVERRIDES_PATH = REPO_ROOT / "assets" / "palette_overrides.json"

bgr555_to_k2ge = kstd.bgr555_to_k2ge
k2ge_to_rgb8 = kstd.k2ge_to_rgb8
k2ge_luma = kstd.k2ge_luma
k2ge_dist2 = kstd.k2ge_dist2
jasc_rgb8_to_k2ge = kstd.jasc_rgb8_to_k2ge


def unpack_bgr555_palette(raw: bytes, offset: int = 0, count: int = 256) -> List[int]:
    """Unpack count BGR555 u16 colors and convert them to K2GE 0x0BGR."""
    vals = struct.unpack_from(f"<{count}H", raw, offset)
    return [bgr555_to_k2ge(c) for c in vals]


def _parse_k2ge_hex(v) -> int:
    if isinstance(v, int):
        return v & 0x0FFF
    return int(str(v), 0) & 0x0FFF


def load_overrides(path: pathlib.Path = DEFAULT_OVERRIDES_PATH) -> List[Dict]:
    if not path.is_file():
        return []
    data = json.loads(path.read_text(encoding="utf-8"))
    entries = data.get("overrides", [])
    # Validate required schema: {zone, slot, colors, reason}
    for i, entry in enumerate(entries):
        for req in ("zone", "slot", "colors", "reason"):
            if req not in entry:
                raise ValueError(f"palette_overrides.json entry {i} missing required field '{req}'")
    return entries


def get_override_map(
    zone: str,
    layer: str,
    overrides_path: pathlib.Path = DEFAULT_OVERRIDES_PATH,
) -> Dict[int, Tuple[int, ...]]:
    """Return {slot_int: tuple(k2ge_colors)} for all overrides matching (zone, layer)."""
    out: Dict[int, Tuple[int, ...]] = {}
    for entry in load_overrides(overrides_path):
        e_zone = entry["zone"]
        e_layer = entry.get("layer", "scr1")
        if e_zone == zone and e_layer == layer:
            slot = int(entry["slot"])
            cols = tuple(_parse_k2ge_hex(c) for c in entry["colors"])
            if len(cols) == 4:
                kstd.assert_distinct_opaque_palette(cols, f"{zone}/{layer}/{slot}")
                if entry.get("outline_required", False):
                    kstd.assert_dark_outline(cols, f"{zone}/{layer}/{slot}")
            out[slot] = cols
    return out


def get_required_palettes(
    zone: str,
    layer: str,
    count: int,
    overrides_path: pathlib.Path = DEFAULT_OVERRIDES_PATH,
) -> List[Tuple[int, int, int, int]]:
    """Load an ordered 0..count-1 list of 4-color K2GE palettes from palette_overrides.json."""
    ov = get_override_map(zone, layer, overrides_path)
    out: List[Tuple[int, int, int, int]] = []
    for slot in range(count):
        if slot not in ov or len(ov[slot]) != 4:
            raise ValueError(
                f"Missing required 4-color override {zone}/{layer}/{slot} in {overrides_path}"
            )
        p = ov[slot]
        out.append((p[0], p[1], p[2], p[3]))
    return out


def derive_backdrop_k2ge(
    pal256_k2ge: Sequence[int],
    zone: str,
    overrides_path: pathlib.Path = DEFAULT_OVERRIDES_PATH,
) -> int:
    """
    Derive the K2GE hardware backdrop color from pal256_k2ge[0], applying any
    explicitly logged DV-007 backdrop override for this zone.
    """
    ov = get_override_map(zone, "backdrop", overrides_path)
    if 0 in ov and len(ov[0]) >= 1:
        return ov[0][0]
    return pal256_k2ge[0] & 0x0FFF


def reduce_color_hist_to_3(color_counts: Dict[int, int]) -> Tuple[int, int, int, int]:
    """
    Algorithmically reduce a weighted histogram of K2GE 12-bit colors to a
    3-color + transparent K2GE palette (0, dark, mid, bright) using weighted
    farthest-point seeding + 1D/3D Lloyd k-means refinement snapped to observed
    source colors.
    """
    if not color_counts:
        return (0, 0x0000, 0x0777, 0x0FFF)

    items = sorted(color_counts.items(), key=lambda kv: (-kv[1], kv[0]))
    if len(items) <= 3:
        cols = sorted([c for c, _ in items], key=k2ge_luma)
        while len(cols) < 3:
            cols.append(cols[-1])
        return (0, cols[0], cols[1], cols[2])

    # Seed 3 centroids: darkest weighted color, brightest weighted color, and
    # most error-reducing third color (farthest weighted distance from first two).
    sorted_luma = sorted(items, key=lambda kv: k2ge_luma(kv[0]))
    c_dark = sorted_luma[0][0]
    c_light = sorted_luma[-1][0]

    # Avoid picking a tiny 1-pixel outlier if a stronger dark/light color exists
    total_w = sum(w for _, w in items)
    min_anchor_w = max(1, total_w // 40)
    strong_luma = [c for c, w in sorted_luma if w >= min_anchor_w]
    if len(strong_luma) >= 2:
        c_dark = strong_luma[0]
        c_light = strong_luma[-1]

    best_mid = items[0][0]
    best_gain = -1
    for c, w in items:
        if c in (c_dark, c_light):
            continue
        d = min(k2ge_dist2(c, c_dark), k2ge_dist2(c, c_light))
        score = d * w
        if score > best_gain:
            best_gain = score
            best_mid = c

    centers = [c_dark, best_mid, c_light]

    # 6 iterations of weighted k-means snapped to nearest observed source color
    all_cols = [c for c, _ in items]
    for _ in range(6):
        clusters: List[List[Tuple[int, int]]] = [[], [], []]
        for c, w in items:
            d0 = k2ge_dist2(c, centers[0])
            d1 = k2ge_dist2(c, centers[1])
            d2 = k2ge_dist2(c, centers[2])
            bi = 0 if (d0 <= d1 and d0 <= d2) else (1 if d1 <= d2 else 2)
            clusters[bi].append((c, w))
        new_centers = list(centers)
        for ci in range(3):
            cl = clusters[ci]
            if not cl:
                continue
            # Pick medoid inside cluster (strictly an observed source BGR555->K2GE color)
            best_med = cl[0][0]
            best_err = 1 << 60
            for cand, _ in cl:
                err = sum(k2ge_dist2(cand, oc) * ow for oc, ow in cl)
                if err < best_err:
                    best_err = err
                    best_med = cand
            new_centers[ci] = best_med
        if new_centers == centers:
            break
        centers = new_centers

    centers.sort(key=k2ge_luma)
    return (0, centers[0], centers[1], centers[2])


def build_scr1_palettes_from_tiles(
    tile_cells: Sequence[Tuple[Sequence[int], int]],
    pal256_k2ge: Sequence[int],
    zone: str,
    num_palettes: int = 16,
    overrides_path: pathlib.Path = DEFAULT_OVERRIDES_PATH,
) -> Tuple[List[Tuple[int, int, int, int]], Dict[str, object]]:
    """
    Derive `num_palettes` (16) K2GE 3-color + transparent palettes algorithmically
    from weighted FG tile cells [(cols64_k2ge_or_neg1, weight), ...] and the zone's
    256-color GBA/SonicN palette.

    Applies any explicitly logged overrides in assets/palette_overrides.json (DV-007)
    into their declared slots and optimizes all remaining slots by greedy perceptual
    RGB squared-error minimization.
    """
    ov_map = get_override_map(zone, "scr1", overrides_path)

    # Build weighted per-tile histograms and candidate palette pool
    tile_hists: List[Tuple[List[Tuple[int, int]], int]] = []
    cand_set = set()
    global_freq: Dict[int, int] = {}

    for cols64, weight in tile_cells:
        if weight <= 0:
            continue
        counts: Dict[int, int] = {}
        for c in cols64:
            if c < 0:
                continue
            counts[c] = counts.get(c, 0) + 1
            global_freq[c] = global_freq.get(c, 0) + weight
        if not counts:
            continue
        items = sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))
        tile_hists.append((items, weight))

        # Candidate 1: tile's top-3 most frequent colors
        top3 = sorted([c for c, _ in items[:3]], key=k2ge_luma)
        while len(top3) < 3:
            top3.append(top3[-1])
        cand_set.add((0, top3[0], top3[1], top3[2]))

        # Candidate 2: tile's luma-spread medoid reduction (keeps dark outlines + highlights)
        if len(items) >= 4:
            cand_set.add(reduce_color_hist_to_3(counts))

    # Candidate 3: each of the 16 GBA 16-color subpalettes reduced over observed colors
    for sp in range(16):
        sub_counts: Dict[int, int] = {}
        for ci in range(1, 16):
            kc = pal256_k2ge[sp * 16 + ci]
            w = global_freq.get(kc, 0)
            if w > 0:
                sub_counts[kc] = sub_counts.get(kc, 0) + w
        if sub_counts:
            cand_set.add(reduce_color_hist_to_3(sub_counts))

    candidates = sorted(cand_set)
    if not candidates:
        return [(0, 0x0000, 0x0777, 0x0FFF)] * num_palettes, {"overridden_slots": [], "algo_slots": num_palettes}

    # Distance cache for fast greedy selection
    all_k = sorted(global_freq.keys())
    k_to_i = {k: i for i, k in enumerate(all_k)}
    n_k = len(all_k)
    dist_lut = [[k2ge_dist2(all_k[i], all_k[j]) for j in range(n_k)] for i in range(n_k)]

    indexed_tiles: List[Tuple[List[Tuple[int, int]], int]] = [
        ([(k_to_i[c], cnt) for c, cnt in items], w) for items, w in tile_hists
    ]

    def pal_tile_cost(pal: Tuple[int, int, int, int]) -> List[int]:
        p1, p2, p3 = pal[1], pal[2], pal[3]
        # Precompute per-color min dist to (p1, p2, p3)
        c_dist = [0] * n_k
        for ki, kc in enumerate(all_k):
            d1 = k2ge_dist2(kc, p1)
            d2 = k2ge_dist2(kc, p2)
            d3 = k2ge_dist2(kc, p3)
            m = d1 if d1 < d2 else d2
            if d3 < m:
                m = d3
            c_dist[ki] = m
        costs = [0] * len(indexed_tiles)
        for ti, (titems, w) in enumerate(indexed_tiles):
            s = 0
            for ki, cnt in titems:
                s += c_dist[ki] * cnt
            costs[ti] = s * w
        return costs

    # Place any explicit DV-007 overrides first so algorithmic slots cover all remaining error
    result: List[Optional[Tuple[int, int, int, int]]] = [None] * num_palettes
    n_tiles = len(indexed_tiles)
    best_per_tile = [1 << 60] * n_tiles
    overridden_slots: List[int] = []

    for slot, pal_vals in sorted(ov_map.items()):
        if 0 <= slot < num_palettes and len(pal_vals) == 4:
            pal4 = (0, pal_vals[1], pal_vals[2], pal_vals[3])
            result[slot] = pal4
            overridden_slots.append(slot)
            costs = pal_tile_cost(pal4)
            for ti in range(n_tiles):
                if costs[ti] < best_per_tile[ti]:
                    best_per_tile[ti] = costs[ti]

    # Precompute candidate cost matrix
    cand_costs = [pal_tile_cost(p) for p in candidates]
    used_pals = {p for p in result if p is not None}

    open_slots = [s for s in range(num_palettes) if result[s] is None]
    for slot in open_slots:
        best_ci = -1
        best_tot = 1 << 62
        for ci, pal in enumerate(candidates):
            if pal in used_pals:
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
        chosen = candidates[best_ci]
        result[slot] = chosen
        used_pals.add(chosen)
        costs = cand_costs[best_ci]
        for ti in range(n_tiles):
            if costs[ti] < best_per_tile[ti]:
                best_per_tile[ti] = costs[ti]

    # Fill any remaining empty slots deterministically from global color histogram
    fallback_pal = reduce_color_hist_to_3(global_freq)
    final_pals: List[Tuple[int, int, int, int]] = [
        p if p is not None else fallback_pal for p in result
    ]

    # Compute deterministic hash of derived palettes for auditability
    pal_bytes = struct.pack(f"<{len(final_pals) * 4}H", *(c for p in final_pals for c in p))
    pal_sha = hashlib.sha256(pal_bytes).hexdigest()[:16]
    meta = {
        "zone": zone,
        "overridden_slots": overridden_slots,
        "algo_slots": num_palettes - len(overridden_slots),
        "palette_hash16": pal_sha,
    }
    return final_pals, meta


def build_spr_palettes_from_samples(
    zone: str,
    fixed_slots: Dict[int, Tuple[int, int, int, int]],
    slot_pixel_hists: Dict[int, Dict[int, int]],
    num_palettes: int = 16,
    overrides_path: pathlib.Path = DEFAULT_OVERRIDES_PATH,
) -> Tuple[List[Tuple[int, int, int, int]], Dict[str, object]]:
    """
    Build a 16-entry K2GE sprite palette table for a zone:
      - `fixed_slots`: algorithmically extracted multi-layer palettes (Sonic A/B, Ring)
      - `slot_pixel_hists`: {slot: {k2ge_color: pixel_count}} gathered from decoded retail OAM sprites
      - `overrides`: any explicitly logged DV-007 overrides in assets/palette_overrides.json
    """
    ov_shared = get_override_map("shared", "spr", overrides_path)
    ov_zone = get_override_map(zone, "spr", overrides_path)

    pals: List[Tuple[int, int, int, int]] = []
    overridden_slots: List[int] = []
    for slot in range(num_palettes):
        if slot in ov_zone and len(ov_zone[slot]) == 4:
            p = ov_zone[slot]
            pals.append((0, p[1], p[2], p[3]))
            overridden_slots.append(slot)
        elif slot in ov_shared and len(ov_shared[slot]) == 4:
            p = ov_shared[slot]
            pals.append((0, p[1], p[2], p[3]))
            overridden_slots.append(slot)
        elif slot in fixed_slots:
            pals.append(fixed_slots[slot])
        elif slot in slot_pixel_hists and slot_pixel_hists[slot]:
            pals.append(reduce_color_hist_to_3(slot_pixel_hists[slot]))
        else:
            pals.append((0, 0x0112, 0x0777, 0x0EEE))

    pal_bytes = struct.pack(f"<{len(pals) * 4}H", *(c for p in pals for c in p))
    meta = {
        "zone": zone,
        "overridden_slots": overridden_slots,
        "algo_slots": num_palettes - len(overridden_slots),
        "palette_hash16": hashlib.sha256(pal_bytes).hexdigest()[:16],
    }
    return pals, meta


def collect_sprite_color_hist(
    grid: Sequence[Sequence[int]],
    pal16_k2ge: Sequence[int],
    dest: Dict[int, int],
    weight: int = 1,
) -> None:
    """Accumulate observed K2GE pixel colors from a decoded 4bpp OAM sprite into `dest`."""
    for row in grid:
        for ci in row:
            if ci != 0 and ci < len(pal16_k2ge):
                kc = pal16_k2ge[ci]
                dest[kc] = dest.get(kc, 0) + weight
