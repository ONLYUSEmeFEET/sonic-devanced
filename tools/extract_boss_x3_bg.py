#!/usr/bin/env python3
"""
Extract the full retail Sonic Advance / SonicN Boss 7-X3 Egg X body
for X-Zone (SN_BZ7_X3) onto NGPC K2GE SCR1 (0 OAM sprites, Chip 1 f_const2).

Inputs (SHA-256 verified against manifests/canonical_sonicn_v1.0.14.sha256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin

Outputs:
  - build/gen_assets/boss_x3_scr1.h
  - build/gen_assets/boss_x3_scr1.c (placed in Chip 1 f_const2)
  - build/ngpc_preview/boss_x3_scr1_3x.png
"""

from __future__ import annotations

import pathlib
import struct
import sys
from typing import Dict, List, Tuple

from PIL import Image

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import extract_boss_xtra_bg as bx  # noqa: E402
import extract_nghz_assets as ex  # noqa: E402
import k2ge_art_standard as kstd  # noqa: E402
import k2ge_palette_from_gba as kpal  # noqa: E402
import provenance  # noqa: E402


def main() -> int:
    retail_root = REPO / "reference/sonicn/retail_v1.0.14"
    app_p = retail_root / "system/apps/sonicn/sonicn.app"
    chr4_p = retail_root / "system/apps/sonicn/action_char4.bin"

    app, sha_app = provenance.verify_and_read(app_p, "sonicn")
    chr4, sha_chr4 = provenance.verify_and_read(chr4_p, "sonicn")
    code_off = struct.unpack_from("<I", app, 25 * 4)[0]

    # Retail SA1/SonicN Egg X main chassis (687) + side rotary drums (688 v8)
    bw, bh, box, boy = bx.get_dim_info(app, code_off, 687, 0, 0)
    bg, bpal = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 687, 0, 0)
    rw, rh, rox, roy = bx.get_dim_info(app, code_off, 688, 8, 0)
    rg, rpal = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 688, 8, 0)

    CW, CH = 96, 80
    cx, cy = 48, 36
    canvas: List[List[int]] = [[-1] * CW for _ in range(CH)]

    def blit(g: List[List[int]], pal: List[int], w: int, h: int, ox: int, oy: int, dx_off: int, dy_off: int, hflip: bool = False) -> None:
        for y in range(h):
            for x in range(w):
                sx = (w - 1 - x) if hflip else x
                ci = g[y][sx]
                if ci != 0:
                    tx = cx + dx_off + x - ox
                    ty = cy + dy_off + y - oy
                    if 0 <= tx < CW and 0 <= ty < CH:
                        canvas[ty][tx] = bx.lift_dark_outline_k2ge(pal[ci])

    # Composite ONLY the full-resolution static Egg X core chassis onto SCR1.
    # Dynamic rotary drums (ROT_IDLE/LASER/SPIKE/ORB), Eggman, claws, and bombs remain in OAM.
    blit(bg, bpal, bw, bh, box, boy, 0, 0, hflip=False)

    min_x, max_x, min_y, max_y = CW, -1, CH, -1
    for y in range(CH):
        for x in range(CW):
            if canvas[y][x] >= 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    raw_w = max_x - min_x + 1
    raw_h = max_y - min_y + 1
    map_w = (raw_w + 7) // 8
    map_h = (raw_h + 7) // 8
    pw = map_w * 8
    ph = map_h * 8
    pad_l = (pw - raw_w) // 2
    pad_t = (ph - raw_h) // 2

    grid: List[List[int]] = [[-1] * pw for _ in range(ph)]
    for y in range(raw_h):
        for x in range(raw_w):
            grid[pad_t + y][pad_l + x] = canvas[min_y + y][min_x + x]

    anchor_ox = (cx - min_x) + pad_l
    anchor_oy = (cy - min_y) + pad_t

    tile_color_counts: List[List[Tuple[int, int]]] = []
    tile_grids: List[List[int]] = []
    for ty in range(map_h):
        for tx in range(map_w):
            tg: List[int] = []
            counts: Dict[int, int] = {}
            for y in range(8):
                for x in range(8):
                    c = grid[ty * 8 + y][tx * 8 + x]
                    tg.append(c)
                    if c >= 0:
                        counts[c] = counts.get(c, 0) + 1
            tile_grids.append(tg)
            tile_color_counts.append(sorted(counts.items(), key=lambda kv: (-kv[1], kv[0])))

    pals = bx.choose_scr1_palettes(tile_color_counts, max_pals=16)
    pals_flash = [bx.make_hurt_flash_pal(p) for p in pals]

    # Deduplicate tiles (including H/V flips)
    uniq_tiles: List[Tuple[int, ...]] = []
    tile_idx_map: Dict[Tuple[int, ...], int] = {}
    scr_map: List[int] = []
    for tg in tile_grids:
        if all(c < 0 for c in tg):
            scr_map.append(0)
            continue
        best_err = 1 << 60
        best_pi = 0
        best_idx64: Tuple[int, ...] = tuple([0] * 64)
        for pi, pal in enumerate(pals):
            err = 0
            idxs = [0] * 64
            for k, c in enumerate(tg):
                if c < 0:
                    continue
                bi, d = kstd.nearest_k2ge_index(c, pal)
                idxs[k] = bi
                err += d
            if err < best_err:
                best_err = err
                best_pi = pi
                best_idx64 = tuple(idxs)
        if all(v == 0 for v in best_idx64):
            scr_map.append(0)
            continue
        found = None
        for vf in (0, 1):
            for hf in (0, 1):
                f = bx.flip_idx64(best_idx64, hf, vf)
                if f in tile_idx_map:
                    found = (tile_idx_map[f], hf, vf)
                    break
            if found is not None:
                break
        if found is not None:
            tid, hf, vf = found
        else:
            tid = len(uniq_tiles)
            uniq_tiles.append(best_idx64)
            tile_idx_map[best_idx64] = tid
            hf, vf = 0, 0
        vram_tid = 1 + tid
        entry = (vram_tid & 0x1FF) | ((best_pi & 0xF) << 9) | (vf << 14) | (hf << 15)
        scr_map.append(entry)

    # Render 3x preview over X-Zone sky-like dark backdrop
    prev = Image.new("RGB", (pw * 2 + 16, ph), (28, 22, 64))
    ppx = prev.load()
    for variant, x_off, pal_set in ((0, 0, pals), (1, pw + 16, pals_flash)):
        for ty in range(map_h):
            for tx in range(map_w):
                e = scr_map[ty * map_w + tx]
                if e == 0:
                    continue
                tid = (e & 0x1FF) - 1
                pi = (e >> 9) & 0xF
                vf = (e >> 14) & 1
                hf = (e >> 15) & 1
                idx64 = bx.flip_idx64(uniq_tiles[tid], hf, vf)
                p4 = pal_set[pi]
                for y in range(8):
                    for x in range(8):
                        ci = idx64[y * 8 + x]
                        if ci != 0:
                            ppx[x_off + tx * 8 + x, ty * 8 + y] = kpal.k2ge_to_rgb8(p4[ci])
    prev_dir = REPO / "build" / "ngpc_preview"
    prev_dir.mkdir(parents=True, exist_ok=True)
    prev.resize((prev.width * 3, prev.height * 3), Image.NEAREST).save(prev_dir / "boss_x3_scr1_3x.png")

    gen_dir = REPO / "build" / "gen_assets"
    gen_dir.mkdir(parents=True, exist_ok=True)
    tile_words: List[int] = []
    for t in uniq_tiles:
        tile_words.extend(bx.encode_tile_words(t))
    flat_pals = [c for p in pals for c in p]
    flat_flash = [c for p in pals_flash for c in p]

    h_text = f"""#ifndef BOSS_X3_SCR1_H
#define BOSS_X3_SCR1_H

#include "../../src/core/sn_types.h"

#define BOSS_X3_SCR1_MAP_W      {map_w}u
#define BOSS_X3_SCR1_MAP_H      {map_h}u
#define BOSS_X3_SCR1_PX_W       {pw}
#define BOSS_X3_SCR1_PX_H       {ph}
#define BOSS_X3_SCR1_OX         {anchor_ox}
#define BOSS_X3_SCR1_OY         {anchor_oy}
#define BOSS_X3_SCR1_TILE_COUNT {len(uniq_tiles)}u
#define BOSS_X3_SCR1_PAL_WORDS  {len(flat_pals)}u

extern const sn_u16 g_boss_x3_scr1_pals[{len(flat_pals)}];
extern const sn_u16 g_boss_x3_scr1_pals_flash[{len(flat_flash)}];
extern const sn_u16 g_boss_x3_scr1_tiles[{len(tile_words)}];
extern const sn_u16 g_boss_x3_scr1_map[{len(scr_map)}];

#endif /* BOSS_X3_SCR1_H */
"""

    def fmt_arr(name: str, vals: List[int], per_row: int = 8) -> str:
        lines = [f"const sn_u16 {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per_row):
            chunk = ", ".join(f"0x{v:04X}u" for v in vals[i : i + per_row])
            lines.append(f"    {chunk},")
        lines.append("};")
        return "\n".join(lines)

    c_text = f"""#include "boss_x3_scr1.h"

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif

{fmt_arr("g_boss_x3_scr1_pals", flat_pals, 4)}

{fmt_arr("g_boss_x3_scr1_pals_flash", flat_flash, 4)}

{fmt_arr("g_boss_x3_scr1_tiles", tile_words, 8)}

{fmt_arr("g_boss_x3_scr1_map", scr_map, map_w)}

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif
"""
    sources = [(app_p, sha_app), (chr4_p, sha_chr4)]
    note = f"eggx_scr1: {map_w}x{map_h} tiles ({pw}x{ph} px), {len(uniq_tiles)} unique tiles, 16 palettes, chip1:f_const2"
    (gen_dir / "boss_x3_scr1.h").write_text(h_text, encoding="utf-8")
    (gen_dir / "boss_x3_scr1.c").write_text(c_text, encoding="utf-8")
    provenance.stamp(gen_dir / "boss_x3_scr1.h", sources, generator="tools/extract_boss_x3_bg.py", notes=[note])
    provenance.stamp(gen_dir / "boss_x3_scr1.c", sources, generator="tools/extract_boss_x3_bg.py", notes=[note])
    print(f"[boss_x3_scr1] {map_w}x{map_h} tiles ({pw}x{ph} px), {len(uniq_tiles)} unique tiles, 16 palettes -> boss_x3_scr1.{{h,c}}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
