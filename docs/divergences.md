# Sonic Devanced Divergence Register

This document is the public record of every intentional difference between Sonic Devanced on Neo Geo Pocket Color (NGPC) and the primary simulation oracle, unmodified GBA **Sonic Advance (Europe) (En,Ja,Fr,De,Es)** (`ASOP`, SHA-1 `eb00f101af23d728075ac2117e27ecd8a4b4c3e9`).

## Tiers

- **Tier A:** GBA Sonic Advance (Europe `ASOP`) retail oracle. Simulation matches frame for frame.
- **Tier B:** `sa2-main` decompilation specification.
- **Tier C:** Original design (opt-in or explicitly approved for NGPC).

## Split Rule

Simulation stays tied to the GBA SA1 oracle. Presentation may be lightened to fit NGPC hardware limits (screen size, tile budget, 3-color palettes, and T6W28 PSG audio), and every reduction is logged in this register.

## Register

| ID | Feature | Tier | Sim source | Presentation reductions | Status | Verified by |
|---|---|---|---|---|---|---|
| DV-001 | Special stages replaced by act-end ring check: >= 50 rings at the goal post, non-boss acts only, max one emerald per act, awarded in sequence. SA1 special-stage entry objects removed from layouts | C | Original design | n/a | Planned | Unit test plus device trace |
| DV-002 | Display: 160x120 LetterBox window derived from virtual 240x160 camera | C | GBA camera (Tier A) | View cropped to 160x120 | Implemented | Trace diff (camera) |
| DV-003 | Menus: SonicN flow, NGPC-drawn | B/C | SonicN flow | Lightened layout and font | Planned | Flow test |
| DV-004 | Tiny Chao Garden via `tcg_ngpc` module | A (TCG GBA) | `tcg_ngpc` | Owned by `tcg_ngpc` | Deferred P5 | `tcg_ngpc` gates |
| DV-005 | Character Select: Tails/Knuckles/Amy locked | C | n/a | Locked slots | Planned | Flow test |
| DV-006 | Audio: T6W28 arrangements of SA1 songs and SFX (`tools/extract_sa1_audio.py`, `tools/sa1_bgm_mix.json`) | A data / C mix | Hashed SA1 Europe m4a (`0x6DD790`) | 3 squares + noise; 2 `"authored": true` mix layers (Tone 1 chord arpeggio, Tone 2 kick thump); 14/18 SFX direct m4a sequence, 4/18 PCM SFX (`SE_RING` 102, `SE_SPIN_ATTACK` 109, `SE_RINGS_LOST` 118, `SE_GOAL` 135) converted via DFT spectral-to-PSG; 0 hand-written SFX | Implemented | `provenance.py --audit` plus `sa1_bgm_mix.json` |
| DV-007 | Palettes: K2GE 3-color + transparent conversion (`tools/k2ge_palette_from_gba.py`, `assets/palette_overrides.json`) | A data / C overrides | Hashed GBA/SonicN BGR555 palettes | 16 SCR1 + 16 SPR palettes derived algorithmically; 5 logged overrides in `assets/palette_overrides.json` (`shared` SPR slot 3 HUD font, `sbz` backdrop `0x0221`, `cpz` backdrop `0x0302`, `imz` SCR1 slot 13 pine+snow, `title` backdrop `0x0400`) | Implemented | Converter output hashes plus `provenance.py --audit` |
| DV-008+ | One row per cutscene and set piece, added when built | A sim | GBA trace | Frame and layer counts logged | Future | Trace diff |
| DV-009 | English-only text extracted from the multi-language Europe ROM | C | n/a | 4 languages omitted | Planned | Extractor manifest |
| DV-010 | K2GE VRAM tile pruning, BG period tiling, title scaling, and shield alpha-fill conversion | A art / C reduction | Hashed SA1 Europe ROM + SonicN OAM | SCR2 parallax pruned to <= 64 tiles/zone (`z1`: 184 to 64, `z2`: 80 to 64, `z3`: 71 to 64, `z4`: 16-col period and 191 to 64); IMZ1 FG dense-window same-palette merge (75 tiles to 253/255 slots); retail shields (`aid` 750/751) scaled 48x48 to 24x24 with GBA 50% alpha interior fill keyed to K2GE transparency; title art scaled 240x160 to 160x152 (305/380 tiles) | Implemented | Extractor assertions plus `provenance.py --audit` |

## Phase 5 Presentation Reduction Details

### DV-006 Audio Notes
- **Primary source:** SA1 Europe GBA ROM (`gSongTable` at `0x6DD790`), verified via `manifests/canonical_sa1_europe.sha256`.
- **Authored arrangement layers** (flagged `"authored": true` in `tools/sa1_bgm_mix.json`):
  1. `harmony_chord_arpeggio`: arpeggiates simultaneous ROM harmony notes on Tone 1 using `OP_ARP`.
  2. `bass_kick_thump_injection`: inserts a 2-frame low square thump (MIDI 46 to 43) on Tone 2 during ROM kick hits when the bass line is resting.
- **SFX conversions (18/18 from SA1 Europe ROM, 0 hand-authored):**
  - 14 direct m4a sequence extractions (`m4a_seq`): Jump (116), Attack/Insta-Shield (113), Spindash Release (110), Spring (170), Booster (172), Pop/Explosion (144), Checkpoint (169), Emerald (45), 1-UP (307), Boss Hit (143), Boss Slam (145), Boss Explode (146), Menu Move (108), Menu Select (106).
  - 4 DirectSound PCM-to-PSG conversions (`m4a_pcm_to_psg`): Ring (102), Spindash Rev (109), Hurt/Rings Lost (118), Goal Clear (135). Dominant pitch segments are derived algorithmically from the ROM WaveData PCM samples to fit NGPC's 512 B resident Z80 SFX bank (332/512 B used).

### DV-007 Palette Overrides (`assets/palette_overrides.json`)
- `shared` SPR slot 3: NGPC-native HUD digits, icons, and pause overlay text (not a GBA OAM sprite).
- `sbz` backdrop slot 0 (`0x0221`): GBA SBZ `palette[0]` is hidden behind GBA BG3; dark charcoal-teal matches the industrial interior cavity.
- `cpz` backdrop slot 0 (`0x0302`): GBA CPZ `palette[0]` is hidden behind GBA BG3; deep midnight-indigo matches the casino night sky.
- `imz` SCR1 slot 13 (`0x0000, 0x0271, 0x0E96, 0x0FFF`): mixed pine-needle plus snow 8x8 cells require both dark evergreen and white in one K2GE slot.
- `title` backdrop slot 0 (`0x0400`): deep royal blue fill matching the outer title sky border.
