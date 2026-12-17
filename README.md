# Sonic Devanced

Backporting SonicN LetterBox mode to the Neo Geo Pocket Color (NGPC).

*AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.*

## Project Layout

- `src/` - TLCS-900/H C and assembly sources (`src/hw/` holds NGPC register definitions)
- `assets/` - Tiles, sprites, palettes, and audio assets (`tiles/`, `sprites/`, `audio/`)
- `tools/` - Build and setup scripts (local NgpCraft toolchain lives in `tools/ngpcraft/`, gitignored)
- `reference/` - Local-only reference ROMs, dumps, and captures (gitignored)
- `docs/` - Hardware notes and technical design docs
- `build/` - Compiled `.ngc` ROMs and intermediates (gitignored)

## Toolchain

Sonic Devanced uses the open-source MIT-licensed [NgpCraft Toolchain](https://github.com/Tixul/NgpCraft_Toolchain) (TLCS-900/H C compiler, assembler, linker, and free C library). No proprietary Toshiba `cc900` binaries are required.

### Prerequisites

- Python 3.11+ (`python` on `PATH`)
- Git

### Setup and Build (Windows PowerShell or cmd)

Install or update the local toolchain:

```powershell
.\tools\setup_toolchain.cmd
```

Build the ROM (`build\sonic_devanced.ngc`):

```powershell
.\tools\build.cmd
```

Optional flags:

```powershell
.\tools\build.cmd -DebugInfo
.\tools\build.cmd -Size 2M
.\tools\build.cmd -Clean
```

---

Created by [ONLYUSEmeFEET](https://github.com/ONLYUSEmeFEET) with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.
