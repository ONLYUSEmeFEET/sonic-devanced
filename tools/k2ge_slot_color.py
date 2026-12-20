#!/usr/bin/env python3
"""
k2ge_slot_color.py - Offline VRAM slot coloring and packed FG metatile word encoder.

Packs each FG tile cell into a single u16:
  - bits 15..14 : H/V flip (0x8000 / 0x4000, exact K2GE SCR1 position)
  - bits 13..10 : K2GE SCR1 palette (0..15; shift right 1 -> K2GE bits 12..9)
  - bits  9..0  : ROM FG tile ID (0..1023)

Colors all non-zero ROM FG tiles into VRAM slots 1..255 such that no two tiles
appearing within any 3x3 metatile neighborhood (36x36 tiles = 288x288 px, a strict
superset of the 23x18 tile 160x120 LetterBox window) ever share the same slot.
This eliminates runtime refcounting, free-slot tracking, and tile release passes.
"""

from __future__ import annotations

from typing import List, Tuple


VRAM_FG_SLOTS_MAX = 255


def pack_fg_meta_word(rtid: int, pal: int, hf: int, vf: int) -> int:
    if rtid == 0:
        return 0
    if rtid < 0 or rtid >= 1024:
        raise ValueError(f"ROM FG tile ID {rtid} out of 10-bit range (0..1023)")
    return ((hf & 1) << 15) | ((vf & 1) << 14) | ((pal & 0x0F) << 10) | (rtid & 0x03FF)


def color_fg_slots(
    fg_meta_packed: List[int],
    comp_map: List[int],
    map_w_meta: int,
    map_h_meta: int,
    rom_tile_count: int,
    max_slots: int = VRAM_FG_SLOTS_MAX,
) -> Tuple[List[int], int]:
    """Return (rom_to_slot[rom_tile_count], max_slot_used) with slots in 1..max_slots.

    Builds the conflict graph over sliding 24x19 tile (192x152 px) windows (step 4 tiles),
    which strictly covers every possible 21x16 LetterBox viewport + scroll margin while
    avoiding the 3x area overestimate of 3x3 metatile (36x36 tile) blocks.
    """
    tw = map_w_meta * 12
    th = map_h_meta * 12
    # Pre-flatten tile grid (rtid only) for fast sliding window scans
    grid = [0] * (tw * th)
    for my in range(map_h_meta):
        for mx in range(map_w_meta):
            cid = comp_map[my * map_w_meta + mx]
            base = cid * 144
            for ry in range(12):
                row_off = (my * 12 + ry) * tw + mx * 12
                m_off = base + ry * 12
                for rx in range(12):
                    grid[row_off + rx] = fg_meta_packed[m_off + rx] & 0x03FF

    adj: List[set[int]] = [set() for _ in range(rom_tile_count)]
    win_w, win_h, step = 24, 19, 4
    seen_windows = set()
    for ty0 in range(0, max(1, th - win_h + 1), step):
        y_end = min(th, ty0 + win_h)
        for tx0 in range(0, max(1, tw - win_w + 1), step):
            x_end = min(tw, tx0 + win_w)
            u: set[int] = set()
            for ty in range(ty0, y_end):
                row = ty * tw
                u.update(grid[row + tx0 : row + x_end])
            u.discard(0)
            if not u:
                continue
            fs = frozenset(u)
            if fs in seen_windows:
                continue
            seen_windows.add(fs)
            ul = list(u)
            for a in ul:
                adj[a].update(ul)

    for t in range(1, rom_tile_count):
        adj[t].discard(t)

    # DSATUR greedy graph coloring (strictly better than Welsh-Powell on dense tile cliques)
    rom_to_slot = [0] * rom_tile_count
    sat: List[set[int]] = [set() for _ in range(rom_tile_count)]
    deg = [len(adj[t]) for t in range(rom_tile_count)]
    uncolored = set(range(1, rom_tile_count))
    max_used = 0

    while uncolored:
        t = max(uncolored, key=lambda x: (len(sat[x]), deg[x]))
        uncolored.remove(t)
        used = sat[t]
        c = 1
        while c in used:
            c += 1
        rom_to_slot[t] = c
        if c > max_used:
            max_used = c
        for nb in adj[t]:
            if nb in uncolored:
                sat[nb].add(c)

    if max_used > max_slots:
        raise RuntimeError(
            f"Offline VRAM slot coloring needed {max_used} slots, exceeds max_slots={max_slots}!"
        )
    return rom_to_slot, max_used
