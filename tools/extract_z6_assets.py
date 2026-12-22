#!/usr/bin/env python3
"""
extract_z6_assets.py - Script-extracted Zone 6 (Egg Rocket Zone = Act 1,
Cosmic Angel Zone = Act 2) collision, K2GE 2bpp graphics, and entity tables
for Sonic Devanced (NGPC).

Unlike Zones 1-5, Egg Rocket (Act 1) and Cosmic Angel (Act 2) have distinct
GBA foreground tilesets, 256-color palettes, and parallax backgrounds in
Sonic Advance (Europe). Therefore this extractor derives and emits distinct
K2GE SCR1 16-palette tables and backdrop colors for z6_act1 and z6_act2.

All generated const arrays are placed in Chip 1 (CS1, 0x800000..0x9F7FFF,
section `f_const2`) using NgpCraft `#pragma section const f_const2` guarded
against host GCC/MSVC builds.

Verified retail etcdata.bin offsets (from canonical sonicn.app v1.0.14):
  Zone 6 Act 1 (Egg Rocket, Level 10):   44x83 metatiles (4,224 x 7,968 px)
  Zone 6 Act 2 (Cosmic Angel, Level 11): 110x26 metatiles (10,560 x 2,496 px)
"""
from __future__ import annotations

import json
import pathlib
import struct
import sys
from collections import Counter
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import extract_nghz_assets as ex
import k2ge_palette_from_gba as kpal
import provenance
from k2ge_slot_color import color_fg_slots, pack_fg_meta_word

# Verified Zone 6 Act 1 (Egg Rocket Zone) offsets (sonicn.app Level 10)
Z6A1_FG_PAL     = 0x0FC070
Z6A1_FG_TILES   = 0x0FC270
Z6A1_COLL_HMAP  = 0x104270
Z6A1_COLL_ROT   = 0x1046D0
Z6A1_METATILES  = 0x104810
Z6A1_MAP_FRONT  = 0x10AD30
Z6A1_MAP_BACK   = 0x10AEE0
Z6A1_COLL_FLAGS = 0x10B5E0
Z6A1_ENEMIES    = 0x1444C0
Z6A1_ITEMS      = 0x144680
Z6A1_IAS        = 0x1447A0
Z6A1_RINGS      = 0x145500
Z6A1_MAP_W_META = 44
Z6A1_MAP_H_META = 83

# Verified Zone 6 Act 2 (Cosmic Angel Zone) offsets (sonicn.app Level 11)
Z6A2_FG_PAL     = 0x10B5F0
Z6A2_FG_TILES   = 0x10B7F0
Z6A2_COLL_HMAP  = 0x1137F0
Z6A2_COLL_ROT   = 0x113E50
Z6A2_METATILES  = 0x114010
Z6A2_MAP_FRONT  = 0x118D20
Z6A2_MAP_BACK   = 0x118E00
Z6A2_COLL_FLAGS = 0x119220
Z6A2_ENEMIES    = 0x145B10
Z6A2_ITEMS      = 0x145DD0
Z6A2_IAS        = 0x145EC0
Z6A2_RINGS      = 0x146FB0
Z6A2_MAP_W_META = 110
Z6A2_MAP_H_META = 26

# Verified SA1 Europe ROM BG offsets for Cosmic Angel (used to derive opaque BG modal backdrop)
CAZ_ROM_BG_TILES_OFF   = 0x648CD0
CAZ_ROM_BG_TILES_BYTES = 0x2800
CAZ_ROM_BG_TM_OFF      = 0x64B4D0
CAZ_ROM_BG_TM_W        = 64
CAZ_ROM_BG_TM_H        = 29
CAZ_ROM_FG_PAL_OFF     = 0x5D7114

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""


def derive_caz_backdrop_k2ge(sa1_rom: bytes, pal12_a2: Sequence[int]) -> Tuple[int, str]:
    """
    Derive Cosmic Angel backdrop color algorithmically from SA1 Europe ROM.

    GBA Cosmic Angel palette[0] (0x0090 green) is 100% covered by the full-screen
    opaque BG3 tilemap (0 transparent pixels out of 118,784). If a DV-007 override
    exists in palette_overrides.json for 'caz', use it; otherwise derive the modal
    opaque K2GE color of zone_6_act_2_bg directly from the SA1 Europe ROM.
    """
    ov = kpal.get_override_map("caz", "backdrop")
    if 0 in ov and len(ov[0]) >= 1:
        return ov[0][0], "override"

    n_tiles = CAZ_ROM_BG_TILES_BYTES // 32
    tm = struct.unpack_from(f"<{CAZ_ROM_BG_TM_W * CAZ_ROM_BG_TM_H}H", sa1_rom, CAZ_ROM_BG_TM_OFF)
    pal_rom = [kpal.bgr555_to_k2ge(c) for c in struct.unpack_from("<256H", sa1_rom, CAZ_ROM_FG_PAL_OFF)]
    trans_px = 0
    color_hist: Counter[int] = Counter()
    tile_cache: Dict[int, List[int]] = {}
    for e in tm:
        tid = e & 0x3FF
        sp = (e >> 12) & 0xF
        if tid >= n_tiles:
            trans_px += 64
            continue
        tpx = tile_cache.get(tid)
        if tpx is None:
            tpx = ex.decode_4bpp_tile(sa1_rom, CAZ_ROM_BG_TILES_OFF + tid * 32)
            tile_cache[tid] = tpx
        for ci in tpx:
            if ci == 0:
                trans_px += 1
            else:
                color_hist[pal_rom[sp * 16 + ci]] += 1

    if trans_px == 0 and color_hist:
        modal_k2ge = color_hist.most_common(1)[0][0] & 0x0FFF
        return modal_k2ge, f"rom_bg_modal_opaque(trans_px=0,pal0=0x{pal12_a2[0]:04X})"
    return pal12_a2[0] & 0x0FFF, "pal0"


def collect_z6_act_tile_weights(
    etc: bytes,
    fg_pal_off: int,
    fg_tiles_off: int,
    coll_hmap_off: int,
    metatiles_off: int,
    map_front_off: int,
    map_back_off: int,
    mw: int,
    mh: int,
    out_weights: Dict[Tuple[int, ...], int],
) -> List[int]:
    meta_raw = ex.sn_etc_decomp(etc, metatiles_off)
    map_front = ex.sn_etc_decomp(etc, map_front_off)
    map_back = ex.sn_etc_decomp(etc, map_back_off)
    num_meta = len(meta_raw) // 288
    meta_u16 = struct.unpack(f"<{len(meta_raw) // 2}H", meta_raw)
    n_static_tiles = (coll_hmap_off - fg_tiles_off) // 32
    fg_pal12 = [kpal.bgr555_to_k2ge(c) for c in struct.unpack_from("<256H", etc, fg_pal_off)]

    pair_counts = Counter((map_front[i], map_back[i]) for i in range(mw * mh))
    tile_cols_cache: Dict[Tuple[int, int], Tuple[int, ...]] = {}
    empty = tuple([-1] * 64)

    def get_cols(tid: int, sp: int) -> Tuple[int, ...]:
        key = (tid, sp)
        if key in tile_cols_cache:
            return tile_cols_cache[key]
        if tid == 0 or tid >= n_static_tiles:
            tile_cols_cache[key] = empty
            return empty
        px4 = ex.decode_4bpp_tile(etc, fg_tiles_off + tid * 32)
        if all(p == 0 for p in px4):
            tile_cols_cache[key] = empty
            return empty
        cols = tuple(-1 if p == 0 else fg_pal12[sp * 16 + p] for p in px4)
        tile_cols_cache[key] = cols
        return cols

    for (mf_id, mb_id), w in pair_counts.items():
        for cell in range(144):
            for mid in (mf_id, mb_id):
                if mid == 0 or mid >= num_meta:
                    continue
                e = meta_u16[mid * 144 + cell]
                tid = e & 0x3FF
                sp = (e >> 12) & 0xF
                cols = get_cols(tid, sp)
                if cols != empty:
                    out_weights[cols] = out_weights.get(cols, 0) + w
                    break
    return fg_pal12


def _load_sa1_section_or_sonicn(
    section_name: str,
    sn_bytes: bytes,
    diff_report: Dict,
    sa1_rom: bytes,
) -> Tuple[bytes, str]:
    """Use GBA SA1 Europe ROM bytes whenever SonicN differs; prove equality otherwise."""
    sec = diff_report["sections"][section_name]
    if sec["common_bytes_match"] and sec["size_delta"] == 0:
        return sn_bytes, "identical"
    rom_off_hex = sec.get("sa1_eu_rom_offset")
    if not rom_off_hex:
        raise RuntimeError(
            f"Z6 {diff_report['act']} section {section_name} differs from SA1 and has no uncompressed ROM offset"
        )
    off = int(rom_off_hex, 16) - 0x08000000
    n = int(sec["sa1_bytes"])
    return sa1_rom[off : off + n], f"sa1_rom@0x{off:06X}"


def extract_z6_act(
    etc: bytes,
    sa1_rom: bytes,
    diff_report: Dict,
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    bg_backdrop_k2ge: int,
    backdrop_source: str,
    coll_sources: list,
    gfx_sources: list,
    prefix: str,
    upper: str,
    fg_pal_off: int,
    fg_tiles_off: int,
    coll_hmap_off: int,
    coll_rot_off: int,
    metatiles_off: int,
    map_front_off: int,
    map_back_off: int,
    coll_flags_off: int,
    enemies_off: int,
    items_off: int,
    ias_off: int,
    rings_off: int,
    mw: int,
    mh: int,
    out_gen: pathlib.Path,
) -> Dict:
    coll_hmap, src_hmap = _load_sa1_section_or_sonicn("height_map", ex.sn_etc_decomp(etc, coll_hmap_off), diff_report, sa1_rom)
    coll_rot, src_rot = _load_sa1_section_or_sonicn("tile_rot", ex.sn_etc_decomp(etc, coll_rot_off), diff_report, sa1_rom)
    meta_raw, src_meta = _load_sa1_section_or_sonicn("metatiles", ex.sn_etc_decomp(etc, metatiles_off), diff_report, sa1_rom)
    map_front, src_front = _load_sa1_section_or_sonicn("map_front", ex.sn_etc_decomp(etc, map_front_off), diff_report, sa1_rom)
    map_back, src_back = _load_sa1_section_or_sonicn("map_back", ex.sn_etc_decomp(etc, map_back_off), diff_report, sa1_rom)
    coll_flg, src_flg = _load_sa1_section_or_sonicn("coll_flags", ex.sn_etc_decomp(etc, coll_flags_off), diff_report, sa1_rom)
    section_sources = {
        "height_map": src_hmap,
        "tile_rot": src_rot,
        "metatiles": src_meta,
        "map_front": src_front,
        "map_back": src_back,
        "coll_flags": src_flg,
    }
    diff_note = f"level_diff={diff_report['act']}:all_common_terrain_match={diff_report['all_common_terrain_match']}"
    chip1_note = "rom_placement=chip1:f_const2"

    px_w = mw * 96
    px_h = mh * 96
    assert px_w < 15360, f"{upper} pixel width {px_w} >= 15360 (SN_DIV12_FAST16 limit)!"
    num_meta = len(meta_raw) // 288
    meta_u16 = struct.unpack(f"<{len(meta_raw) // 2}H", meta_raw)
    n_static_tiles = (coll_hmap_off - fg_tiles_off) // 32

    fg_pal_raw = struct.unpack_from("<256H", etc, fg_pal_off)
    fg_pal12 = [kpal.bgr555_to_k2ge(c) for c in fg_pal_raw]

    fg_tile_cache: Dict[Tuple[int, int], Tuple[int, int, int, int]] = {}
    rom_pool = ex.TilePool()

    def get_fg_tile(tid: int, subpal: int) -> Tuple[int, int, int, int]:
        key = (tid, subpal)
        if key in fg_tile_cache:
            return fg_tile_cache[key]
        if tid == 0 or tid >= n_static_tiles:
            fg_tile_cache[key] = (0, 0, 0, 0)
            return (0, 0, 0, 0)
        px4 = ex.decode_4bpp_tile(etc, fg_tiles_off + tid * 32)
        if all(p == 0 for p in px4):
            fg_tile_cache[key] = (0, 0, 0, 0)
            return (0, 0, 0, 0)
        cols64 = [-1 if p == 0 else fg_pal12[subpal * 16 + p] for p in px4]
        pal_i, idx64 = ex.quantize_tile_to_best_pal(cols64, scr1_pals)
        rtid, hf, vf = rom_pool.add_or_find(idx64)
        res = (rtid, pal_i, hf, vf)
        fg_tile_cache[key] = res
        return res

    pair_to_cid: Dict[Tuple[int, int], int] = {}
    pair_list: List[Tuple[int, int]] = []
    comp_map: List[int] = []
    for my in range(mh):
        for mx in range(mw):
            mf = map_front[my * mw + mx]
            mb = map_back[my * mw + mx]
            pair = (mf, mb)
            cid = pair_to_cid.get(pair)
            if cid is None:
                cid = len(pair_list)
                pair_to_cid[pair] = cid
                pair_list.append(pair)
            comp_map.append(cid)

    fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    fg_meta_tid: List[int] = []
    for mf, mb in pair_list:
        for cell in range(144):
            chosen = (0, 0, 0, 0)
            for mid in (mf, mb):
                if mid == 0 or mid >= num_meta:
                    continue
                e = meta_u16[mid * 144 + cell]
                tid = e & 0x3FF
                sp = (e >> 12) & 0xF
                if tid != 0 and tid < n_static_tiles:
                    rtid, pal_i, thf, tvf = get_fg_tile(tid, sp)
                    if rtid != 0:
                        ehf = (e >> 10) & 1
                        evf = (e >> 11) & 1
                        chosen = (rtid, pal_i, thf ^ ehf, tvf ^ evf)
                        break
            rtid, fpal, fhf, fvf = chosen
            fg_meta_tuples.append(chosen)
            fg_meta_tid.append(pack_fg_meta_word(rtid, fpal, fhf, fvf))

    # Offline VRAM slot graph coloring (255 slots, 0 collisions).
    # If a dense viewport clique exceeds 255 slots, merge only tiles in dense (>220-tile)
    # windows into their closest same-palette neighbor and log the count for docs/divergences.md.
    merged_cnt = 0
    try:
        rom_to_slot, slots_used = color_fg_slots(
            fg_meta_tid, comp_map, mw, mh, len(rom_pool.tiles), ex.VRAM_FG_CACHE_SIZE
        )
    except RuntimeError:
        n_rt = len(rom_pool.tiles)
        tile_use = [0] * n_rt
        tile_pal_hist = [{} for _ in range(n_rt)]
        for cid in comp_map:
            base = cid * 144
            for cell in range(144):
                rt, fp, _hf, _vf = fg_meta_tuples[base + cell]
                if rt != 0:
                    tile_use[rt] += 1
                    tile_pal_hist[rt][fp] = tile_pal_hist[rt].get(fp, 0) + 1
        tile_pal = [
            max(h.items(), key=lambda kv: kv[1])[0] if h else 0
            for h in tile_pal_hist
        ]

        tw, th = mw * 12, mh * 12
        grid = [0] * (tw * th)
        for my in range(mh):
            for mx in range(mw):
                base = comp_map[my * mw + mx] * 144
                for ry in range(12):
                    row_off = (my * 12 + ry) * tw + mx * 12
                    c_off = base + ry * 12
                    for rx in range(12):
                        grid[row_off + rx] = fg_meta_tuples[c_off + rx][0]
        win_sizes = []
        dense_tiles = set()
        for wy in range(0, max(1, th - 19 + 1), 4):
            for wx in range(0, max(1, tw - 24 + 1), 4):
                s = set()
                for dy in range(min(19, th - wy)):
                    ro = (wy + dy) * tw + wx
                    for dx in range(min(24, tw - wx)):
                        t = grid[ro + dx]
                        if t != 0:
                            s.add(t)
                win_sizes.append((len(s), s))
        max_win = max((sz for sz, _ in win_sizes), default=0)
        dense_thresh = min(220, max(150, max_win - 28))
        for sz, s in win_sizes:
            if sz >= dense_thresh:
                dense_tiles.update(s)
        if not dense_tiles:
            dense_tiles = set(range(1, n_rt))

        px64 = []
        for words in rom_pool.tiles:
            arr = []
            for w in words:
                for sx in range(8):
                    arr.append((w >> (14 - sx * 2)) & 3)
            px64.append(tuple(arr))

        # Order dense-window tiles by smallest same-palette pixel distance first (near-identical twins first)
        scored_order: List[Tuple[int, int, int]] = []
        for t in dense_tiles:
            pt = px64[t]
            tp = tile_pal[t]
            best_d = 65
            for k in range(1, n_rt):
                if k == t or tile_pal[k] != tp:
                    continue
                pk = px64[k]
                d = sum(1 for a, b in zip(pt, pk) if a != b)
                if d < best_d:
                    best_d = d
                    if d <= 1:
                        break
            scored_order.append((best_d, tile_use[t], t))
        scored_order.sort()
        order = [t for _d, _u, t in scored_order]

        remap = list(range(n_rt))
        active = set(range(1, n_rt))
        for batch in range(0, len(order), 6):
            for t in order[batch : batch + 6]:
                if t not in active:
                    continue
                pt = px64[t]
                tp = tile_pal[t]
                best_d = 65
                best_k = t
                for k in active:
                    if k == t or tile_pal[k] != tp:
                        continue
                    pk = px64[k]
                    d = sum(1 for a, b in zip(pt, pk) if a != b)
                    if d < best_d:
                        best_d = d
                        best_k = k
                        if d <= 2:
                            break
                if best_k != t and best_d <= 28:
                    remap[t] = best_k
                    active.remove(t)
                    merged_cnt += 1

            def root(x: int) -> int:
                while remap[x] != x:
                    remap[x] = remap[remap[x]]
                    x = remap[x]
                return x

            new_tuples = []
            new_tid = []
            for rtid, fpal, fhf, fvf in fg_meta_tuples:
                nr = root(rtid) if rtid != 0 else 0
                new_tuples.append((nr, fpal, fhf, fvf))
                new_tid.append(pack_fg_meta_word(nr, fpal, fhf, fvf))
            try:
                rom_to_slot, slots_used = color_fg_slots(
                    new_tid, comp_map, mw, mh, n_rt, ex.VRAM_FG_CACHE_SIZE
                )
                fg_meta_tuples = new_tuples
                fg_meta_tid = new_tid
                print(f"[z6] {upper}: merged {merged_cnt} same-palette dense-window tiles -> {slots_used}/255 VRAM slots")
                break
            except RuntimeError:
                continue
        else:
            raise RuntimeError(f"{upper} still exceeded 255 VRAM slots after same-palette tile merging!")

    peak_fg = 0
    for wy in range(0, px_h - 152 + 1, 32):
        ty0 = wy >> 3
        for wx in range(0, px_w - 160 + 1, 32):
            tx0 = wx >> 3
            s = set()
            for dy in range(20):
                ty = ty0 + dy
                my, ry = divmod(ty, 12)
                if my >= mh:
                    continue
                for dx in range(21):
                    tx = tx0 + dx
                    mx, rx = divmod(tx, 12)
                    if mx >= mw:
                        continue
                    cid = comp_map[my * mw + mx]
                    rtid = fg_meta_tuples[cid * 144 + ry * 12 + rx][0]
                    if rtid != 0:
                        s.add(rtid)
            if len(s) > peak_fg:
                peak_fg = len(s)

    assert peak_fg <= ex.VRAM_FG_CACHE_SIZE, f"{upper} peak FG tiles {peak_fg} > {ex.VRAM_FG_CACHE_SIZE}!"
    assert len(rom_pool.tiles) <= 1024, f"{upper} ROM FG tiles {len(rom_pool.tiles)} > 1024!"

    rings   = ex.parse_etc_ring_grid(ex.sn_etc_decomp(etc, rings_off))
    items   = ex.parse_etc_entity_grid(ex.sn_etc_decomp(etc, items_off), 3)
    enemies = ex.parse_etc_entity_grid(ex.sn_etc_decomp(etc, enemies_off), 7)
    ias     = ex.parse_etc_entity_grid(ex.sn_etc_decomp(etc, ias_off), 7)

    # Emit coll.{h,c} (placed in Chip 1 f_const2)
    coll_flg_u16 = struct.unpack(f"<{len(coll_flg) // 2}H", coll_flg)
    coll_bytes = (
        len(coll_hmap)
        + len(coll_rot)
        + len(meta_u16) * 2
        + len(map_front)
        + len(map_back)
        + len(coll_flg_u16) * 2
        + 32  # SnCollisionMap struct
    )
    coll_h = out_gen / f"{prefix}_coll.h"
    coll_c = out_gen / f"{prefix}_coll.c"
    coll_h.write_text(f"""#ifndef {upper}_COLL_H
#define {upper}_COLL_H

#include "../../src/core/sn_terrain.h"

#define {upper}_MAP_W_META  {mw}u
#define {upper}_MAP_H_META  {mh}u
#define {upper}_PX_WIDTH    {px_w}u
#define {upper}_PX_HEIGHT   {px_h}u
#define {upper}_NUM_META    {num_meta}u

extern const sn_s8  g_{prefix}_height_map[{len(coll_hmap)}];
extern const sn_u8  g_{prefix}_tile_rot[{len(coll_rot)}];
extern const sn_u16 g_{prefix}_metatiles[{len(meta_u16)}];
extern const sn_u8  g_{prefix}_map_front[{len(map_front)}];
extern const sn_u8  g_{prefix}_map_back[{len(map_back)}];
extern const sn_u16 g_{prefix}_coll_flags[{len(coll_flg_u16)}];
extern const SnCollisionMap g_{prefix}_coll_map;

#endif /* {upper}_COLL_H */
""", encoding="utf-8", newline="\n")
    provenance.stamp(coll_h, coll_sources, generator="tools/extract_z6_assets.py", notes=[diff_note, chip1_note])

    coll_c.write_text("\n\n".join([
        f'#include "{prefix}_coll.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_s8(f"g_{prefix}_height_map", coll_hmap),
        ex.format_c_array_u8(f"g_{prefix}_tile_rot", coll_rot),
        ex.format_c_array_u16(f"g_{prefix}_metatiles", meta_u16),
        ex.format_c_array_u8(f"g_{prefix}_map_front", map_front),
        ex.format_c_array_u8(f"g_{prefix}_map_back", map_back),
        ex.format_c_array_u16(f"g_{prefix}_coll_flags", coll_flg_u16),
        f"""const SnCollisionMap g_{prefix}_coll_map = {{
    g_{prefix}_height_map,
    g_{prefix}_tile_rot,
    g_{prefix}_metatiles,
    g_{prefix}_map_front,
    g_{prefix}_map_back,
    g_{prefix}_coll_flags,
    {mw}u,
    {mh}u,
    {px_w}u,
    {px_h}u
}};""",
        CHIP1_PRAGMA_END,
    ]) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(coll_c, coll_sources, generator="tools/extract_z6_assets.py", notes=[diff_note, chip1_note])

    # Emit gfx.{h,c} (distinct SCR1 palettes & backdrop per act; placed in Chip 1 f_const2)
    flat_tiles = [w for tile in rom_pool.tiles for w in tile]
    flat_scr1 = [c for p in scr1_pals for c in p]
    ring_x = [r[0] for r in rings]
    ring_y = [r[1] for r in rings]

    gfx_bytes = (
        len(flat_scr1) * 2
        + len(flat_tiles) * 2
        + len(fg_meta_tid) * 2
        + len(rom_to_slot)
        + len(comp_map) * 2
        + len(ring_x) * 2
        + len(ring_y) * 2
    )
    gfx_notes = [
        diff_note,
        chip1_note,
        f"vram_slots={slots_used}/255",
        f"backdrop=0x{bg_backdrop_k2ge:04X}:{backdrop_source}",
    ]
    if merged_cnt > 0:
        gfx_notes.append(f"dense_window_same_pal_merges={merged_cnt}")

    gfx_h = out_gen / f"{prefix}_gfx.h"
    gfx_c = out_gen / f"{prefix}_gfx.c"
    gfx_h.write_text(f"""#ifndef {upper}_GFX_H
#define {upper}_GFX_H

#include "../../src/core/sn_types.h"

#define {upper}_ROM_FG_TILE_COUNT {len(rom_pool.tiles)}u
#define {upper}_COMP_META_COUNT   {len(pair_list)}u
#define {upper}_RING_SPAWN_COUNT  {len(rings)}u
#define {upper}_BG_BACKDROP_COLOR 0x{bg_backdrop_k2ge:04X}u

extern const sn_u16 g_{prefix}_scr1_pals[{len(flat_scr1)}];
extern const sn_u16 g_{prefix}_rom_fg_tiles[{len(flat_tiles)}];
extern const sn_u16 g_{prefix}_fg_meta_tid[{len(fg_meta_tid)}];
extern const sn_u8  g_{prefix}_rom_to_slot[{len(rom_to_slot)}];
extern const sn_u16 g_{prefix}_comp_map[{len(comp_map)}];
extern const sn_u16 g_{prefix}_ring_spawn_x[{len(ring_x)}];
extern const sn_u16 g_{prefix}_ring_spawn_y[{len(ring_y)}];

#endif /* {upper}_GFX_H */
""", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_h, gfx_sources, generator="tools/extract_z6_assets.py", notes=gfx_notes)

    parts = [
        f'#include "{prefix}_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_u16(f"g_{prefix}_scr1_pals", flat_scr1, 4),
        ex.format_c_array_u16(f"g_{prefix}_rom_fg_tiles", flat_tiles),
        ex.format_c_array_u16(f"g_{prefix}_fg_meta_tid", fg_meta_tid),
        ex.format_c_array_u8(f"g_{prefix}_rom_to_slot", rom_to_slot),
        ex.format_c_array_u16(f"g_{prefix}_comp_map", comp_map),
        ex.format_c_array_u16(f"g_{prefix}_ring_spawn_x", ring_x),
        ex.format_c_array_u16(f"g_{prefix}_ring_spawn_y", ring_y),
        CHIP1_PRAGMA_END,
    ]
    gfx_c.write_text("\n\n".join(parts) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_c, gfx_sources, generator="tools/extract_z6_assets.py", notes=gfx_notes)

    # Emit entities.{h,c} (DV-001: remove SA1 special-stage entry objects; placed in Chip 1 f_const2)
    ias, removed_ias, ent_notes = ex.filter_dv001_interactables(ias)
    ent_notes = [diff_note, chip1_note] + (ent_notes or [])
    ia_x = [e[0] for e in ias]
    ia_y = [e[1] for e in ias]
    ia_t = [e[2][0] for e in ias]
    ia_d0 = bytes([e[2][1] for e in ias])
    ia_d1 = bytes([e[2][2] for e in ias])
    ia_d2 = [e[2][3] for e in ias]
    ia_d3 = [e[2][4] for e in ias]

    it_x = [e[0] for e in items]
    it_y = [e[1] for e in items]
    it_t = [e[2][0] for e in items]

    en_x = [e[0] for e in enemies]
    en_y = [e[1] for e in enemies]
    en_t = [e[2][0] for e in enemies]
    en_d0 = bytes([e[2][1] for e in enemies])
    en_d1 = bytes([e[2][2] for e in enemies])
    en_d2 = [e[2][3] for e in enemies]
    en_d3 = [e[2][4] for e in enemies]

    ent_bytes = (
        len(ias) * 9
        + len(items) * 5
        + len(enemies) * 9
    )

    ent_h = out_gen / f"{prefix}_entities.h"
    ent_c = out_gen / f"{prefix}_entities.c"
    ent_h.write_text(f"""#ifndef {upper}_ENTITIES_H
#define {upper}_ENTITIES_H

#include "../../src/core/sn_types.h"

#define {upper}_IA_COUNT      {len(ias)}u
#define {upper}_ITEMBOX_COUNT {len(items)}u
#define {upper}_ENEMY_COUNT   {len(enemies)}u

extern const sn_u16 g_{prefix}_ia_x[{len(ia_x)}];
extern const sn_u16 g_{prefix}_ia_y[{len(ia_y)}];
extern const sn_u8  g_{prefix}_ia_type[{len(ia_t)}];
extern const sn_s8  g_{prefix}_ia_d0[{len(ia_d0)}];
extern const sn_s8  g_{prefix}_ia_d1[{len(ia_d1)}];
extern const sn_u8  g_{prefix}_ia_d2[{len(ia_d2)}];
extern const sn_u8  g_{prefix}_ia_d3[{len(ia_d3)}];

extern const sn_u16 g_{prefix}_item_x[{len(it_x)}];
extern const sn_u16 g_{prefix}_item_y[{len(it_y)}];
extern const sn_u8  g_{prefix}_item_type[{len(it_t)}];

extern const sn_u16 g_{prefix}_enemy_x[{len(en_x)}];
extern const sn_u16 g_{prefix}_enemy_y[{len(en_y)}];
extern const sn_u8  g_{prefix}_enemy_type[{len(en_t)}];
extern const sn_s8  g_{prefix}_enemy_d0[{len(en_d0)}];
extern const sn_s8  g_{prefix}_enemy_d1[{len(en_d1)}];
extern const sn_u8  g_{prefix}_enemy_d2[{len(en_d2)}];
extern const sn_u8  g_{prefix}_enemy_d3[{len(en_d3)}];

#endif /* {upper}_ENTITIES_H */
""", encoding="utf-8", newline="\n")
    provenance.stamp(ent_h, coll_sources, generator="tools/extract_z6_assets.py", notes=ent_notes)

    ent_c.write_text("\n\n".join([
        f'#include "{prefix}_entities.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_u16(f"g_{prefix}_ia_x", ia_x),
        ex.format_c_array_u16(f"g_{prefix}_ia_y", ia_y),
        ex.format_c_array_u8(f"g_{prefix}_ia_type", ia_t),
        ex.format_c_array_s8(f"g_{prefix}_ia_d0", ia_d0),
        ex.format_c_array_s8(f"g_{prefix}_ia_d1", ia_d1),
        ex.format_c_array_u8(f"g_{prefix}_ia_d2", ia_d2),
        ex.format_c_array_u8(f"g_{prefix}_ia_d3", ia_d3),
        ex.format_c_array_u16(f"g_{prefix}_item_x", it_x),
        ex.format_c_array_u16(f"g_{prefix}_item_y", it_y),
        ex.format_c_array_u8(f"g_{prefix}_item_type", it_t),
        ex.format_c_array_u16(f"g_{prefix}_enemy_x", en_x),
        ex.format_c_array_u16(f"g_{prefix}_enemy_y", en_y),
        ex.format_c_array_u8(f"g_{prefix}_enemy_type", en_t),
        ex.format_c_array_s8(f"g_{prefix}_enemy_d0", en_d0),
        ex.format_c_array_s8(f"g_{prefix}_enemy_d1", en_d1),
        ex.format_c_array_u8(f"g_{prefix}_enemy_d2", en_d2),
        ex.format_c_array_u8(f"g_{prefix}_enemy_d3", en_d3),
        CHIP1_PRAGMA_END,
    ]) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(ent_c, coll_sources, generator="tools/extract_z6_assets.py", notes=ent_notes)

    print(
        f"[z6] {upper}: ROM FG={len(rom_pool.tiles)} tiles ({len(pair_list)} comp meta), "
        f"VRAM slots={slots_used}/255 (merged {merged_cnt}), peak screen FG={peak_fg}/{ex.VRAM_FG_CACHE_SIZE} | "
        f"rings={len(rings)}, ias={len(ias)} (removed {len(removed_ias)}), items={len(items)}, enemies={len(enemies)} | "
        f"bytes=(coll={coll_bytes}, gfx={gfx_bytes}, ent={ent_bytes}, total={coll_bytes + gfx_bytes + ent_bytes})"
    )
    return {
        "rom_tiles": rom_pool.tiles,
        "fg_meta_tuples": fg_meta_tuples,
        "comp_map": comp_map,
        "removed_ias": removed_ias,
        "section_sources": section_sources,
        "slots_used": slots_used,
        "merged_cnt": merged_cnt,
        "peak_fg": peak_fg,
        "rom_fg_tile_count": len(rom_pool.tiles),
        "comp_meta_count": len(pair_list),
        "counts": {
            "rings": len(rings),
            "ias": len(ias),
            "items": len(items),
            "enemies": len(enemies),
        },
        "f_const2_bytes": {
            "coll": coll_bytes,
            "gfx": gfx_bytes,
            "entities": ent_bytes,
            "total": coll_bytes + gfx_bytes + ent_bytes,
        },
        "mw": mw,
        "mh": mh,
        "px_w": px_w,
        "px_h": px_h,
    }


def render_z6_preview(
    out_png: pathlib.Path,
    act_data: Dict,
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    bg_backdrop_k2ge: int,
    cam_x: int,
    cam_y: int,
) -> None:
    img = Image.new("RGB", (160, 120), kpal.k2ge_to_rgb8(bg_backdrop_k2ge))
    px = img.load()
    rom_tiles = act_data["rom_tiles"]
    fg_meta = act_data["fg_meta_tuples"]
    comp_map = act_data["comp_map"]
    mw = act_data["mw"]
    px_w = act_data["px_w"]
    px_h = act_data["px_h"]
    for y_lcd in range(120):
        wy = cam_y + y_lcd
        if wy < 0 or wy >= px_h:
            continue
        ty = wy >> 3
        my, ry = divmod(ty, 12)
        for x_lcd in range(160):
            wx = cam_x + x_lcd
            if wx < 0 or wx >= px_w:
                continue
            tx = wx >> 3
            mx, rx = divmod(tx, 12)
            cid = comp_map[my * mw + mx]
            rtid, fpal, fhf, fvf = fg_meta[cid * 144 + ry * 12 + rx]
            if rtid != 0:
                words = rom_tiles[rtid]
                sy = (7 - (wy & 7)) if fvf else (wy & 7)
                sx = (7 - (wx & 7)) if fhf else (wx & 7)
                fc = (words[sy] >> (14 - sx * 2)) & 3
                if fc != 0:
                    px[x_lcd, y_lcd] = kpal.k2ge_to_rgb8(scr1_pals[fpal][fc])
    out_png.parent.mkdir(parents=True, exist_ok=True)
    img.resize((480, 360), Image.NEAREST).save(out_png)


def main() -> int:
    retail_root = REPO / "reference/sonicn/retail_v1.0.14"
    out_gen = REPO / "build/gen_assets"
    out_prev = REPO / "build/ngpc_preview"
    out_gen.mkdir(parents=True, exist_ok=True)
    out_prev.mkdir(parents=True, exist_ok=True)

    app_path = retail_root / "system/apps/sonicn/sonicn.app"
    etc_path = retail_root / "system/apps/sonicn/etcdata.bin"
    sa1_rom_path = REPO / "reference/sonic_advance/roms/Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
    _app, sha_app = provenance.verify_and_read(app_path, "sonicn")
    etc, sha_etc  = provenance.verify_and_read(etc_path, "sonicn")
    sa1_rom, sha_sa1 = provenance.verify_and_read(sa1_rom_path, "sa1")

    diff_dir = REPO / "build/level_diff"
    if not (diff_dir / "z6_a1.json").is_file() or not (diff_dir / "z6_a2.json").is_file():
        import diff_sonicn_vs_sa1_levels as level_diff
        rc = level_diff.main()
        if rc != 0:
            raise RuntimeError(f"diff_sonicn_vs_sa1_levels failed with exit code {rc}")
    diff_z6_a1 = json.loads((diff_dir / "z6_a1.json").read_text(encoding="utf-8"))
    diff_z6_a2 = json.loads((diff_dir / "z6_a2.json").read_text(encoding="utf-8"))

    coll_sources = [(etc_path, sha_etc), (app_path, sha_app), (sa1_rom_path, sha_sa1)]
    gfx_sources = [(etc_path, sha_etc), (app_path, sha_app), (sa1_rom_path, sha_sa1), kpal.DEFAULT_OVERRIDES_PATH]

    # Egg Rocket (Act 1) and Cosmic Angel (Act 2) have distinct GBA palettes/tilesets
    erz_weights: Dict[Tuple[int, ...], int] = {}
    pal12_erz = collect_z6_act_tile_weights(
        etc, Z6A1_FG_PAL, Z6A1_FG_TILES, Z6A1_COLL_HMAP, Z6A1_METATILES,
        Z6A1_MAP_FRONT, Z6A1_MAP_BACK, Z6A1_MAP_W_META, Z6A1_MAP_H_META, erz_weights,
    )
    erz_backdrop_k2ge = kpal.derive_backdrop_k2ge(pal12_erz, "erz")
    erz_scr1_pals, erz_meta = kpal.build_scr1_palettes_from_tiles(
        list(erz_weights.items()), pal12_erz, "erz"
    )
    print(
        f"[z6] ERZ (Act 1) SCR1 palettes derived: {erz_meta['algo_slots']} algo, "
        f"{len(erz_meta['overridden_slots'])} overrides, backdrop=0x{erz_backdrop_k2ge:04X}, "
        f"hash={erz_meta['palette_hash16']}"
    )

    caz_weights: Dict[Tuple[int, ...], int] = {}
    pal12_caz = collect_z6_act_tile_weights(
        etc, Z6A2_FG_PAL, Z6A2_FG_TILES, Z6A2_COLL_HMAP, Z6A2_METATILES,
        Z6A2_MAP_FRONT, Z6A2_MAP_BACK, Z6A2_MAP_W_META, Z6A2_MAP_H_META, caz_weights,
    )
    caz_backdrop_k2ge, caz_backdrop_src = derive_caz_backdrop_k2ge(sa1_rom, pal12_caz)
    caz_scr1_pals, caz_meta = kpal.build_scr1_palettes_from_tiles(
        list(caz_weights.items()), pal12_caz, "caz"
    )
    print(
        f"[z6] CAZ (Act 2) SCR1 palettes derived: {caz_meta['algo_slots']} algo, "
        f"{len(caz_meta['overridden_slots'])} overrides, backdrop=0x{caz_backdrop_k2ge:04X} ({caz_backdrop_src}), "
        f"hash={caz_meta['palette_hash16']}"
    )

    z6a1 = extract_z6_act(
        etc, sa1_rom, diff_z6_a1, erz_scr1_pals, erz_backdrop_k2ge, "pal0", coll_sources, gfx_sources,
        "z6_act1", "Z6_ACT1",
        Z6A1_FG_PAL, Z6A1_FG_TILES, Z6A1_COLL_HMAP, Z6A1_COLL_ROT,
        Z6A1_METATILES, Z6A1_MAP_FRONT, Z6A1_MAP_BACK, Z6A1_COLL_FLAGS,
        Z6A1_ENEMIES, Z6A1_ITEMS, Z6A1_IAS, Z6A1_RINGS,
        Z6A1_MAP_W_META, Z6A1_MAP_H_META, out_gen,
    )
    z6a2 = extract_z6_act(
        etc, sa1_rom, diff_z6_a2, caz_scr1_pals, caz_backdrop_k2ge, caz_backdrop_src, coll_sources, gfx_sources,
        "z6_act2", "Z6_ACT2",
        Z6A2_FG_PAL, Z6A2_FG_TILES, Z6A2_COLL_HMAP, Z6A2_COLL_ROT,
        Z6A2_METATILES, Z6A2_MAP_FRONT, Z6A2_MAP_BACK, Z6A2_COLL_FLAGS,
        Z6A2_ENEMIES, Z6A2_ITEMS, Z6A2_IAS, Z6A2_RINGS,
        Z6A2_MAP_W_META, Z6A2_MAP_H_META, out_gen,
    )

    manifest = {
        "zone": "z6",
        "acts": {
            "z6_act1": "Egg Rocket Zone",
            "z6_act2": "Cosmic Angel Zone",
        },
        "rom_placement": "chip1:f_const2",
        "sources": {
            "sonicn.app": sha_app,
            "etcdata.bin": sha_etc,
            "sa1_europe.gba": sha_sa1,
        },
        "palettes": {
            "erz_act1": {
                "backdrop_k2ge": f"0x{erz_backdrop_k2ge:04X}",
                "backdrop_source": "pal0",
                "algo_slots": erz_meta["algo_slots"],
                "overridden_slots": erz_meta["overridden_slots"],
                "palette_hash16": erz_meta["palette_hash16"],
            },
            "caz_act2": {
                "backdrop_k2ge": f"0x{caz_backdrop_k2ge:04X}",
                "backdrop_source": caz_backdrop_src,
                "algo_slots": caz_meta["algo_slots"],
                "overridden_slots": caz_meta["overridden_slots"],
                "palette_hash16": caz_meta["palette_hash16"],
            },
        },
        "level_diff": {
            "z6_a1": {
                "all_common_terrain_match": diff_z6_a1["all_common_terrain_match"],
                "section_sources": z6a1["section_sources"],
                "rom_fg_tiles": z6a1["rom_fg_tile_count"],
                "comp_metas": z6a1["comp_meta_count"],
                "vram_slots": z6a1["slots_used"],
                "dense_window_merges": z6a1["merged_cnt"],
                "peak_screen_fg": z6a1["peak_fg"],
                "counts": z6a1["counts"],
                "f_const2_bytes": z6a1["f_const2_bytes"],
            },
            "z6_a2": {
                "all_common_terrain_match": diff_z6_a2["all_common_terrain_match"],
                "section_sources": z6a2["section_sources"],
                "rom_fg_tiles": z6a2["rom_fg_tile_count"],
                "comp_metas": z6a2["comp_meta_count"],
                "vram_slots": z6a2["slots_used"],
                "dense_window_merges": z6a2["merged_cnt"],
                "peak_screen_fg": z6a2["peak_fg"],
                "counts": z6a2["counts"],
                "f_const2_bytes": z6a2["f_const2_bytes"],
            },
        },
        "dv001_removed_interactables": {
            "z6_act1": z6a1["removed_ias"],
            "z6_act2": z6a2["removed_ias"],
        },
    }
    (out_gen / "z6_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    # Render offline K2GE FG previews (Egg Rocket bottom launchpad + upper rocket; Cosmic Angel start + boss area)
    render_z6_preview(out_prev / "z6_act1_spawn_3x.png", z6a1, erz_scr1_pals, erz_backdrop_k2ge, 56, 7560)
    render_z6_preview(out_prev / "z6_act2_spawn_3x.png", z6a2, caz_scr1_pals, caz_backdrop_k2ge, 56, 120)
    render_z6_preview(out_prev / "z6_act2_mid_3x.png", z6a2, caz_scr1_pals, caz_backdrop_k2ge, 5200, 1200)
    print("[z6] Rendered offline K2GE previews in build/ngpc_preview/z6_act*_3x.png")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
