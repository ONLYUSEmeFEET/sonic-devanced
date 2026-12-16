# Sonic Devanced Technical Architecture

## 1. Ground-Truth Findings from Retail SonicN v1.0.14

Disassembly of `reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app`
(`build/sonicn_retail_v1.0.14.elf`) establishes the exact runtime behavior of
SonicN on Nokia N-Gage:

- **Engine Core:** Dimps/Sega ported the GBA *Sonic Advance* C codebase
  (retail binary embeds the GBA ROM header string `SONICADVANCEASOE8P`) onto a
  software virtual GBA PPU (`0x10004544`) running on Symbian OS 6.1 / S60 1.2.
- **Color Depth:** SonicN renders in **12-bit RGB444** (`TDisplayMode::EColor4K`,
  4096 colors). This matches the Neo Geo Pocket Color K2GE's 12-bit color space
  1-for-1 (differing only in channel order: `0x0RGB` on N-Gage vs. `0x0BGR` on
  NGPC).
- **Display Modes (`0x10003248` jump table):**
  - **Mode 0 (LetterBox, `0x1000326C`):** Exact **3/4 (75%) scale** of the
    internal `240x160` virtual GBA framebuffer (`4->3` pixels in both X and Y
    using RGB444 fast-blend `((a >> 1) & 0x777) + ((b >> 1) & 0x777)`),
    producing `180x120` (clipped to `176x120` by the N-Gage LCD), centered at
    `Y = 44` (`dst + 0x5800` at 512-byte stride) with 44-pixel black borders top
    and bottom.
  - **Mode 1 (`0x10003B54`):** 1:1 unscaled centered crop (`176x160` at
    `Y = 24`, skipping 32 pixels left and right).
  - **Mode 2 (`0x10003CC4`):** 3/4 horizontal scale, 1:1 vertical height
    (`176x160` at `Y = 24`).
  - **Mode 3 (`0x10003F44`):** 1:1 top-left blit (`176xH` at `Y = 0`) for native
    N-Gage menus and splash screens.
- **Asset Layout:**
  - `action_char4.bin` (`3,744,032` bytes): GBA 4bpp 8x8 sprite and BG tiles.
  - `action_char8.bin` (`110,208` bytes): GBA 8bpp 8x8 tiles.
  - `etcdata.bin` (`1,953,488` bytes): BGR555 16-color palettes, tilemaps,
    chunks, collision tables, and object data.
  - `snd000.bin`-`snd007.bin`, `snd099.bin`: `KCMA` audio banks (PCM stream
    banks for N-Gage; upstream GBA song sequences live in `sa2-main.zip`).

## 2. NGPC Target Architecture Mapping

### Viewport & Hardware LetterBox
The NGPC K2GE provides hardware viewport clipping (`HW_WIN_X/Y/W/H` at
`0x8002`-`0x8005`) with a solid outside-of-window border color (`HW_PAL_WIN` at
`0x83F0`), so letterbox black bars cost zero tiles and zero sprites:

- **3/4 SonicN-Scale LetterBox (`160x120`, `Y = 16`):** Matches SonicN
  LetterBox's exact 75% sprite/tile proportions (`120` pixels tall, 16 px black
  bars top and bottom, only 16 px narrower horizontally than N-Gage's 176 px).
- **2/3 Full-FOV LetterBox (`160x106`, `Y = 23`):** Preserves the exact 3:2
  aspect ratio and full 240-pixel horizontal field of view of GBA *Sonic
  Advance* at 66.7% scale (23 px black bars top and bottom).

### Graphics Pipeline (K2GE Constraints)
| Subsystem | GBA / SonicN | NGPC Target (`Sonic Devanced`) |
|---|---|---|
| Color depth | 15-bit BGR555 -> 12-bit RGB444 | Native 12-bit BGR444 (4096 colors) |
| Tile depth | 4bpp (15 colors + transparent) | 2bpp (3 colors + transparent), 16 palettes/plane |
| Tile VRAM | 96 KB (~3072 4bpp tiles) | 8 KB (512 2bpp tiles), dynamic VBlank tile streaming |
| Scroll planes | Up to 4 BG layers | 2 hardware planes (`SCR1` FG + `SCR2` parallax BG) + MicroDMA HBlank raster scroll bands |
| Sprites | 128 OAM (up to 64x64) | 64 hardware 8x8 chainable sprites; dual-layer stacked character sprites for 6 colors + transparency (same technique as Dimps's *Sonic Pocket Adventure*) |
| Audio | GBA DirectSound / N-Gage PCM | Z80 + T6W28 PSG (3 square + 1 noise + 2x 8-bit DAC) via `NgpCraft_base_template` custom sound driver |
| ROM budget | 8 MB GBA / ~9 MB N-Gage | 2 MiB (`0x200000`) standard, expandable to 4 MiB / 32 Mbit (`0x800000` `rom2` data bank) |

## 3. Oracle-First Engineering Strategy (P0-P3)

Sonic Devanced follows the Oracle-First Recompilation Standard (no hand-invented
gameplay approximations, no hand-typed tables, no premature clean-room clones):

1. **P0 Foundation:** Git baseline, pinned NGPC toolchain (`tools/build.cmd`),
   canonical retail SHA-256 manifest (`manifests/canonical_sonicn_v1.0.14.sha256`
   + `tools/retail_manifest.py`), retail E32 lifter (`tools/e32_inspect_lift.py`),
   and automated retail binary atlas (`docs/internals.md`).
2. **P1 Ground-Truth Oracle Host (`sonicnhost.exe`):** Zero-dependency
   deterministic 32-bit ARMv4 host executing **100% unmodified retail
   `sonicn.app` (v1.0.14)** over minimal Symbian OS 6.1 / S60 1.2 shims, with
   deterministic `.snrec` record/replay (`sim_hash`, `fb_hash`, frame/VRAM/OAM
   dumps) cross-checked against EKA2L1.
3. **P2 Per-Call A/B-Verified C Core & Exact Asset Pipeline:** Lift SonicN
   simulation modules (physics, slope/heightmap collision, camera, rings,
   springs, badniks, HUD state) into portable fixed-point C under `src/core/`,
   A/B-verified per call against unmodified ARMv4 execution in `sonicnhost.exe`
   (0 divergence). Extract all tiles, palettes, chunks, heightmaps, object
   layouts, and audio data strictly by hash-checked scripts (`tools/extract_*.py`)
   into NGPC 2bpp K2GE assets.
4. **P3 Native NGPC ROM (`build/sonic_devanced.ngc`, `160x120` `Y = 16`):**
   Compile the P2 A/B-verified C core + script-extracted 2bpp K2GE assets
   natively for TLCS-900/H using NgpCraft (`NgpCraft_base_template` drivers:
   VBlank VRAM queue, dual-plane scroll, MicroDMA parallax, 6-color stacked
   sprites, `HW_WIN_Y = 16 / HW_WIN_H = 120` hardware LetterBox, Z80 T6W28 PSG
   sound driver), starting with **Neo Green Hill Zone Act 1** as Milestone 1.

## 4. Locked Target Decisions

- **NGPC LetterBox Viewport:** `160x120` centered at `Y = 16` (16 px hardware
  black bars top and bottom via `HW_WIN_*`), matching SonicN LetterBox's exact
  3/4 (75%) scale.
- **First Playable NGPC Vertical Slice (Milestone 1):** Neo Green Hill Zone
  Act 1, built exclusively from P1/P2 oracle-verified simulation and
  script-extracted retail assets.
