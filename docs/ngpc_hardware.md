# Neo Geo Pocket Color Hardware Reference

This document tracks the core NGPC hardware limits relevant to backporting
SonicN LetterBox mode.

## Target Hardware (Neo Geo Pocket Color)

- **Main CPU:** Toshiba TLCS-900/H (16/32-bit, 6.144 MHz)
- **Sound CPU:** Zilog Z80 (3.072 MHz) driving a T6W28 dual-PSG (3 square + 1 noise) plus two 8-bit DACs
- **Graphics (K2GE):**
  - Native visible resolution: `160x152` pixels (`20x19` tiles at 8x8)
  - Hardware clipping window: `HW_WIN_X` (`0x8002`), `HW_WIN_Y` (`0x8003`), `HW_WIN_W` (`0x8004`), `HW_WIN_H` (`0x8005`) with solid outside-of-window border color (`HW_PAL_WIN` at `0x83F0`, selected via `HW_LCD_CTL` at `0x8012`)
  - Tile RAM: 512 tiles (`0xA000`-`0xBFFF`), 8x8 pixels, 2 bpp (3 colors + transparent)
  - Scroll planes: 2 independent `32x32` tilemaps (`0x9000` and `0x9800`)
  - Sprites: 64 hardware sprites (`8x8` each, chainable), with per-sprite palette selection
  - Palettes: 16 palettes per layer (Scroll 1, Scroll 2, Sprites), 3 colors + transparent per palette, 12-bit RGB (`0x0BGR`, 4096 colors)
- **Memory:**
  - Main RAM: 12 KB (`0x004000`-`0x006BFF`)
  - Z80 shared RAM: 4 KB (`0x007000`-`0x007FFF`)
  - Cartridge ROM: up to 2 MiB at `0x200000` (plus optional second 2 MiB chip at `0x800000` for 4 MiB / 32 Mbit carts)

## Viewport Notes (SonicN LetterBox vs. NGPC)

- **GBA Sonic Advance native viewport:** `240x160` (3:2 aspect ratio).
- **N-Gage SonicN LetterBox Mode (verified from retail v1.0.14 `0x1000326C`):**
  Exact 3/4 (75%) scale of `240x160` (`4->3` pixels in X and Y with RGB444
  fast-blend), yielding `180x120` (clipped to `176x120` on the N-Gage LCD),
  centered at `Y = 44` with 44-pixel black borders top and bottom.
- **NGPC hardware window fit:** K2GE clips letterbox borders in hardware using
  `HW_WIN_*` (`0x8002`-`0x8005`) and `HW_PAL_WIN` (`0x83F0`) with zero tile or
  sprite cost. Two primary fits are available inside `160x152`:
  - `160x120` (`Y = 16`, 16 px top/bottom bars) matching SonicN's exact 3/4 scale.
  - `160x106` (`Y = 23`, 23 px top/bottom bars) matching GBA's exact 3:2 aspect ratio.
