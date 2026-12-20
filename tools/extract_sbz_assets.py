#!/usr/bin/env python3
"""
extract_sbz_assets.py - Exact script-extracted Secret Base Zone (Act 1 & Act 2)
collision, K2GE 2bpp graphics, and entity tables for Sonic Devanced (NGPC).

Verified retail etcdata.bin offsets (from canonical sonicn.app v1.0.14):
  SBZ Act 1 (Level 2 @ file 0x14C0D4): 108x16 metatiles (10,368 x 1,536 px)
  SBZ Act 2 (Level 3 @ file 0x14C15C):  94x20 metatiles ( 9,024 x 1,920 px)
"""
from __future__ import annotations

import pathlib
import struct
import sys
from typing import Dict, List, Sequence, Tuple

from PIL import Image, ImageDraw

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import extract_nghz_assets as ex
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

# Dark industrial charcoal-teal factory backdrop (maximizes contrast for mint steel, girders, Sonic & rings)
SBZ_BG_BACKDROP_K2GE = 0x0221

# 16 curated material-coherent K2GE 0x0BGR palettes derived directly from etcdata.bin @ 0x07CD80
SBZ_SCR1_MATERIAL_PALS: List[Tuple[int, int, int, int]] = [
    (0, 0x0365, 0x05B8, 0x07FD),  #  0: Industrial teal-mint steel walls (SP0)
    (0, 0x0244, 0x0496, 0x05DB),  #  1: Shaded teal steel & rivets (SP0)
    (0, 0x0367, 0x08BB, 0x0DEE),  #  2: Cool blue-grey steel girders & floors (SP0/SP2)
    (0, 0x0599, 0x0BCC, 0x0FFF),  #  3: Bright chrome / white steel highlights (SP0/SP8)
    (0, 0x0023, 0x009F, 0x00DF),  #  4: Yellow-amber caution hazard stripes (SP0/SP1/SP2)
    (0, 0x0036, 0x006F, 0x04FF),  #  5: Warm orange-gold industrial pipes (SP0/SP2)
    (0, 0x0221, 0x0672, 0x0BD9),  #  6: Slate-blue columns & trusses (SP1/SP2)
    (0, 0x0672, 0x09A5, 0x0DFE),  #  7: Bright steel-blue panels (SP1/SP2)
    (0, 0x0000, 0x0255, 0x0577),  #  8: Dark shadow iron & outlines (SP2)
    (0, 0x0255, 0x0577, 0x09BB),  #  9: Mid blue-grey pipes & tubes (SP2)
    (0, 0x0007, 0x000F, 0x00AF),  # 10: Red warning lights & glowing vents (SP3/SP5)
    (0, 0x000D, 0x005F, 0x00FF),  # 11: Molten lava / orange-yellow glow (SP5)
    (0, 0x0435, 0x068A, 0x0BEF),  # 12: Purple-indigo machinery & ducts (SP4)
    (0, 0x0230, 0x0685, 0x07FE),  # 13: Dark olive-teal plates (SP3)
    (0, 0x0244, 0x069A, 0x0BFF),  # 14: Cyan-lavender steel trim (SP3/SP4)
    (0, 0x0000, 0x08BB, 0x0FFF),  # 15: High-contrast steel on dark outline (SP0/SP2)
]


def extract_sbz_act(
    etc: bytes,
    sha_etc: str,
    sha_app: str,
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
    fg_pal12 = [ex.bgr555_to_k2ge(c) for c in fg_pal_raw]

    # Build lossless flip-deduplicated 2bpp FG tile pool from composite front+back metatiles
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
        pal_i, idx64 = ex.quantize_tile_to_best_pal(cols64, SBZ_SCR1_MATERIAL_PALS)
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

    fg_meta_tid: List[int] = []
    fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    for mb_id, mf_id in pair_list:
        for cell in range(144):
            chosen = (0, 0, 0, 0)
            for mid in (mf_id, mb_id):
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
            rtid, pal_i, hf, vf = chosen
            fg_meta_tuples.append(chosen)
            fg_meta_tid.append(pack_fg_meta_word(rtid, pal_i, hf, vf))
    rom_to_slot, slots_used = color_fg_slots(
        fg_meta_tid, comp_map, mw, mh, len(rom_pool.tiles), ex.VRAM_FG_CACHE_SIZE
    )

    # Check peak simultaneous unique FG tiles across entire map on 160x152 viewport (21x20 tiles)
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

    # Parse entities
    rings   = ex.parse_etc_ring_grid(ex.sn_etc_decomp(etc, rings_off))
    items   = ex.parse_etc_entity_grid(ex.sn_etc_decomp(etc, items_off), 3)
    enemies = ex.parse_etc_entity_grid(ex.sn_etc_decomp(etc, enemies_off), 7)
    ias     = ex.parse_etc_entity_grid(ex.sn_etc_decomp(etc, ias_off), 7)

    # Emit coll.{h,c}
    coll_flg_u16 = struct.unpack(f"<{len(coll_flg) // 2}H", coll_flg)
    with open(out_gen / f"{prefix}_coll.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef {upper}_COLL_H
#define {upper}_COLL_H

/* Generated by tools/extract_sbz_assets.py from canonical SonicN Retail v1.0.14. */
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
""")

    with open(out_gen / f"{prefix}_coll.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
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
        ]) + "\n")

    # Emit gfx.{h,c}
    flat_tiles = [w for tile in rom_pool.tiles for w in tile]
    flat_scr1 = [c for p in SBZ_SCR1_MATERIAL_PALS for c in p]
    ring_x = [r[0] for r in rings]
    ring_y = [r[1] for r in rings]

    extra_pal_h = ""
    extra_pal_c: List[str] = []
    if prefix == "sbz_act1":
        extra_pal_h = f"#define SBZ_BG_BACKDROP_COLOR 0x{SBZ_BG_BACKDROP_K2GE:04X}u\nextern const sn_u16 g_sbz_scr1_pals[{len(flat_scr1)}];\n"
        extra_pal_c = [ex.format_c_array_u16("g_sbz_scr1_pals", flat_scr1, 4)]

    with open(out_gen / f"{prefix}_gfx.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef {upper}_GFX_H
#define {upper}_GFX_H

/* Generated by tools/extract_sbz_assets.py from canonical SonicN Retail v1.0.14. */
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
""")

    with open(out_gen / f"{prefix}_gfx.c", "w", encoding="utf-8", newline="\n") as f:
        parts = [f'#include "{prefix}_gfx.h"'] + extra_pal_c + [
            ex.format_c_array_u16(f"g_{prefix}_rom_fg_tiles", flat_tiles),
            ex.format_c_array_u16(f"g_{prefix}_fg_meta_tid", fg_meta_tid),
            ex.format_c_array_u8(f"g_{prefix}_rom_to_slot", rom_to_slot),
            ex.format_c_array_u16(f"g_{prefix}_comp_map", comp_map),
            ex.format_c_array_u16(f"g_{prefix}_ring_spawn_x", ring_x),
            ex.format_c_array_u16(f"g_{prefix}_ring_spawn_y", ring_y),
        ]
        f.write("\n\n".join(parts) + "\n")

    # Emit entities.{h,c}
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

    with open(out_gen / f"{prefix}_entities.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef {upper}_ENTITIES_H
#define {upper}_ENTITIES_H

/* Generated by tools/extract_sbz_assets.py from canonical SonicN Retail v1.0.14. */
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
""")

    with open(out_gen / f"{prefix}_entities.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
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
        ]) + "\n")

    print(
        f"[sbz] {upper}: ROM FG={len(rom_pool.tiles)} tiles ({len(pair_list)} comp meta), "
        f"peak screen FG={peak_fg}/{ex.VRAM_FG_CACHE_SIZE} | "
        f"rings={len(rings)}, ias={len(ias)}, items={len(items)}, enemies={len(enemies)}"
    )
    return {
        "rom_tiles": rom_pool.tiles,
        "fg_meta_tuples": fg_meta_tuples,
        "comp_map": comp_map,
        "mw": mw,
        "mh": mh,
        "px_w": px_w,
        "px_h": px_h,
    }


def render_sbz_preview(out_png: pathlib.Path, act_data: Dict, cam_x: int, cam_y: int) -> None:
    img = Image.new("RGB", (160, 152), ex.k2ge_to_rgb8(SBZ_BG_BACKDROP_K2GE))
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
                    px[x_lcd, y_lcd] = ex.k2ge_to_rgb8(SBZ_SCR1_MATERIAL_PALS[fpal][fc])
    out_png.parent.mkdir(parents=True, exist_ok=True)
    img.resize((480, 456), Image.NEAREST).save(out_png)


def main() -> int:
    retail_root = REPO / "reference/sonicn/retail_v1.0.14"
    out_gen = REPO / "build/gen_assets"
    out_prev = REPO / "build/ngpc_preview"
    out_gen.mkdir(parents=True, exist_ok=True)
    out_prev.mkdir(parents=True, exist_ok=True)

    canon = ex.load_canonical_manifest(REPO)
    _app, sha_app = ex.verify_and_load(retail_root, "system/apps/sonicn/sonicn.app", canon)
    etc, sha_etc  = ex.verify_and_load(retail_root, "system/apps/sonicn/etcdata.bin", canon)

    sbz1 = extract_sbz_act(
        etc, sha_etc, sha_app, "sbz_act1", "SBZ1",
        SBZ1_FG_PAL, SBZ1_FG_TILES, SBZ1_COLL_HMAP, SBZ1_COLL_ROT,
        SBZ1_METATILES, SBZ1_MAP_FRONT, SBZ1_MAP_BACK, SBZ1_COLL_FLAGS,
        SBZ1_ENEMIES, SBZ1_ITEMS, SBZ1_IAS, SBZ1_RINGS,
        SBZ1_MAP_W_META, SBZ1_MAP_H_META, out_gen,
    )
    sbz2 = extract_sbz_act(
        etc, sha_etc, sha_app, "sbz_act2", "SBZ2",
        SBZ2_FG_PAL, SBZ2_FG_TILES, SBZ2_COLL_HMAP, SBZ2_COLL_ROT,
        SBZ2_METATILES, SBZ2_MAP_FRONT, SBZ2_MAP_BACK, SBZ2_COLL_FLAGS,
        SBZ2_ENEMIES, SBZ2_ITEMS, SBZ2_IAS, SBZ2_RINGS,
        SBZ2_MAP_W_META, SBZ2_MAP_H_META, out_gen,
    )

    # Render offline K2GE 3x previews of SBZ1 start, SBZ1 mid, SBZ2 start, SBZ2 Boss 2 arena!
    render_sbz_preview(out_prev / "sbz1_spawn_3x.png", sbz1, 56, 36)
    render_sbz_preview(out_prev / "sbz2_spawn_3x.png", sbz2, 56, 1520)
    render_sbz_preview(out_prev / "sbz2_boss_3x.png", sbz2, 8848, 1304)
    print("[sbz] Rendered offline K2GE previews in build/ngpc_preview/sbz*_3x.png")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
