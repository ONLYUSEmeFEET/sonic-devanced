#!/usr/bin/env python3
"""
extract_cpz_assets.py - Script-extracted Casino Paradise Zone (Act 1 & Act 2)
collision, K2GE 2bpp graphics, and entity tables for Sonic Devanced (NGPC).

Verified retail etcdata.bin offsets (from canonical sonicn.app v1.0.14):
  CPZ Act 1 (Level 4 @ file 0x14C1E4): 74x27 metatiles (7,104 x 2,592 px)
  CPZ Act 2 (Level 5 @ file 0x14C26C): 80x29 metatiles (7,680 x 2,784 px)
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
import k2ge_art_standard as kstd
import k2ge_palette_from_gba as kpal
import provenance
from k2ge_slot_color import color_fg_slots, pack_fg_meta_word

# Verified Casino Paradise Zone Act 1 offsets (sonicn.app Level 4)
CPZ1_FG_PAL     = 0x0982E0
CPZ1_FG_TILES   = 0x0984E0
CPZ1_COLL_HMAP  = 0x0A05E0
CPZ1_COLL_ROT   = 0x0A0BD0
CPZ1_METATILES  = 0x0A0DA0
CPZ1_MAP_FRONT  = 0x0A5D10
CPZ1_MAP_BACK   = 0x0A5DB0
CPZ1_COLL_FLAGS = 0x0A6190
CPZ1_ENEMIES    = 0x13EC70
CPZ1_ITEMS      = 0x13ED70
CPZ1_IAS        = 0x13EE20
CPZ1_RINGS      = 0x13FAC0
CPZ1_MAP_W_META = 74
CPZ1_MAP_H_META = 27

# Verified Casino Paradise Zone Act 2 offsets (sonicn.app Level 5)
CPZ2_FG_PAL     = 0x0A61B0
CPZ2_FG_TILES   = 0x0A63B0
CPZ2_COLL_HMAP  = 0x0AE4B0
CPZ2_COLL_ROT   = 0x0AEAA0
CPZ2_METATILES  = 0x0AEC70
CPZ2_MAP_FRONT  = 0x0B5360
CPZ2_MAP_BACK   = 0x0B5410
CPZ2_COLL_FLAGS = 0x0B5890
CPZ2_ENEMIES    = 0x13FFD0
CPZ2_ITEMS      = 0x140120
CPZ2_IAS        = 0x140220
CPZ2_RINGS      = 0x1410F0
CPZ2_MAP_W_META = 80
CPZ2_MAP_H_META = 29


def collect_cpz_act_tile_weights(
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


def extract_boss3_scr1_pipes(
    app: bytes,
    chr4: bytes,
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    pal_slot: int = 9,
    vram_base: int = 200,
) -> Dict:
    """
    Extract full-scale retail SA1 Boss 3 Egg Ball pipes (SA1_ANIM_EGG_BALL_PIPES:
    aid 593 v0 56x32 floor/ceiling, v1 32x56 left/right wall) directly from
    sonicn.app + action_char4.bin onto CPZ SCR1 PAL 9 with HV-flip deduplication.
    Fits cleanly inside CPZ2's free SCR1 VRAM slots (167..255) with 0 OAM sprites.
    """
    app_code_off = struct.unpack_from("<I", app, 25 * 4)[0]
    pal4 = scr1_pals[pal_slot]

    def tile_hv_variants(words: Tuple[int, ...]) -> List[Tuple[Tuple[int, ...], int, int]]:
        hf = []
        for w in words:
            nw = 0
            for x in range(8):
                nw |= ((w >> (14 - x * 2)) & 3) << (x * 2)
            hf.append(nw)
        t_orig = tuple(words)
        t_hf = tuple(hf)
        t_vf = tuple(reversed(words))
        t_hvf = tuple(reversed(hf))
        return [
            (t_orig, 0, 0),
            (t_hf, 1, 0),
            (t_vf, 0, 1),
            (t_hvf, 1, 1),
        ]

    uniq_tiles: List[Tuple[int, ...]] = []
    lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}

    def intern_tile(words: Tuple[int, ...]) -> Tuple[int, int, int]:
        if words == (0,) * 8:
            return (-1, 0, 0)
        if words in lookup:
            return lookup[words]
        tid = len(uniq_tiles)
        uniq_tiles.append(words)
        for vt, hf, vf in tile_hv_variants(words):
            if vt not in lookup:
                lookup[vt] = (tid, hf, vf)
        return (tid, 0, 0)

    def encode_map(aid: int, var: int, exp_tw: int, exp_th: int) -> List[int]:
        g, pal16 = ex.decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, 0)
        h, w = len(g), len(g[0])
        nz = [(x, y) for y in range(h) for x in range(w) if g[y][x] != 0]
        x0, x1 = min(x for x, _ in nz), max(x for x, _ in nz)
        y0, y1 = min(y for _, y in nz), max(y for _, y in nz)
        assert (x1 - x0 + 1) == exp_tw * 8 and (y1 - y0 + 1) == exp_th * 8, (
            f"Unexpected Boss 3 pipe aid {aid} v{var} size {(x1-x0+1)}x{(y1-y0+1)}"
        )
        idx_map = {0: 0}
        for ci in range(1, 16):
            best_j, _ = kstd.nearest_k2ge_index(pal16[ci], pal4)
            idx_map[ci] = best_j
        entries: List[int] = []
        for ty in range(exp_th):
            for tx in range(exp_tw):
                words = []
                for r in range(8):
                    word = 0
                    for c in range(8):
                        v = idx_map[g[y0 + ty * 8 + r][x0 + tx * 8 + c]]
                        word |= v << (14 - c * 2)
                    words.append(word)
                tid, hf, vf = intern_tile(tuple(words))
                if tid < 0:
                    entries.append(0)
                else:
                    vram_tid = vram_base + tid
                    entry = (
                        (vram_tid & 0xFF)
                        | ((hf & 1) << 15)
                        | ((vf & 1) << 14)
                        | ((pal_slot & 0xF) << 9)
                        | (((vram_tid >> 8) & 1) << 8)
                    )
                    entries.append(entry)
        return entries

    h_map = encode_map(593, 0, 7, 4)
    v_map = encode_map(593, 1, 4, 7)
    assert vram_base + len(uniq_tiles) <= 255, (
        f"Boss 3 SCR1 pipe tiles overflow VRAM 255: {vram_base} + {len(uniq_tiles)}"
    )
    flat_words = [w for tile in uniq_tiles for w in tile]
    return {
        "vram_base": vram_base,
        "pal_slot": pal_slot,
        "tile_count": len(uniq_tiles),
        "tiles": flat_words,
        "h_map": h_map,
        "v_map": v_map,
    }


def extract_cpz_act(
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
    boss3_pipes: Dict = None,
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
    provenance.stamp(coll_h, coll_sources, generator="tools/extract_cpz_assets.py")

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
    provenance.stamp(coll_c, coll_sources, generator="tools/extract_cpz_assets.py")

    # Emit gfx.{h,c}
    flat_tiles = [w for tile in rom_pool.tiles for w in tile]
    flat_scr1 = [c for p in scr1_pals for c in p]
    ring_x = [r[0] for r in rings]
    ring_y = [r[1] for r in rings]

    extra_pal_h = ""
    extra_pal_c: List[str] = []
    if prefix == "cpz_act1":
        extra_pal_h = f"#define CPZ_BG_BACKDROP_COLOR 0x{bg_backdrop_k2ge:04X}u\nextern const sn_u16 g_cpz_scr1_pals[{len(flat_scr1)}];\n"
        extra_pal_c = [ex.format_c_array_u16("g_cpz_scr1_pals", flat_scr1, 4)]
    if boss3_pipes is not None:
        max_fg_slot = max(rom_to_slot) if rom_to_slot else 0
        assert max_fg_slot < boss3_pipes["vram_base"], (
            f"CPZ2 FG slot {max_fg_slot} overlaps Boss 3 pipe VRAM base {boss3_pipes['vram_base']}"
        )
        extra_pal_h += (
            f"#define {upper}_BOSS3_PIPE_VRAM_BASE  {boss3_pipes['vram_base']}u\n"
            f"#define {upper}_BOSS3_PIPE_PAL        {boss3_pipes['pal_slot']}u\n"
            f"#define {upper}_BOSS3_PIPE_TILE_COUNT {boss3_pipes['tile_count']}u\n"
            f"extern const sn_u16 g_{prefix}_boss3_pipe_tiles[{len(boss3_pipes['tiles'])}];\n"
            f"extern const sn_u16 g_{prefix}_boss3_pipe_h_map[{len(boss3_pipes['h_map'])}];\n"
            f"extern const sn_u16 g_{prefix}_boss3_pipe_v_map[{len(boss3_pipes['v_map'])}];\n"
        )
        extra_pal_c += [
            ex.format_c_array_u16(f"g_{prefix}_boss3_pipe_tiles", boss3_pipes["tiles"]),
            ex.format_c_array_u16(f"g_{prefix}_boss3_pipe_h_map", boss3_pipes["h_map"]),
            ex.format_c_array_u16(f"g_{prefix}_boss3_pipe_v_map", boss3_pipes["v_map"]),
        ]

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
    provenance.stamp(gfx_h, gfx_sources, generator="tools/extract_cpz_assets.py")

    parts = [f'#include "{prefix}_gfx.h"'] + extra_pal_c + [
        ex.format_c_array_u16(f"g_{prefix}_rom_fg_tiles", flat_tiles),
        ex.format_c_array_u16(f"g_{prefix}_fg_meta_tid", fg_meta_tid),
        ex.format_c_array_u8(f"g_{prefix}_rom_to_slot", rom_to_slot),
        ex.format_c_array_u16(f"g_{prefix}_comp_map", comp_map),
        ex.format_c_array_u16(f"g_{prefix}_ring_spawn_x", ring_x),
        ex.format_c_array_u16(f"g_{prefix}_ring_spawn_y", ring_y),
    ]
    gfx_c.write_text("\n\n".join(parts) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(gfx_c, gfx_sources, generator="tools/extract_cpz_assets.py")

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
    provenance.stamp(ent_h, coll_sources, generator="tools/extract_cpz_assets.py", notes=ent_notes)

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
    provenance.stamp(ent_c, coll_sources, generator="tools/extract_cpz_assets.py", notes=ent_notes)

    print(
        f"[cpz] {upper}: ROM FG={len(rom_pool.tiles)} tiles ({len(pair_list)} comp meta), "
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


def render_cpz_preview(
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
    chr4_path = retail_root / "system/apps/sonicn/action_char4.bin"
    app_bytes, sha_app = provenance.verify_and_read(app_path, "sonicn")
    etc, sha_etc  = provenance.verify_and_read(etc_path, "sonicn")
    chr4_bytes, sha_chr4 = provenance.verify_and_read(chr4_path, "sonicn")
    coll_sources = [(etc_path, sha_etc), (app_path, sha_app)]
    gfx_sources = [(etc_path, sha_etc), (app_path, sha_app), kpal.DEFAULT_OVERRIDES_PATH]
    cpz2_gfx_sources = [(etc_path, sha_etc), (app_path, sha_app), (chr4_path, sha_chr4), kpal.DEFAULT_OVERRIDES_PATH]

    zone_weights: Dict[Tuple[int, ...], int] = {}
    pal12_a1 = collect_cpz_act_tile_weights(
        etc, CPZ1_FG_PAL, CPZ1_FG_TILES, CPZ1_COLL_HMAP, CPZ1_METATILES,
        CPZ1_MAP_FRONT, CPZ1_MAP_BACK, CPZ1_MAP_W_META, CPZ1_MAP_H_META, zone_weights,
    )
    collect_cpz_act_tile_weights(
        etc, CPZ2_FG_PAL, CPZ2_FG_TILES, CPZ2_COLL_HMAP, CPZ2_METATILES,
        CPZ2_MAP_FRONT, CPZ2_MAP_BACK, CPZ2_MAP_W_META, CPZ2_MAP_H_META, zone_weights,
    )
    bg_backdrop_k2ge = kpal.derive_backdrop_k2ge(pal12_a1, "cpz")
    cpz_scr1_pals, cpz_meta = kpal.build_scr1_palettes_from_tiles(
        list(zone_weights.items()), pal12_a1, "cpz"
    )
    print(
        f"[cpz] SCR1 palettes derived: {cpz_meta['algo_slots']} algo, "
        f"{len(cpz_meta['overridden_slots'])} overrides, backdrop=0x{bg_backdrop_k2ge:04X}, "
        f"hash={cpz_meta['palette_hash16']}"
    )

    cpz1 = extract_cpz_act(
        etc, cpz_scr1_pals, bg_backdrop_k2ge, coll_sources, gfx_sources,
        "cpz_act1", "CPZ1",
        CPZ1_FG_PAL, CPZ1_FG_TILES, CPZ1_COLL_HMAP, CPZ1_COLL_ROT,
        CPZ1_METATILES, CPZ1_MAP_FRONT, CPZ1_MAP_BACK, CPZ1_COLL_FLAGS,
        CPZ1_ENEMIES, CPZ1_ITEMS, CPZ1_IAS, CPZ1_RINGS,
        CPZ1_MAP_W_META, CPZ1_MAP_H_META, out_gen,
    )
    boss3_pipes = extract_boss3_scr1_pipes(app_bytes, chr4_bytes, cpz_scr1_pals, pal_slot=9, vram_base=166)
    print(
        f"[cpz] Boss 3 SCR1 pipes: {boss3_pipes['tile_count']} deduplicated tiles "
        f"at VRAM {boss3_pipes['vram_base']}..{boss3_pipes['vram_base'] + boss3_pipes['tile_count'] - 1} "
        f"(PAL {boss3_pipes['pal_slot']}, 0 OAM)"
    )

    cpz2 = extract_cpz_act(
        etc, cpz_scr1_pals, bg_backdrop_k2ge, coll_sources, cpz2_gfx_sources,
        "cpz_act2", "CPZ2",
        CPZ2_FG_PAL, CPZ2_FG_TILES, CPZ2_COLL_HMAP, CPZ2_COLL_ROT,
        CPZ2_METATILES, CPZ2_MAP_FRONT, CPZ2_MAP_BACK, CPZ2_COLL_FLAGS,
        CPZ2_ENEMIES, CPZ2_ITEMS, CPZ2_IAS, CPZ2_RINGS,
        CPZ2_MAP_W_META, CPZ2_MAP_H_META, out_gen,
        boss3_pipes=boss3_pipes,
    )

    manifest = {
        "zone": "cpz",
        "sources": {"sonicn.app": sha_app, "etcdata.bin": sha_etc},
        "dv001_removed_interactables": {
            "cpz_act1": cpz1["removed_ias"],
            "cpz_act2": cpz2["removed_ias"],
        },
    }
    (out_gen / "cpz_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    render_cpz_preview(out_prev / "cpz1_spawn_3x.png", cpz1, cpz_scr1_pals, bg_backdrop_k2ge, 56, 88)
    render_cpz_preview(out_prev / "cpz2_spawn_3x.png", cpz2, cpz_scr1_pals, bg_backdrop_k2ge, 56, 560)
    render_cpz_preview(out_prev / "cpz2_boss_3x.png", cpz2, cpz_scr1_pals, bg_backdrop_k2ge, 7504, 2128)
    print("[cpz] Rendered offline K2GE previews in build/ngpc_preview/cpz*_3x.png")
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("cpz_boss3",))
    except Exception as exc:
        print(f"[cpz] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
