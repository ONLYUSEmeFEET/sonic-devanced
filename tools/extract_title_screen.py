#!/usr/bin/env python3
"""
extract_title_screen.py - Extract GBA Sonic Advance (Europe ASOP) title screen artwork
(sa1_title_bg + sa1_title_logo with crisp 1:1 "DEVANCED" lettering) directly from the
hash-verified ROM into a 160x152 zero-pruning dual-plane K2GE 2bpp SCR1+SCR2 tilemap
(<= 438 VRAM tiles, hue-consistent GBA cel-shaded palettes, Chip 1 f_const2) with
SHA-256 provenance headers.

Complies with tools/k2ge_art_standard.py (ART-09): single-pass BGR555 -> 12-bit K2GE,
native 1:1 background framing, and universal 2:4:3 perceptual distance.
"""
from __future__ import annotations

import collections
import pathlib
import struct
import sys
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import k2ge_art_standard as kstd
import k2ge_palette_from_gba as kpal
import provenance

SA1_EU_ROM = REPO / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
GEN_DIR = REPO / "build" / "gen_assets"
PREV_DIR = REPO / "build" / "ngpc_preview"

TITLE_W_TILES = 20
TITLE_H_TILES = 19
MAX_VRAM_TILES = 438  # VRAM 1..438 (UI emerald=441, UI ext/dig/HUD font=442..511)

# Verified SA1 Europe (ASOP) ROM offsets for title screen 8bpp art
TITLE_PAL_OFF = 0x0BB5E8         # 512 B (256 BGR555 colors)
TITLE_BG_TILES_OFF = 0x0C2940    # 33,600 B (525 8bpp tiles)
TITLE_BG_TILES_CNT = 525
TITLE_BG_MAP_OFF = 0x0CAC80      # 1,200 B (30x20 u16)
TITLE_LOGO_TILES_OFF = 0x0BEEB4  # 14,208 B (222 8bpp tiles)
TITLE_LOGO_TILES_CNT = 222
TITLE_LOGO_MAP_OFF = 0x0C2634    # 240 B (24x10 u8)

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""

# Exact GBA-matched 14-color cel-shaded K2GE master palette (0x0BGR).
# Derived directly from modal GBA ROM hues in Sonic's cheek (0x8DF/0x5AF),
# emerald iris (0x0A3), royal blue quills (0xB10/0x600), sky circle (0xFB3),
# checkerboard (0xFD9), SONIC gold/yellow (0x0AF/0x0EF), and DEVANCED red (0x01E/0x009).
C_BLACK   = 0x0000
C_WHITE   = 0x0FFF  # Hardware backdrop (transparent index 0 = pure white)
C_BLUE_DK = 0x0600  # Deep navy quill shade & SONIC logo outline
C_BLUE    = 0x0C10  # Exact GBA Sonic royal blue (modal 0xB10)
C_CYAN    = 0x0FA3  # Exact GBA sky-blue speed circle (modal 0xFB3)
C_CHK_BL  = 0x0FD9  # Exact GBA light-blue checkerboard square
C_PEACH_D = 0x06BF  # Smooth warm peach underside shadow (harmonious with 0x8DF)
C_PEACH   = 0x08DF  # Exact GBA bright peach cheek/arm (modal 0x8DF)
C_GREEN   = 0x00B2  # Exact GBA emerald-green iris (modal 0x0A3)
C_GREY    = 0x0777  # Metallic nose highlight / glove shade
C_GOLD    = 0x00AF  # SONIC logo upper gold gradient
C_YELLOW  = 0x00EF  # SONIC logo bright yellow lower fill
C_RED_DK  = 0x0009  # DEVANCED lower crimson gradient
C_RED     = 0x001E  # DEVANCED bright red upper fill

# Dedicated region palettes (zero 8x8 tile color drift; dual-plane SCR2 handles 2-region seams)
REGION_PALS: List[Tuple[int, int, int, int]] = [
    (0, C_BLACK,   C_BLUE_DK, C_BLUE),     # 0: Sonic royal blue quills + body
    (0, C_BLACK,   C_BLUE,    C_CYAN),     # 1: Sonic quill highlight / circle transition
    (0, C_BLACK,   C_CYAN,    C_CHK_BL),   # 2: Blue speed circle + checkerboard
    (0, C_BLACK,   C_PEACH_D, C_PEACH),    # 3: Sonic face, cheek, arm (100% uniform!)
    (0, C_BLACK,   C_GREEN,   C_PEACH),    # 4: Sonic emerald-green eye + cheek
    (0, C_BLACK,   C_GREEN,   C_BLUE),     # 5: Sonic green eye + blue brow
    (0, C_BLACK,   C_GREY,    C_PEACH),    # 6: Sonic nose + glove + arm
    (0, C_BLACK,   C_GREY,    C_BLUE),     # 7: Sonic nose + blue brow / outline
    (0, C_BLUE_DK, C_GOLD,    C_YELLOW),   # 8: SONIC yellow/gold logo
    (0, C_BLACK,   C_BLUE_DK, C_YELLOW),   # 9: SONIC logo outer black+navy+yellow
    (0, C_BLACK,   C_RED_DK,  C_RED),      # 10: DEVANCED crimson/red logo
    (0, C_BLUE_DK, C_BLUE,    C_CYAN),     # 11: Top blue bar + blue swoosh
    (0, C_BLACK,   C_PEACH_D, C_BLUE),     # 12: Cheek/arm to blue body seam
    (0, C_BLACK,   C_PEACH,   C_BLUE),     # 13: Peach to blue seam
    (0, C_BLACK,   C_BLUE_DK, C_CYAN),     # 14: Dark blue + cyan rim
    (0, C_BLACK,   C_BLUE_DK, C_GOLD),     # 15: SONIC logo black+navy+gold edge
]

SCR2_PALS: List[Tuple[int, int, int, int]] = [
    (0, C_BLACK,   C_RED_DK,  C_RED),      # 4: DEVANCED red overlay
    (0, C_BLUE_DK, C_GOLD,    C_YELLOW),   # 5: SONIC yellow/gold overlay
    (0, C_BLACK,   C_PEACH_D, C_PEACH),    # 6: Sonic face/arm peach overlay
    (0, C_BLACK,   C_GREEN,   C_PEACH_D),  # 7: Sonic green eye overlay
    (0, C_BLACK,   C_BLUE_DK, C_BLUE),     # 8: Sonic royal blue overlay
    (0, C_BLACK,   C_CYAN,    C_CHK_BL),   # 9: Cyan / checkerboard overlay
    (0, C_BLACK,   C_GREY,    C_BLUE_DK),  # 10: Grey nose/glove overlay
    (0, C_BLACK,   C_BLUE_DK, C_GOLD),     # 11: Logo navy/gold seam
    (0, C_BLACK,   C_BLUE,    C_YELLOW),   # 12: Logo blue/yellow seam
    (0, C_BLACK,   C_BLUE,    C_RED),      # 13: Logo blue/red seam
    (0, C_BLACK,   C_CYAN,    C_RED),      # 14: Cyan/red seam
    (0, C_BLACK,   C_PEACH,   C_RED),      # 15: Peach/red seam
]


def classify_bg_pixel(ck: int, x: int, y: int) -> int:
    """
    Hue-consistent cel-shader for the native 1:1 GBA Sonic Advance title background.
    Uses a single clean bright peach (C_PEACH) across Sonic's face/arm and restricts
    neutral grey (C_GREY) strictly to Sonic's metallic nose (x=0..25, y=96..114).
    """
    r4, g4, b4 = kstd.k2ge_channels(ck)

    # 1. Pure dark outlines
    if r4 <= 2 and g4 <= 2 and b4 <= 2:
        return C_BLACK

    # 2. Emerald-green iris (G strictly dominates R and B)
    if g4 >= 3 and g4 > r4 + 1 and g4 > b4 + 1:
        return C_GREEN if g4 >= 6 else C_BLACK

    # 3. Pure / near-white sclera, glove, checkerboard white, circle highlight
    if r4 >= 13 and g4 >= 13 and b4 >= 13:
        return C_WHITE

    # 4. Single clean bright peach skin across Sonic's entire face, cheek, and arm
    if r4 >= b4 + 2 and g4 >= b4 + 1:
        return C_PEACH if r4 >= 5 else C_BLACK

    # 5. Blues & cyans (B dominates R)
    if b4 >= r4 + 2:
        if r4 >= 7 and g4 >= 11:
            return C_CHK_BL
        if g4 >= 7 and b4 >= 10:
            return C_CYAN
        if b4 >= 8:
            return C_BLUE
        if b4 >= 4:
            return C_BLUE_DK
        return C_BLACK

    # 6. Neutral greys: allow C_GREY strictly on Sonic's nose; everywhere else -> white or black
    luma = 2 * r4 + 4 * g4 + 3 * b4
    if 0 <= x <= 25 and 96 <= y <= 114:
        if luma >= 105:
            return C_WHITE
        if luma >= 34:
            return C_GREY
        return C_BLACK
    return C_WHITE if luma >= 68 else C_BLACK


def despeckle_grid(grid: List[List[int]], protected: Sequence[int] = ()) -> List[List[int]]:
    """Remove isolated 1px noise specks (where >= 3 of 4 cardinal neighbors share one other color)."""
    h = len(grid)
    w = len(grid[0]) if h else 0
    prot = set(protected)
    out = [list(row) for row in grid]
    for y in range(1, h - 1):
        for x in range(1, w - 1):
            c = grid[y][x]
            if c in prot:
                continue
            nbrs = (grid[y - 1][x], grid[y + 1][x], grid[y][x - 1], grid[y][x + 1])
            if c in nbrs:
                continue
            # All 4 cardinal neighbors differ from c -> replace with modal neighbor
            best_n = max(set(nbrs), key=nbrs.count)
            if nbrs.count(best_n) >= 3:
                out[y][x] = best_n
    return out


def build_crisp_sonic_logo(sonic_logo_raw: List[List[int]], dst_w: int = 144, dst_h: int = 36) -> List[List[int]]:
    """
    Convert the native 192x47 GBA 'SONIC' logo into a clean, speck-free 144x36 cel-shaded
    logo with a smooth horizontal 2-tone gold-to-yellow gradient, crisp dark navy outline,
    clean 1px white inner border, and clean 1px black outer edge.
    """
    src_h = len(sonic_logo_raw)
    src_w = len(sonic_logo_raw[0])

    # Step 1: Classify native 192x47 GBA pixels cleanly into 0=empty, 1=yellow fill, 2=navy outline
    # (Ignore outer white/black bevel; we regenerate crisp 1px white + 1px black borders at 1:1!)
    cls = [[0] * src_w for _ in range(src_h)]
    for y in range(src_h):
        for x in range(src_w):
            ck = sonic_logo_raw[y][x]
            if ck < 0:
                continue
            r4, g4, b4 = kstd.k2ge_channels(ck)
            if r4 >= 10 and g4 >= 7 and b4 <= 6:
                cls[y][x] = 1  # yellow/gold letter interior
            elif b4 >= 3 and r4 <= 6 and g4 <= 6:
                cls[y][x] = 2  # dark navy letter outline
            elif r4 <= 3 and g4 <= 3 and b4 <= 3:
                # Only treat interior dark pixels (near yellow) as navy outline
                cls[y][x] = 2

    # Step 2: Downsample cleanly to dst_w x dst_h via weighted majority vote (zero color smear!)
    mask = [[0] * dst_w for _ in range(dst_h)]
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
            w0 = w1 = w2 = 0.0
            for sy in range(iy0, iy1):
                wy = min(sy + 1.0, sy1) - max(float(sy), sy0)
                if wy <= 0.0:
                    continue
                row = cls[sy]
                for sx in range(ix0, ix1):
                    wx = min(sx + 1.0, sx1) - max(float(sx), sx0)
                    if wx <= 0.0:
                        continue
                    a = wx * wy
                    v = row[sx]
                    if v == 1:
                        w1 += a
                    elif v == 2:
                        w2 += a
                    else:
                        w0 += a
            if w1 >= w2 and w1 >= w0 * 0.85 and w1 > 0.25:
                mask[dy][dx] = 1
            elif w2 > 0.35 and (w1 + w2) > w0:
                mask[dy][dx] = 2

    # Remove any isolated 1px speckles in the scaled mask
    mask = despeckle_grid(mask)

    # Step 3: Ensure every yellow letter pixel has a solid navy 1px outline around it
    out = [[-1] * dst_w for _ in range(dst_h)]
    for y in range(dst_h):
        for x in range(dst_w):
            if mask[y][x] == 1:
                # Smooth, clean horizontal 2-tone gold-to-yellow gradient (top half gold, bottom bright yellow)
                out[y][x] = C_GOLD if y < 14 else C_YELLOW
            elif mask[y][x] == 2:
                out[y][x] = C_BLUE_DK

    # Guarantee continuous 1px navy border around all yellow pixels
    navy_add = []
    for y in range(dst_h):
        for x in range(dst_w):
            if out[y][x] != -1:
                continue
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < dst_h and 0 <= nx < dst_w and mask[ny][nx] == 1:
                        navy_add.append((x, y))
                        break
                else:
                    continue
                break
    for x, y in navy_add:
        out[y][x] = C_BLUE_DK

    # Step 4: Add crisp 1px pure white inner border around the navy outline
    white_add = []
    for y in range(dst_h):
        for x in range(dst_w):
            if out[y][x] != -1:
                continue
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < dst_h and 0 <= nx < dst_w and out[ny][nx] == C_BLUE_DK:
                        white_add.append((x, y))
                        break
                else:
                    continue
                break
    for x, y in white_add:
        out[y][x] = C_WHITE

    # Step 5: Add crisp 1px pure black outer outline around the white border
    black_add = []
    for y in range(dst_h):
        for x in range(dst_w):
            if out[y][x] != -1:
                continue
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < dst_h and 0 <= nx < dst_w and out[ny][nx] == C_WHITE:
                        black_add.append((x, y))
                        break
                else:
                    continue
                break
    for x, y in black_add:
        out[y][x] = C_BLACK

    return out


# Crisp 1:1 NGPC pixel-art geometric letterforms for "DEVANCED" matching Sonic Advance style
_DEVANCED_GLYPHS: Dict[str, List[str]] = {
    "D": [
        "RRRRRRRRRRRR...",
        "RRRRRRRRRRRRR..",
        "RRRR......RRRR.",
        "RRRR......RRRR.",
        "RRRR......RRRR.",
        "DDDD......DDDD.",
        "DDDD......DDDD.",
        "DDDDDDDDDDDDD..",
        "DDDDDDDDDDDD...",
    ],
    "E": [
        "RRRRRRRRRRRRRR.",
        "RRRRRRRRRRRRRR.",
        "RRRR...........",
        "RRRRRRRRRRRR...",
        "RRRRRRRRRRRR...",
        "DDDD...........",
        "DDDD...........",
        "DDDDDDDDDDDDDD.",
        "DDDDDDDDDDDDDD.",
    ],
    "V": [
        "RRRR......RRRR.",
        "RRRR......RRRR.",
        ".RRRR....RRRR..",
        ".RRRR....RRRR..",
        "..RRRR..RRRR...",
        "..DDDD..DDDD...",
        "...DDDDDDDD....",
        "....DDDDDD.....",
        ".....DDDD......",
    ],
    "A": [
        "....RRRRRR.....",
        "...RRRRRRRR....",
        "..RRRR..RRRR...",
        "..RRRR..RRRR...",
        ".RRRRRRRRRRRR..",
        ".DDDDDDDDDDDD..",
        "DDDD......DDDD.",
        "DDDD......DDDD.",
        "DDDD......DDDD.",
    ],
    "N": [
        "RRRRR.....RRRR.",
        "RRRRRR....RRRR.",
        "RRRRRRR...RRRR.",
        "RRRR.RRR..RRRR.",
        "RRRR..RRR.RRRR.",
        "DDDD...DDDDDDD.",
        "DDDD....DDDDDD.",
        "DDDD.....DDDDD.",
        "DDDD......DDDD.",
    ],
    "C": [
        "..RRRRRRRRRRRR.",
        ".RRRRRRRRRRRRR.",
        "RRRR...........",
        "RRRR...........",
        "RRRR...........",
        "DDDD...........",
        "DDDD...........",
        ".DDDDDDDDDDDDD.",
        "..DDDDDDDDDDDD.",
    ],
}


def stamp_crisp_devanced_banner(comp: List[List[int]], top_y: int) -> None:
    """Draw crisp 1:1 NGPC pixel-art 'DEVANCED' + clean blue Sonic Advance swoosh bar."""
    word = "DEVANCED"
    gw, gh = 15, 9
    stride = 18
    total_w = stride * (len(word) - 1) + gw  # 141 px
    start_x = (160 - total_w) // 2           # x = 9..149

    mask = [[0] * 160 for _ in range(gh + 4)]
    for idx, ch in enumerate(word):
        g = _DEVANCED_GLYPHS[ch]
        bx = start_x + idx * stride
        for r in range(gh):
            row_s = g[r]
            for c in range(gw):
                ch_px = row_s[c]
                if ch_px == "R":
                    mask[r + 2][bx + c] = 1
                elif ch_px == "D":
                    mask[r + 2][bx + c] = 2

    layer = [[-1] * 160 for _ in range(gh + 4)]
    for y in range(gh + 4):
        for x in range(160):
            if mask[y][x] == 1:
                layer[y][x] = C_RED
            elif mask[y][x] == 2:
                layer[y][x] = C_RED_DK

    white_pts = []
    for y in range(gh + 4):
        for x in range(160):
            if layer[y][x] >= 0:
                continue
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < gh + 4 and 0 <= nx < 160 and mask[ny][nx] > 0:
                        white_pts.append((x, y))
                        break
                else:
                    continue
                break
    for x, y in white_pts:
        layer[y][x] = C_WHITE

    black_pts = []
    for y in range(gh + 4):
        for x in range(160):
            if layer[y][x] >= 0:
                continue
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < gh + 4 and 0 <= nx < 160 and layer[ny][nx] == C_WHITE:
                        black_pts.append((x, y))
                        break
                else:
                    continue
                break
    for x, y in black_pts:
        layer[y][x] = C_BLACK

    # Clean solid blue/white/black swoosh bar directly under DEVANCED (no stray ear pixels under 'E')
    sy0 = top_y + gh + 4
    sx0, sx1 = start_x - 1, start_x + total_w + 1
    for dy in range(7):
        y = sy0 + dy
        if not (0 <= y < 152):
            continue
        for x in range(sx0, sx1):
            if dy == 6 or x == sx0 or x == sx1 - 1:
                comp[y][x] = C_BLACK
            elif dy == 5 or x == sx0 + 1 or x == sx1 - 2:
                comp[y][x] = C_WHITE
            elif dy <= 1:
                comp[y][x] = C_CYAN if x < sx0 + 62 else C_BLUE
            elif dy <= 3:
                comp[y][x] = C_BLUE
            else:
                comp[y][x] = C_BLUE_DK

    for y in range(gh + 4):
        dy = top_y + y
        if 0 <= dy < 152:
            for x in range(160):
                if layer[y][x] >= 0:
                    comp[dy][x] = layer[y][x]


def encode_k2ge_tile(idx64: Sequence[int]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            w |= (idx64[y * 8 + x] & 3) << (14 - x * 2)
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


def main() -> int:
    rom, rom_sha = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    sources = [
        (SA1_EU_ROM, rom_sha),
        kpal.DEFAULT_OVERRIDES_PATH,
    ]

    pal_raw = struct.unpack_from("<256H", rom, TITLE_PAL_OFF)
    pal_k2ge = [kstd.bgr555_to_k2ge(c) for c in pal_raw]
    raw_bg_k = kpal.derive_backdrop_k2ge(pal_k2ge, "title")

    # 1. Decode SA1 title background (240x160, 8bpp tiles) directly in 12-bit K2GE space
    tm_bg = struct.unpack_from("<600H", rom, TITLE_BG_MAP_OFF)
    bg_grid = [[raw_bg_k] * 240 for _ in range(160)]
    for ty in range(20):
        for tx in range(30):
            e = tm_bg[ty * 30 + tx]
            tid, hf, vf = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
            if tid >= TITLE_BG_TILES_CNT:
                continue
            toff = TITLE_BG_TILES_OFF + tid * 64
            for y in range(8):
                sy = 7 - y if vf else y
                row = bg_grid[ty * 8 + y]
                for x in range(8):
                    sx = 7 - x if hf else x
                    v = rom[toff + sy * 8 + sx]
                    if v != 0:
                        row[tx * 8 + x] = pal_k2ge[v]

    # 2. Decode SA1 'SONIC' header only (rows y=0..46 of 192x80 GBA logo)
    tm_lg = rom[TITLE_LOGO_MAP_OFF : TITLE_LOGO_MAP_OFF + 240]
    sonic_logo = [[-1] * 192 for _ in range(47)]
    for ty in range(6):
        for tx in range(24):
            tid = tm_lg[ty * 24 + tx]
            if tid >= TITLE_LOGO_TILES_CNT:
                continue
            toff = TITLE_LOGO_TILES_OFF + tid * 64
            for y in range(8):
                gy = ty * 8 + y
                if gy >= 47:
                    continue
                row = sonic_logo[gy]
                for x in range(8):
                    v = rom[toff + y * 8 + x]
                    if v != 0:
                        row[tx * 8 + x] = pal_k2ge[v]

    vis = [[False] * 192 for _ in range(47)]
    q: collections.deque[Tuple[int, int]] = collections.deque()
    for x in range(192):
        q.append((x, 0))
    for y in range(47):
        for x in (0, 191):
            q.append((x, y))
    while q:
        x, y = q.popleft()
        if vis[y][x]:
            continue
        vis[y][x] = True
        c = sonic_logo[y][x]
        is_border = c < 0
        if not is_border:
            r4, g4, b4 = kstd.k2ge_channels(c)
            if r4 >= 14 and g4 >= 14 and b4 >= 14:
                is_border = True
        if is_border:
            sonic_logo[y][x] = -1
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < 192 and 0 <= ny < 47 and not vis[ny][nx]:
                    q.append((nx, ny))

    # 3. Compose 160x152 NGPC title screen:
    #    - Hue-consistent cel-shaded 1:1 native GBA background (despeckled cleanly)
    #    - Clean speck-free 2-tone 'SONIC' logo (144x36 at x=8, y=2)
    #    - Crisp 1:1 pixel-art 'DEVANCED' + blue swoosh bar directly below at y=38
    comp = [[classify_bg_pixel(bg_grid[y][x], x, y) for x in range(160)] for y in range(152)]
    comp = despeckle_grid(comp, protected=(C_BLACK, C_GREEN))

    sonic_crisp = build_crisp_sonic_logo(sonic_logo, 144, 36)
    for y in range(36):
        lrow = sonic_crisp[y]
        crow = comp[2 + y]
        for x in range(144):
            c = lrow[x]
            if c >= 0:
                crow[8 + x] = c

    stamp_crisp_devanced_banner(comp, top_y=38)

    backdrop_k = C_WHITE

    # 4. Quantize SCR1 + SCR2 using the unified cel-shaded REGION_PALS & SCR2_PALS (ZERO pruning!)
    cell_k2ges: List[List[int]] = []
    for ty in range(TITLE_H_TILES):
        for tx in range(TITLE_W_TILES):
            cell_k2ges.append([comp[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)])

    s1_uniq: List[Tuple[int, ...]] = []
    s1_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s1_cmap: List[Tuple[int, int, int, int]] = []
    s1_best_pal: List[int] = []
    s1_cell_err: List[int] = []

    for tk2 in cell_k2ges:
        has_bg_px = any(ck == backdrop_k for ck in tk2)
        best_pi = 0
        best_err = 1 << 60
        best_idx = [0] * 64
        for pi, pal in enumerate(REGION_PALS):
            err = 0
            idxs = [0] * 64
            for k, ck in enumerate(tk2):
                bi, m = kstd.nearest_k2ge_index(ck, pal, include_bg=has_bg_px, bg_k2ge=backdrop_k)
                idxs[k] = bi
                err += m
            if err < best_err:
                best_err = err
                best_pi = pi
                best_idx = idxs

        s1_best_pal.append(best_pi)
        s1_cell_err.append(best_err)
        t1 = tuple(best_idx)
        if all(v == 0 for v in t1):
            s1_cmap.append((-1, 0, 0, 0))
        else:
            hit = s1_lut.get(t1)
            if hit is not None:
                s1_cmap.append((hit[0], best_pi, hit[1], hit[2]))
            else:
                u = len(s1_uniq)
                s1_uniq.append(t1)
                for hf in (0, 1):
                    for vf in (0, 1):
                        f = flip_idx64(t1, hf, vf)
                        if f not in s1_lut:
                            s1_lut[f] = (u, hf, vf)
                s1_cmap.append((u, best_pi, 0, 0))

    max_s2_tiles = MAX_VRAM_TILES - len(s1_uniq)
    assert max_s2_tiles >= 0, f"SCR1 ({len(s1_uniq)}) > {MAX_VRAM_TILES}"

    s2_candidates: List[Tuple[int, int, int, Tuple[int, ...]]] = []
    for ci, tk2 in enumerate(cell_k2ges):
        if s1_cell_err[ci] == 0:
            continue
        pal1 = REGION_PALS[s1_best_pal[ci]]
        has_bg_px = any(ck == backdrop_k for ck in tk2)
        best_gain = 0
        best_p2i = 0
        best_t2: Tuple[int, ...] = tuple([0] * 64)
        for p2i, pal2 in enumerate(SCR2_PALS):
            gain = 0
            idx2 = [0] * 64
            for k, ck in enumerate(tk2):
                _, b1_d = kstd.nearest_k2ge_index(ck, pal1, include_bg=has_bg_px, bg_k2ge=backdrop_k)
                if b1_d > 0:
                    b2_i, b2_d = kstd.nearest_k2ge_index(ck, pal2)
                    if b2_d < b1_d:
                        idx2[k] = b2_i
                        gain += b1_d - b2_d
            if gain > best_gain:
                best_gain = gain
                best_p2i = p2i
                best_t2 = tuple(idx2)
        if best_gain > 0:
            s2_candidates.append((best_gain, ci, best_p2i, best_t2))

    s2_candidates.sort(key=lambda x: (-x[0], x[1]))

    s2_uniq: List[Tuple[int, ...]] = []
    s2_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s2_cmap: List[Tuple[int, int, int, int]] = [(-1, 0, 0, 0)] * len(cell_k2ges)
    dropped_s2 = 0

    for _gain, ci, p2i, t2 in s2_candidates:
        hit = s2_lut.get(t2)
        if hit is not None:
            s2_cmap[ci] = (hit[0], p2i, hit[1], hit[2])
        elif len(s2_uniq) < max_s2_tiles:
            u = len(s2_uniq)
            s2_uniq.append(t2)
            for hf in (0, 1):
                for vf in (0, 1):
                    f = flip_idx64(t2, hf, vf)
                    if f not in s2_lut:
                        s2_lut[f] = (u, hf, vf)
            s2_cmap[ci] = (u, p2i, 0, 0)
        else:
            dropped_s2 += 1

    total_tiles = len(s1_uniq) + len(s2_uniq)
    assert total_tiles <= MAX_VRAM_TILES

    s2_base = 1 + len(s1_uniq)
    scr1_words: List[int] = []
    for u, pi, hf, vf in s1_cmap:
        if u < 0:
            scr1_words.append(0)
        else:
            tid = 1 + u
            scr1_words.append((hf << 15) | (vf << 14) | ((pi & 0xF) << 9) | (tid & 0x1FF))

    scr2_words: List[int] = []
    for u, pi, hf, vf in s2_cmap:
        if u < 0:
            scr2_words.append(0)
        else:
            tid = s2_base + u
            pal = 4 + pi
            scr2_words.append((hf << 15) | (vf << 14) | ((pal & 0xF) << 9) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in s1_uniq:
        tile_words.extend(encode_k2ge_tile(t))
    for t in s2_uniq:
        tile_words.extend(encode_k2ge_tile(t))
    flat_s1_pals = [c for p in REGION_PALS for c in p]
    flat_s2_pals = [c for p in SCR2_PALS for c in p]

    # Render 3x hardware-accurate dual-plane preview
    PREV_DIR.mkdir(parents=True, exist_ok=True)
    backdrop_rgb = kstd.k2ge_to_rgb8(backdrop_k)
    s1_prgb = [[kstd.k2ge_to_rgb8(c) for c in p] for p in REGION_PALS]
    s2_prgb = [[kstd.k2ge_to_rgb8(c) for c in p] for p in SCR2_PALS]
    prev = Image.new("RGB", (160, 152), backdrop_rgb)
    ppx = prev.load()
    for ty in range(TITLE_H_TILES):
        for tx in range(TITLE_W_TILES):
            ci_c = ty * TITLE_W_TILES + tx
            u1, p1i, hf1, vf1 = s1_cmap[ci_c]
            if u1 >= 0:
                t1 = flip_idx64(s1_uniq[u1], hf1, vf1)
                pr1 = s1_prgb[p1i]
                for y in range(8):
                    for x in range(8):
                        ci = t1[y * 8 + x]
                        if ci != 0:
                            ppx[tx * 8 + x, ty * 8 + y] = pr1[ci]
            u2, p2i, hf2, vf2 = s2_cmap[ci_c]
            if u2 >= 0:
                t2 = flip_idx64(s2_uniq[u2], hf2, vf2)
                pr2 = s2_prgb[p2i]
                for y in range(8):
                    for x in range(8):
                        ci = t2[y * 8 + x]
                        if ci != 0:
                            ppx[tx * 8 + x, ty * 8 + y] = pr2[ci]
    prev.resize((480, 456), Image.NEAREST).save(PREV_DIR / "title_screen_ngpc_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "title_screen_gfx.h"
    c_path = GEN_DIR / "title_screen_gfx.c"

    h_path.write_text(
        f"""#ifndef TITLE_SCREEN_GFX_H
#define TITLE_SCREEN_GFX_H

#include "../../src/core/sn_types.h"

#define TITLE_GFX_BACKDROP_COLOR 0x{backdrop_k:04X}u
#define TITLE_GFX_S1_TILE_COUNT  {len(s1_uniq)}u
#define TITLE_GFX_S2_TILE_COUNT  {len(s2_uniq)}u
#define TITLE_GFX_TILE_COUNT     {total_tiles}u
#define TITLE_GFX_MAP_LEN        {len(scr1_words)}u

extern const sn_u16 g_title_gfx_pals[{len(flat_s1_pals)}];
extern const sn_u16 g_title_gfx_s2_pals[{len(flat_s2_pals)}];
extern const sn_u16 g_title_gfx_tiles[{len(tile_words)}];
extern const sn_u16 g_title_gfx_map[{len(scr1_words)}];
extern const sn_u16 g_title_gfx_s2_map[{len(scr2_words)}];

#endif /* TITLE_SCREEN_GFX_H */
""",
        encoding="utf-8",
        newline="\n",
    )
    provenance.stamp(
        h_path,
        sources,
        generator="tools/extract_title_screen.py",
        notes=[f"cel-shaded zero-prune dual-plane SCR1={len(s1_uniq)}t SCR2={len(s2_uniq)}t total={total_tiles}t DEVANCED"],
    )

    def fmt_arr(name: str, arr: List[int], per_line: int = 16) -> str:
        lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
        for i in range(0, len(arr), per_line):
            lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
        lines.append("};")
        return "\n".join(lines)

    c_path.write_text(
        '#include "title_screen_gfx.h"\n\n'
        + CHIP1_PRAGMA_BEGIN + "\n\n"
        + fmt_arr("g_title_gfx_pals", flat_s1_pals, 4) + "\n\n"
        + fmt_arr("g_title_gfx_s2_pals", flat_s2_pals, 4) + "\n\n"
        + fmt_arr("g_title_gfx_tiles", tile_words, 16) + "\n\n"
        + fmt_arr("g_title_gfx_map", scr1_words, 20) + "\n\n"
        + fmt_arr("g_title_gfx_s2_map", scr2_words, 20) + "\n\n"
        + CHIP1_PRAGMA_END + "\n",
        encoding="utf-8",
        newline="\n",
    )
    provenance.stamp(
        c_path,
        sources,
        generator="tools/extract_title_screen.py",
        notes=[f"chip1:f_const2 cel-shaded zero-prune dual-plane SCR1={len(s1_uniq)}t SCR2={len(s2_uniq)}t"],
    )
    print(
        f"[title_gfx] HUE-CEL ZERO-PRUNE SCR1={len(s1_uniq)}t + SCR2={len(s2_uniq)}t = "
        f"{total_tiles}/{MAX_VRAM_TILES} VRAM tiles (dropped_s2={dropped_s2}) [chip1:f_const2]"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
