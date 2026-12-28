# Sonic Devanced

Sonic Devanced is a Neo Geo Pocket Color (NGPC) backport of Sonic Advance presented in SonicN's 160x120 LetterBox framing. All 7 zones (Zones 1 through 7 plus The Moon Zone), all 4 playable characters (Sonic, Tails, Knuckles, and Amy), Time Attack, Normal and True Endings, and T6W28 PSG audio are implemented and verified against the GBA Sonic Advance oracle at 60 fps.

*AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.*

## Sources

No copyrighted game files are included in this repository. All game data is sourced locally from hashed reference copies:

- **Sonic Advance (Europe, GBA):** Primary simulation and content reference. Only English text is extracted.
- **SonicN (Nokia N-Gage v1.0.14):** LetterBox framing (160x120) and art reference.
- **Sonic The Hedgehog: Pocket Adventure (NGPC):** Base ROM used for BPS patch distribution.

Intentional differences and hardware presentation reductions are tracked in [docs/divergences.md](docs/divergences.md).

## Project Layout

- `src/` - C and assembly sources (`src/core/` simulation, `src/ngpc/` hardware drivers, `src/audio/` sound driver)
- `manifests/` - SHA-256 manifests for canonical local reference files
- `tools/` - Build, manifest, budget, and verification scripts (local NgpCraft toolchain lives in `tools/ngpcraft/`, gitignored)
- `tests/` - Host regression suite (`tests/harness/`) and quarantined scratch probes (`tests/scratch/`)
- `reference/` - Local-only reference ROMs, dumps, and captures (gitignored)
- `docs/` - Public divergence register, verification status, and technical reference
- `build/` - Compiled `.ngc` ROMs and intermediates (gitignored)

## Building from Source

Sonic Devanced uses the open-source MIT-licensed [NgpCraft Toolchain](https://github.com/Tixul/NgpCraft_Toolchain). No proprietary Toshiba `cc900` binaries are required.

### Prerequisites

- Python 3.11+ (`python` on `PATH`)
- Git

### Setup and Build (Windows PowerShell or cmd)

Install or update the local toolchain:

```powershell
.\tools\setup_toolchain.cmd
```

Build the Release ROM (`build\sonic_devanced.ngc`):

```powershell
.\tools\build.cmd
```

Optional flags:

```powershell
.\tools\build.cmd -Debug
.\tools\build.cmd -DebugInfo
.\tools\build.cmd -Size 2M
.\tools\build.cmd -Clean
```

`-Debug` builds `build\sonic_devanced_debug.ngc` with zone select, debug boss select, the frame-timing HUD, the pause timing toggle, and the startup splash enabled. Release builds omit those debug tools.

## Technical Details

See [docs/internals.md](docs/internals.md) for reverse-engineering notes, [docs/divergences.md](docs/divergences.md) for the Divergence Register, and [docs/REIMPL_STATUS.md](docs/REIMPL_STATUS.md) for live oracle verification status.

---

Created by [ONLYUSEmeFEET](https://github.com/ONLYUSEmeFEET) with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.
