#!/usr/bin/env python3
"""
extract_z7_assets.py - Script-extracted Zone 7 (X-Zone = Act 1,
The Moon Zone = Act 2) collision, K2GE 2bpp graphics, and entity tables
for Sonic Devanced (NGPC).

Like Zone 6, X-Zone (Act 1) and The Moon Zone (Act 2) have distinct GBA
foreground tilesets, 256-color palettes, and full-screen opaque parallax
backgrounds in Sonic Advance (Europe). This extractor derives and emits
distinct K2GE SCR1 16-palette tables and modal opaque backdrop colors for
z7_act1 and z7_act2.

All generated const arrays are placed in Chip 1 (CS1, 0x800000..0x9F7FFF,
section `f_const2`) using NgpCraft `#pragma section const f_const2` guarded
against host GCC/MSVC/test builds.

Zero-count entity/ring lists (e.g. z7_act1 itemboxes = 0; z7_act2 rings,
itemboxes, interactables = 0) emit valid C89 1-element dummy arrays
(`[1] = { 0u }` or `{ 0 }`) while preserving exact `*_COUNT 0u` macros.

Verified retail etcdata.bin offsets (from canonical sonicn.app v1.0.14):
  Zone 7 Act 1 (X-Zone, Level 12):        40x10 metatiles (3,840 x 960 px)
  Zone 7 Act 2 (The Moon Zone, Level 13): 32x3  metatiles (3,072 x 288 px)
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

# Verified Zone 7 Act 1 (X-Zone) offsets in etcdata.bin (sonicn.app Level 12 coll / slot 13 ents)
Z7A1_FG_PAL     = 0x11B710
Z7A1_FG_TILES   = 0x11B910
Z7A1_COLL_HMAP  = 0x11F910
Z7A1_COLL_ROT   = 0x11FA10
Z7A1_METATILES  = 0x11FA60
Z7A1_MAP_FRONT  = 0x1207C0
Z7A1_MAP_BACK   = 0x1207E0
Z7A1_COLL_FLAGS = 0x120830
Z7A1_ENEMIES    = 0x147780
Z7A1_ITEMS      = 0x1477C0
Z7A1_IAS        = 0x1477E0
Z7A1_RINGS      = 0x1478E0
Z7A1_MAP_W_META = 40
Z7A1_MAP_H_META = 10

# Verified Zone 7 Act 2 (The Moon Zone) offsets in etcdata.bin (sonicn.app Level 13 coll / slot 12 ents)
Z7A2_FG_PAL     = 0x119240
Z7A2_FG_TILES   = 0x119440
Z7A2_COLL_HMAP  = 0x11AD40
Z7A2_COLL_ROT   = 0x11AE00
Z7A2_METATILES  = 0x11AE10
Z7A2_MAP_FRONT  = 0x11B6C0
Z7A2_MAP_BACK   = 0x11B6D0
Z7A2_COLL_FLAGS = 0x11B700
Z7A2_ENEMIES    = 0x147730
Z7A2_ITEMS      = 0x147750
Z7A2_IAS        = 0x147760
Z7A2_RINGS      = 0x147770
Z7A2_MAP_W_META = 32
Z7A2_MAP_H_META = 3

# Verified SA1 Europe ROM BG offsets for X-Zone and The Moon Zone (100% opaque BG3 layers)
XZONE_ROM_BG_TILES_OFF   = 0x64C36C
XZONE_ROM_BG_TILES_BYTES = 0x5000
XZONE_ROM_BG_TM_OFF      = 0x65136C
XZONE_ROM_BG_TM_W        = 37
XZONE_ROM_BG_TM_H        = 23
XZONE_ROM_FG_PAL_OFF     = 0x5F1574

MOON_ROM_BG_TILES_OFF    = 0x651A30
MOON_ROM_BG_TILES_BYTES  = 0x1A00
MOON_ROM_BG_TM_OFF       = 0x653430
MOON_ROM_BG_TM_W         = 32
MOON_ROM_BG_TM_H         = 20
MOON_ROM_FG_PAL_OFF      = 0x5F905C

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""


def format_c89_u16(name: str, values: Sequence[int], per_line: int = 16) -> str:
    if len(values) == 0:
        return f"const sn_u16 {name}[1] = {{\n    0u\n}};"
    return ex.format_c_array_u16(name, values, per_line)


def format_c89_u8(name: str, values: Sequence[int]) -> str:
    if len(values) == 0:
        return f"const sn_u8 {name}[1] = {{\n    0u\n}};"
    return ex.format_c_array_u8(name, values)


def format_c89_s8(name: str, raw: bytes) -> str:
    if len(raw) == 0:
        return f"const sn_s8 {name}[1] = {{\n    0\n}};"
    return ex.format_c_array_s8(name, raw)


def derive_opaque_bg_backdrop_k2ge(
    sa1_rom: bytes,
    pal12_act: Sequence[int],
    zone_key: str,
    bg_tiles_off: int,
    bg_tiles_bytes: int,
    bg_tm_off: int,
    bg_tm_w: int,
    bg_tm_h: int,
    rom_fg_pal_off: int,
) -> Tuple[int, str]:
    """
    Derive hardware backdrop color algorithmically from SA1 Europe ROM for a
    full-screen opaque GBA BG3 layer.

    When a GBA BG has 0 transparent pixels, palette[0] is completely hidden
    behind BG3. If a DV-007 override exists in palette_overrides.json for
    `zone_key`, use it; otherwise derive the modal opaque K2GE color directly
    from the SA1 Europe ROM BG tilemap.
    """
    ov = kpal.get_override_map(zone_key, "backdrop")
    if 0 in ov and len(ov[0]) >= 1:
        return ov[0][0], "override"

    n_tiles = bg_tiles_bytes // 32
    tm = struct.unpack_from(f"<{bg_tm_w * bg_tm_h}H", sa1_rom, bg_tm_off)
    pal_rom = [kpal.bgr555_to_k2ge(c) for c in struct.unpack_from("<256H", sa1_rom, rom_fg_pal_off)]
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
            tpx = ex.decode_4bpp_tile(sa1_rom, bg_tiles_off + tid * 32)
            tile_cache[tid] = tpx
        for ci in tpx:
            if ci == 0:
                trans_px += 1
            else:
                color_hist[pal_rom[sp * 16 + ci]] += 1

    if trans_px == 0 and color_hist:
        modal_k2ge = color_hist.most_common(1)[0][0] & 0x0FFF
        return modal_k2ge, f"rom_bg_modal_opaque(trans_px=0,pal0=0x{pal12_act[0]:04X})"
    return pal12_act[0] & 0x0FFF, "pal0"


def collect_z7_act_tile_weights(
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
            f"Z7 {diff_report['act']} section {section_name} differs from SA1 and has no uncompressed ROM offset"
        )
    off = int(rom_off_hex, 16) - 0x08000000
    n = int(sec["sa1_bytes"])
    return sa1_rom[off : off + n], f"sa1_rom@0x{off:06X}"


def extract_z7_act(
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

    # Offline VRAM slot graph coloring (255 slots, 0 collisions)
    merged_cnt = 0
    rom_to_slot, slots_used = color_fg_slots(
        fg_meta_tid, comp_map, mw, mh, len(rom_pool.tiles), ex.VRAM_FG_CACHE_SIZE
    )

    peak_fg = 0
    for wy in range(0, max(1, px_h - 152 + 1), 32):
        ty0 = wy >> 3
        for wx in range(0, max(1, px_w - 160 + 1), 32):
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
    provenance.stamp(coll_h, coll_sources, generator="tools/extract_z7_assets.py", notes=[diff_note, chip1_note])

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
    provenance.stamp(coll_c, coll_sources, generator="tools/extract_z7_assets.py", notes=[diff_note, chip1_note])

    # Emit gfx.{h,c} (distinct SCR1 palettes & backdrop per act; placed in Chip 1 f_const2)
    flat_tiles = [w for tile in rom_pool.tiles for w in tile]
    flat_scr1 = [c for p in scr1_pals for c in p]
    ring_x = [r[0] for r in rings]
    ring_y = [r[1] for r in rings]
    ring_dim = max(1, len(rings))

    gfx_bytes = (
        len(flat_scr1) * 2
        + len(flat_tiles) * 2
        + len(fg_meta_tid) * 2
        + len(rom_to_slot)
        + len(comp_map) * 2
        + ring_dim * 2
        + ring_dim * 2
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
extern const sn_u16 g_{prefix}_ring_spawn_x[{ring_dim}];
extern const sn_u16 g_{prefix}_ring_spawn_y[{ring_dim}];

#endif /* {upper}_GFX_H */
""", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_h, gfx_sources, generator="tools/extract_z7_assets.py", notes=gfx_notes)

    parts = [
        f'#include "{prefix}_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_u16(f"g_{prefix}_scr1_pals", flat_scr1, 4),
        ex.format_c_array_u16(f"g_{prefix}_rom_fg_tiles", flat_tiles),
        ex.format_c_array_u16(f"g_{prefix}_fg_meta_tid", fg_meta_tid),
        ex.format_c_array_u8(f"g_{prefix}_rom_to_slot", rom_to_slot),
        ex.format_c_array_u16(f"g_{prefix}_comp_map", comp_map),
        format_c89_u16(f"g_{prefix}_ring_spawn_x", ring_x),
        format_c89_u16(f"g_{prefix}_ring_spawn_y", ring_y),
        CHIP1_PRAGMA_END,
    ]
    gfx_c.write_text("\n\n".join(parts) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_c, gfx_sources, generator="tools/extract_z7_assets.py", notes=gfx_notes)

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

    ia_dim = max(1, len(ias))
    it_dim = max(1, len(items))
    en_dim = max(1, len(enemies))

    ent_bytes = (
        ia_dim * 9
        + it_dim * 5
        + en_dim * 9
    )

    ent_h = out_gen / f"{prefix}_entities.h"
    ent_c = out_gen / f"{prefix}_entities.c"
    ent_h.write_text(f"""#ifndef {upper}_ENTITIES_H
#define {upper}_ENTITIES_H

#include "../../src/core/sn_types.h"

#define {upper}_IA_COUNT      {len(ias)}u
#define {upper}_ITEMBOX_COUNT {len(items)}u
#define {upper}_ENEMY_COUNT   {len(enemies)}u

extern const sn_u16 g_{prefix}_ia_x[{ia_dim}];
extern const sn_u16 g_{prefix}_ia_y[{ia_dim}];
extern const sn_u8  g_{prefix}_ia_type[{ia_dim}];
extern const sn_s8  g_{prefix}_ia_d0[{ia_dim}];
extern const sn_s8  g_{prefix}_ia_d1[{ia_dim}];
extern const sn_u8  g_{prefix}_ia_d2[{ia_dim}];
extern const sn_u8  g_{prefix}_ia_d3[{ia_dim}];

extern const sn_u16 g_{prefix}_item_x[{it_dim}];
extern const sn_u16 g_{prefix}_item_y[{it_dim}];
extern const sn_u8  g_{prefix}_item_type[{it_dim}];

extern const sn_u16 g_{prefix}_enemy_x[{en_dim}];
extern const sn_u16 g_{prefix}_enemy_y[{en_dim}];
extern const sn_u8  g_{prefix}_enemy_type[{en_dim}];
extern const sn_s8  g_{prefix}_enemy_d0[{en_dim}];
extern const sn_s8  g_{prefix}_enemy_d1[{en_dim}];
extern const sn_u8  g_{prefix}_enemy_d2[{en_dim}];
extern const sn_u8  g_{prefix}_enemy_d3[{en_dim}];

#endif /* {upper}_ENTITIES_H */
""", encoding="utf-8", newline="\n")
    provenance.stamp(ent_h, coll_sources, generator="tools/extract_z7_assets.py", notes=ent_notes)

    ent_c.write_text("\n\n".join([
        f'#include "{prefix}_entities.h"',
        CHIP1_PRAGMA_BEGIN,
        format_c89_u16(f"g_{prefix}_ia_x", ia_x),
        format_c89_u16(f"g_{prefix}_ia_y", ia_y),
        format_c89_u8(f"g_{prefix}_ia_type", ia_t),
        format_c89_s8(f"g_{prefix}_ia_d0", ia_d0),
        format_c89_s8(f"g_{prefix}_ia_d1", ia_d1),
        format_c89_u8(f"g_{prefix}_ia_d2", ia_d2),
        format_c89_u8(f"g_{prefix}_ia_d3", ia_d3),
        format_c89_u16(f"g_{prefix}_item_x", it_x),
        format_c89_u16(f"g_{prefix}_item_y", it_y),
        format_c89_u8(f"g_{prefix}_item_type", it_t),
        format_c89_u16(f"g_{prefix}_enemy_x", en_x),
        format_c89_u16(f"g_{prefix}_enemy_y", en_y),
        format_c89_u8(f"g_{prefix}_enemy_type", en_t),
        format_c89_s8(f"g_{prefix}_enemy_d0", en_d0),
        format_c89_s8(f"g_{prefix}_enemy_d1", en_d1),
        format_c89_u8(f"g_{prefix}_enemy_d2", en_d2),
        format_c89_u8(f"g_{prefix}_enemy_d3", en_d3),
        CHIP1_PRAGMA_END,
    ]) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(ent_c, coll_sources, generator="tools/extract_z7_assets.py", notes=ent_notes)

    print(
        f"[z7] {upper}: ROM FG={len(rom_pool.tiles)} tiles ({len(pair_list)} comp meta), "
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


def render_z7_preview(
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
    if not (diff_dir / "z7_a1.json").is_file() or not (diff_dir / "z7_a2.json").is_file():
        import diff_sonicn_vs_sa1_levels as level_diff
        rc = level_diff.main()
        if rc != 0:
            raise RuntimeError(f"diff_sonicn_vs_sa1_levels failed with exit code {rc}")
    diff_z7_a1 = json.loads((diff_dir / "z7_a1.json").read_text(encoding="utf-8"))
    diff_z7_a2 = json.loads((diff_dir / "z7_a2.json").read_text(encoding="utf-8"))

    coll_sources = [(etc_path, sha_etc), (app_path, sha_app), (sa1_rom_path, sha_sa1)]
    gfx_sources = [(etc_path, sha_etc), (app_path, sha_app), (sa1_rom_path, sha_sa1), kpal.DEFAULT_OVERRIDES_PATH]

    # X-Zone (Act 1) and The Moon Zone (Act 2) have distinct GBA palettes, tilesets, and opaque BGs
    xzone_weights: Dict[Tuple[int, ...], int] = {}
    pal12_xzone = collect_z7_act_tile_weights(
        etc, Z7A1_FG_PAL, Z7A1_FG_TILES, Z7A1_COLL_HMAP, Z7A1_METATILES,
        Z7A1_MAP_FRONT, Z7A1_MAP_BACK, Z7A1_MAP_W_META, Z7A1_MAP_H_META, xzone_weights,
    )
    xzone_backdrop_k2ge, xzone_backdrop_src = derive_opaque_bg_backdrop_k2ge(
        sa1_rom, pal12_xzone, "xzone",
        XZONE_ROM_BG_TILES_OFF, XZONE_ROM_BG_TILES_BYTES,
        XZONE_ROM_BG_TM_OFF, XZONE_ROM_BG_TM_W, XZONE_ROM_BG_TM_H,
        XZONE_ROM_FG_PAL_OFF,
    )
    xzone_scr1_pals, xzone_meta = kpal.build_scr1_palettes_from_tiles(
        list(xzone_weights.items()), pal12_xzone, "xzone"
    )
    print(
        f"[z7] X-Zone (Act 1) SCR1 palettes derived: {xzone_meta['algo_slots']} algo, "
        f"{len(xzone_meta['overridden_slots'])} overrides, backdrop=0x{xzone_backdrop_k2ge:04X} ({xzone_backdrop_src}), "
        f"hash={xzone_meta['palette_hash16']}"
    )

    moon_weights: Dict[Tuple[int, ...], int] = {}
    pal12_moon = collect_z7_act_tile_weights(
        etc, Z7A2_FG_PAL, Z7A2_FG_TILES, Z7A2_COLL_HMAP, Z7A2_METATILES,
        Z7A2_MAP_FRONT, Z7A2_MAP_BACK, Z7A2_MAP_W_META, Z7A2_MAP_H_META, moon_weights,
    )
    moon_backdrop_k2ge, moon_backdrop_src = derive_opaque_bg_backdrop_k2ge(
        sa1_rom, pal12_moon, "moon",
        MOON_ROM_BG_TILES_OFF, MOON_ROM_BG_TILES_BYTES,
        MOON_ROM_BG_TM_OFF, MOON_ROM_BG_TM_W, MOON_ROM_BG_TM_H,
        MOON_ROM_FG_PAL_OFF,
    )
    moon_scr1_pals, moon_meta = kpal.build_scr1_palettes_from_tiles(
        list(moon_weights.items()), pal12_moon, "moon"
    )
    print(
        f"[z7] The Moon Zone (Act 2) SCR1 palettes derived: {moon_meta['algo_slots']} algo, "
        f"{len(moon_meta['overridden_slots'])} overrides, backdrop=0x{moon_backdrop_k2ge:04X} ({moon_backdrop_src}), "
        f"hash={moon_meta['palette_hash16']}"
    )

    z7a1 = extract_z7_act(
        etc, sa1_rom, diff_z7_a1, xzone_scr1_pals, xzone_backdrop_k2ge, xzone_backdrop_src,
        coll_sources, gfx_sources,
        "z7_act1", "Z7_ACT1",
        Z7A1_FG_PAL, Z7A1_FG_TILES, Z7A1_COLL_HMAP, Z7A1_COLL_ROT,
        Z7A1_METATILES, Z7A1_MAP_FRONT, Z7A1_MAP_BACK, Z7A1_COLL_FLAGS,
        Z7A1_ENEMIES, Z7A1_ITEMS, Z7A1_IAS, Z7A1_RINGS,
        Z7A1_MAP_W_META, Z7A1_MAP_H_META, out_gen,
    )
    z7a2 = extract_z7_act(
        etc, sa1_rom, diff_z7_a2, moon_scr1_pals, moon_backdrop_k2ge, moon_backdrop_src,
        coll_sources, gfx_sources,
        "z7_act2", "Z7_ACT2",
        Z7A2_FG_PAL, Z7A2_FG_TILES, Z7A2_COLL_HMAP, Z7A2_COLL_ROT,
        Z7A2_METATILES, Z7A2_MAP_FRONT, Z7A2_MAP_BACK, Z7A2_COLL_FLAGS,
        Z7A2_ENEMIES, Z7A2_ITEMS, Z7A2_IAS, Z7A2_RINGS,
        Z7A2_MAP_W_META, Z7A2_MAP_H_META, out_gen,
    )

    manifest = {
        "zone": "z7",
        "acts": {
            "z7_act1": "X-Zone",
            "z7_act2": "The Moon Zone",
        },
        "rom_placement": "chip1:f_const2",
        "sources": {
            "sonicn.app": sha_app,
            "etcdata.bin": sha_etc,
            "sa1_europe.gba": sha_sa1,
        },
        "palettes": {
            "xzone_act1": {
                "backdrop_k2ge": f"0x{xzone_backdrop_k2ge:04X}",
                "backdrop_source": xzone_backdrop_src,
                "algo_slots": xzone_meta["algo_slots"],
                "overridden_slots": xzone_meta["overridden_slots"],
                "palette_hash16": xzone_meta["palette_hash16"],
            },
            "moon_act2": {
                "backdrop_k2ge": f"0x{moon_backdrop_k2ge:04X}",
                "backdrop_source": moon_backdrop_src,
                "algo_slots": moon_meta["algo_slots"],
                "overridden_slots": moon_meta["overridden_slots"],
                "palette_hash16": moon_meta["palette_hash16"],
            },
        },
        "level_diff": {
            "z7_a1": {
                "all_common_terrain_match": diff_z7_a1["all_common_terrain_match"],
                "section_sources": z7a1["section_sources"],
                "rom_fg_tiles": z7a1["rom_fg_tile_count"],
                "comp_metas": z7a1["comp_meta_count"],
                "vram_slots": z7a1["slots_used"],
                "dense_window_merges": z7a1["merged_cnt"],
                "peak_screen_fg": z7a1["peak_fg"],
                "counts": z7a1["counts"],
                "f_const2_bytes": z7a1["f_const2_bytes"],
            },
            "z7_a2": {
                "all_common_terrain_match": diff_z7_a2["all_common_terrain_match"],
                "section_sources": z7a2["section_sources"],
                "rom_fg_tiles": z7a2["rom_fg_tile_count"],
                "comp_metas": z7a2["comp_meta_count"],
                "vram_slots": z7a2["slots_used"],
                "dense_window_merges": z7a2["merged_cnt"],
                "peak_screen_fg": z7a2["peak_fg"],
                "counts": z7a2["counts"],
                "f_const2_bytes": z7a2["f_const2_bytes"],
            },
        },
        "dv001_removed_interactables": {
            "z7_act1": z7a1["removed_ias"],
            "z7_act2": z7a2["removed_ias"],
        },
    }
    (out_gen / "z7_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    # Render offline K2GE FG previews (X-Zone Egg Wrecker / Egg X arenas; Moon Zone lunar ground)
    render_z7_preview(out_prev / "z7_act1_wrecker_3x.png", z7a1, xzone_scr1_pals, xzone_backdrop_k2ge, 760, 680)
    render_z7_preview(out_prev / "z7_act1_eggx_3x.png", z7a1, xzone_scr1_pals, xzone_backdrop_k2ge, 2400, 320)
    render_z7_preview(out_prev / "z7_act2_moon_3x.png", z7a2, moon_scr1_pals, moon_backdrop_k2ge, 0, 168)
    print("[z7] Rendered offline K2GE previews in build/ngpc_preview/z7_act*_3x.png")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
