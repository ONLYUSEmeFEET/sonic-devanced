#!/usr/bin/env python3
"""
extract_sbz_assets.py - Script-extracted Secret Base Zone (Act 1 & Act 2)
collision, K2GE 2bpp graphics, and entity tables for Sonic Devanced (NGPC).

Verified retail etcdata.bin offsets (from canonical sonicn.app v1.0.14):
  SBZ Act 1 (Level 2 @ file 0x14C0D4): 108x16 metatiles (10,368 x 1,536 px)
  SBZ Act 2 (Level 3 @ file 0x14C15C):  94x20 metatiles ( 9,024 x 1,920 px)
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

# Verified Secret Base Zone Act 1 offsets (sonicn.app Level 2)
SBZ1_FG_PAL     = 0x07CD80
SBZ1_FG_TILES   = 0x07CF80
SBZ1_COLL_HMAP  = 0x0850C0
SBZ1_COLL_ROT   = 0x0856B0
SBZ1_METATILES  = 0x085840
SBZ1_MAP_FRONT  = 0x089DA0
SBZ1_MAP_BACK   = 0x089EB0
SBZ1_COLL_FLAGS = 0x08A170
SBZ1_ENEMIES    = 0x13D9C0
SBZ1_ITEMS      = 0x13DA60
SBZ1_IAS        = 0x13DAE0
SBZ1_RINGS      = 0x13DED0
SBZ1_MAP_W_META = 108
SBZ1_MAP_H_META = 16

# Verified Secret Base Zone Act 2 offsets (sonicn.app Level 3)
SBZ2_FG_PAL     = 0x08A190
SBZ2_FG_TILES   = 0x08A390
SBZ2_COLL_HMAP  = 0x0924D0
SBZ2_COLL_ROT   = 0x092AC0
SBZ2_METATILES  = 0x092C50
SBZ2_MAP_FRONT  = 0x097EA0
SBZ2_MAP_BACK   = 0x097FE0
SBZ2_COLL_FLAGS = 0x0982C0
SBZ2_ENEMIES    = 0x13E220
SBZ2_ITEMS      = 0x13E2D0
SBZ2_IAS        = 0x13E360
SBZ2_RINGS      = 0x13E970
SBZ2_MAP_W_META = 94
SBZ2_MAP_H_META = 20


def collect_sbz_act_tile_weights(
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
    meta_u16 = struct.unpack(f"<{len(meta_raw) // 2}H", meta_raw)
    n_static_tiles = (coll_hmap_off - fg_tiles_off) // 32
    fg_pal12 = [kpal.bgr555_to_k2ge(c) for c in struct.unpack_from("<256H", etc, fg_pal_off)]

    pair_counts = Counter((map_back[i], map_front[i]) for i in range(mw * mh))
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

    for (mb_id, mf_id), w in pair_counts.items():
        for cell in range(144):
            for mid in (mf_id, mb_id):
                e = meta_u16[mid * 144 + cell]
                tid = e & 0x3FF
                sp = (e >> 12) & 0xF
                cols = get_cols(tid, sp)
                if cols != empty:
                    out_weights[cols] = out_weights.get(cols, 0) + w
                    break
    return fg_pal12


def extract_sbz_act(
    etc: bytes,
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    bg_backdrop_k2ge: int,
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
    coll_hmap = ex.sn_etc_decomp(etc, coll_hmap_off)
    coll_rot  = ex.sn_etc_decomp(etc, coll_rot_off)
    meta_raw  = ex.sn_etc_decomp(etc, metatiles_off)
    map_front = ex.sn_etc_decomp(etc, map_front_off)
    map_back  = ex.sn_etc_decomp(etc, map_back_off)
    coll_flg  = ex.sn_etc_decomp(etc, coll_flags_off)

    px_w = mw * 96
    px_h = mh * 96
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
    for i in range(mw * mh):
        pair = (map_back[i], map_front[i])
        cid = pair_to_cid.get(pair)
        if cid is None:
            cid = len(pair_list)
            pair_to_cid[pair] = cid
            pair_list.append(pair)
        comp_map.append(cid)

    comp_tile_cache: Dict[Tuple[int, int, int, int, int, int, int, int], Tuple[int, int, int, int]] = {}

    def get_raw_cols_flipped(e: int) -> Tuple[int, ...]:
        tid = e & 0x3FF
        if tid == 0 or tid >= n_static_tiles:
            return (-1,) * 64
        px4 = ex.decode_4bpp_tile(etc, fg_tiles_off + tid * 32)
        sp = (e >> 12) & 0xF
        ehf = (e >> 10) & 1
        evf = (e >> 11) & 1
        out = [-1] * 64
        for y in range(8):
            sy = (7 - y) if evf else y
            for x in range(8):
                sx = (7 - x) if ehf else x
                p = px4[sy * 8 + sx]
                if p != 0:
                    out[y * 8 + x] = fg_pal12[sp * 16 + p]
        return tuple(out)

    fg_meta_tid: List[int] = []
    fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    for mb_id, mf_id in pair_list:
        for cell in range(144):
            ef = meta_u16[mf_id * 144 + cell]
            eb = meta_u16[mb_id * 144 + cell]
            tf, spf = ef & 0x3FF, (ef >> 12) & 0xF
            tb, spb = eb & 0x3FF, (eb >> 12) & 0xF
            hff, vff = (ef >> 10) & 1, (ef >> 11) & 1
            hfb, vfb = (eb >> 10) & 1, (eb >> 11) & 1
            valid_f = tf != 0 and tf < n_static_tiles
            valid_b = tb != 0 and tb < n_static_tiles
            if not valid_f and not valid_b:
                chosen = (0, 0, 0, 0)
            elif valid_f and not valid_b:
                rtid, pal_i, thf, tvf = get_fg_tile(tf, spf)
                chosen = (rtid, pal_i, thf ^ hff, tvf ^ vff) if rtid != 0 else (0, 0, 0, 0)
            elif valid_b and not valid_f:
                rtid, pal_i, thf, tvf = get_fg_tile(tb, spb)
                chosen = (rtid, pal_i, thf ^ hfb, tvf ^ vfb) if rtid != 0 else (0, 0, 0, 0)
            else:
                cf = get_raw_cols_flipped(ef)
                cb = get_raw_cols_flipped(eb)
                has_f = any(c != -1 for c in cf)
                has_b = any(c != -1 for c in cb)
                if not has_f and not has_b:
                    chosen = (0, 0, 0, 0)
                elif has_f and not has_b:
                    rtid, pal_i, thf, tvf = get_fg_tile(tf, spf)
                    chosen = (rtid, pal_i, thf ^ hff, tvf ^ vff) if rtid != 0 else (0, 0, 0, 0)
                elif has_b and not has_f:
                    rtid, pal_i, thf, tvf = get_fg_tile(tb, spb)
                    chosen = (rtid, pal_i, thf ^ hfb, tvf ^ vfb) if rtid != 0 else (0, 0, 0, 0)
                elif all(c != -1 for c in cf):
                    rtid, pal_i, thf, tvf = get_fg_tile(tf, spf)
                    chosen = (rtid, pal_i, thf ^ hff, tvf ^ vff) if rtid != 0 else (0, 0, 0, 0)
                else:
                    ckey = (tf, spf, hff, vff, tb, spb, hfb, vfb)
                    chosen = comp_tile_cache.get(ckey)
                    if chosen is None:
                        cols64 = [cf[k] if cf[k] != -1 else cb[k] for k in range(64)]
                        pal_i, idx64 = ex.quantize_tile_to_best_pal(cols64, scr1_pals)
                        rtid, thf, tvf = rom_pool.add_or_find(idx64)
                        chosen = (rtid, pal_i, thf, tvf) if rtid != 0 else (0, 0, 0, 0)
                        comp_tile_cache[ckey] = chosen
            rtid, pal_i, hf, vf = chosen
            fg_meta_tuples.append(chosen)
            fg_meta_tid.append(pack_fg_meta_word(rtid, pal_i, hf, vf))
    rom_to_slot, slots_used = color_fg_slots(
        fg_meta_tid, comp_map, mw, mh, len(rom_pool.tiles), ex.VRAM_FG_CACHE_SIZE
    )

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

    # Emit coll.{h,c}
    coll_flg_u16 = struct.unpack(f"<{len(coll_flg) // 2}H", coll_flg)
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
    provenance.stamp(coll_h, coll_sources, generator="tools/extract_sbz_assets.py")

    coll_c.write_text("\n\n".join([
        f'#include "{prefix}_coll.h"',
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
    ]) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(coll_c, coll_sources, generator="tools/extract_sbz_assets.py")

    # Emit gfx.{h,c}
    flat_tiles = [w for tile in rom_pool.tiles for w in tile]
    flat_scr1 = [c for p in scr1_pals for c in p]
    ring_x = [r[0] for r in rings]
    ring_y = [r[1] for r in rings]

    extra_pal_h = ""
    extra_pal_c: List[str] = []
    if prefix == "sbz_act1":
        extra_pal_h = f"#define SBZ_BG_BACKDROP_COLOR 0x{bg_backdrop_k2ge:04X}u\nextern const sn_u16 g_sbz_scr1_pals[{len(flat_scr1)}];\n"
        extra_pal_c = [ex.format_c_array_u16("g_sbz_scr1_pals", flat_scr1, 4)]

    gfx_h = out_gen / f"{prefix}_gfx.h"
    gfx_c = out_gen / f"{prefix}_gfx.c"
    gfx_h.write_text(f"""#ifndef {upper}_GFX_H
#define {upper}_GFX_H

#include "../../src/core/sn_types.h"

#define {upper}_ROM_FG_TILE_COUNT {len(rom_pool.tiles)}u
#define {upper}_COMP_META_COUNT   {len(pair_list)}u
#define {upper}_RING_SPAWN_COUNT  {len(rings)}u
{extra_pal_h}
extern const sn_u16 g_{prefix}_rom_fg_tiles[{len(flat_tiles)}];
extern const sn_u16 g_{prefix}_fg_meta_tid[{len(fg_meta_tid)}];
extern const sn_u8  g_{prefix}_rom_to_slot[{len(rom_to_slot)}];
extern const sn_u16 g_{prefix}_comp_map[{len(comp_map)}];
extern const sn_u16 g_{prefix}_ring_spawn_x[{len(ring_x)}];
extern const sn_u16 g_{prefix}_ring_spawn_y[{len(ring_y)}];

#endif /* {upper}_GFX_H */
""", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_h, gfx_sources, generator="tools/extract_sbz_assets.py")

    parts = [f'#include "{prefix}_gfx.h"'] + extra_pal_c + [
        ex.format_c_array_u16(f"g_{prefix}_rom_fg_tiles", flat_tiles),
        ex.format_c_array_u16(f"g_{prefix}_fg_meta_tid", fg_meta_tid),
        ex.format_c_array_u8(f"g_{prefix}_rom_to_slot", rom_to_slot),
        ex.format_c_array_u16(f"g_{prefix}_comp_map", comp_map),
        ex.format_c_array_u16(f"g_{prefix}_ring_spawn_x", ring_x),
        ex.format_c_array_u16(f"g_{prefix}_ring_spawn_y", ring_y),
    ]
    gfx_c.write_text("\n\n".join(parts) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_c, gfx_sources, generator="tools/extract_sbz_assets.py")

    # Emit entities.{h,c} (DV-001: remove SA1 special-stage entry objects)
    ias, removed_ias, ent_notes = ex.filter_dv001_interactables(ias)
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
    provenance.stamp(ent_h, coll_sources, generator="tools/extract_sbz_assets.py", notes=ent_notes)

    ent_c.write_text("\n\n".join([
        f'#include "{prefix}_entities.h"',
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
    ]) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(ent_c, coll_sources, generator="tools/extract_sbz_assets.py", notes=ent_notes)

    print(
        f"[sbz] {upper}: ROM FG={len(rom_pool.tiles)} tiles ({len(pair_list)} comp meta), "
        f"peak screen FG={peak_fg}/{ex.VRAM_FG_CACHE_SIZE} | "
        f"rings={len(rings)}, ias={len(ias)} (removed {len(removed_ias)}), items={len(items)}, enemies={len(enemies)}"
    )
    return {
        "rom_tiles": rom_pool.tiles,
        "fg_meta_tuples": fg_meta_tuples,
        "comp_map": comp_map,
        "removed_ias": removed_ias,
        "mw": mw,
        "mh": mh,
        "px_w": px_w,
        "px_h": px_h,
    }


def render_sbz_preview(
    out_png: pathlib.Path,
    act_data: Dict,
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    bg_backdrop_k2ge: int,
    cam_x: int,
    cam_y: int,
) -> None:
    img = Image.new("RGB", (160, 152), kpal.k2ge_to_rgb8(bg_backdrop_k2ge))
    px = img.load()
    rom_tiles = act_data["rom_tiles"]
    fg_meta = act_data["fg_meta_tuples"]
    comp_map = act_data["comp_map"]
    mw = act_data["mw"]
    px_w = act_data["px_w"]
    px_h = act_data["px_h"]
    for y_lcd in range(152):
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
    img.resize((480, 456), Image.NEAREST).save(out_png)


def main() -> int:
    retail_root = REPO / "reference/sonicn/retail_v1.0.14"
    out_gen = REPO / "build/gen_assets"
    out_prev = REPO / "build/ngpc_preview"
    out_gen.mkdir(parents=True, exist_ok=True)
    out_prev.mkdir(parents=True, exist_ok=True)

    app_path = retail_root / "system/apps/sonicn/sonicn.app"
    etc_path = retail_root / "system/apps/sonicn/etcdata.bin"
    _app, sha_app = provenance.verify_and_read(app_path, "sonicn")
    etc, sha_etc  = provenance.verify_and_read(etc_path, "sonicn")
    coll_sources = [(etc_path, sha_etc), (app_path, sha_app)]
    gfx_sources = [(etc_path, sha_etc), (app_path, sha_app), kpal.DEFAULT_OVERRIDES_PATH]

    # Pass 1: Collect weighted FG tile colors across SBZ Act 1 & Act 2 for algorithmic SCR1 palettes
    zone_weights: Dict[Tuple[int, ...], int] = {}
    pal12_a1 = collect_sbz_act_tile_weights(
        etc, SBZ1_FG_PAL, SBZ1_FG_TILES, SBZ1_COLL_HMAP, SBZ1_METATILES,
        SBZ1_MAP_FRONT, SBZ1_MAP_BACK, SBZ1_MAP_W_META, SBZ1_MAP_H_META, zone_weights,
    )
    collect_sbz_act_tile_weights(
        etc, SBZ2_FG_PAL, SBZ2_FG_TILES, SBZ2_COLL_HMAP, SBZ2_METATILES,
        SBZ2_MAP_FRONT, SBZ2_MAP_BACK, SBZ2_MAP_W_META, SBZ2_MAP_H_META, zone_weights,
    )
    bg_backdrop_k2ge = kpal.derive_backdrop_k2ge(pal12_a1, "sbz")
    sbz_scr1_pals, sbz_meta = kpal.build_scr1_palettes_from_tiles(
        list(zone_weights.items()), pal12_a1, "sbz"
    )
    print(
        f"[sbz] SCR1 palettes derived: {sbz_meta['algo_slots']} algo, "
        f"{len(sbz_meta['overridden_slots'])} overrides, backdrop=0x{bg_backdrop_k2ge:04X}, "
        f"hash={sbz_meta['palette_hash16']}"
    )

    sbz1 = extract_sbz_act(
        etc, sbz_scr1_pals, bg_backdrop_k2ge, coll_sources, gfx_sources,
        "sbz_act1", "SBZ1",
        SBZ1_FG_PAL, SBZ1_FG_TILES, SBZ1_COLL_HMAP, SBZ1_COLL_ROT,
        SBZ1_METATILES, SBZ1_MAP_FRONT, SBZ1_MAP_BACK, SBZ1_COLL_FLAGS,
        SBZ1_ENEMIES, SBZ1_ITEMS, SBZ1_IAS, SBZ1_RINGS,
        SBZ1_MAP_W_META, SBZ1_MAP_H_META, out_gen,
    )
    sbz2 = extract_sbz_act(
        etc, sbz_scr1_pals, bg_backdrop_k2ge, coll_sources, gfx_sources,
        "sbz_act2", "SBZ2",
        SBZ2_FG_PAL, SBZ2_FG_TILES, SBZ2_COLL_HMAP, SBZ2_COLL_ROT,
        SBZ2_METATILES, SBZ2_MAP_FRONT, SBZ2_MAP_BACK, SBZ2_COLL_FLAGS,
        SBZ2_ENEMIES, SBZ2_ITEMS, SBZ2_IAS, SBZ2_RINGS,
        SBZ2_MAP_W_META, SBZ2_MAP_H_META, out_gen,
    )

    manifest = {
        "zone": "sbz",
        "sources": {"sonicn.app": sha_app, "etcdata.bin": sha_etc},
        "dv001_removed_interactables": {
            "sbz_act1": sbz1["removed_ias"],
            "sbz_act2": sbz2["removed_ias"],
        },
    }
    (out_gen / "sbz_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    render_sbz_preview(out_prev / "sbz1_spawn_3x.png", sbz1, sbz_scr1_pals, bg_backdrop_k2ge, 56, 36)
    render_sbz_preview(out_prev / "sbz2_spawn_3x.png", sbz2, sbz_scr1_pals, bg_backdrop_k2ge, 56, 1520)
    render_sbz_preview(out_prev / "sbz2_boss_3x.png", sbz2, sbz_scr1_pals, bg_backdrop_k2ge, 8848, 1304)
    print("[sbz] Rendered offline K2GE previews in build/ngpc_preview/sbz*_3x.png")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
