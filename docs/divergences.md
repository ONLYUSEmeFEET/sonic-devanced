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
| DV-001 | Special stages replaced by act-end ring check: `rings >= SN_EMERALD_RING_REQ` (`50u` in `src/core/sn_player.h`) at the goal post, non-boss acts only, max one emerald per act (`act_emeralds_mask` in SNDV v3), awarded sequentially in bits 0..6. SA1 `IA__SPECIAL_SPRING` (ID 102) removed from NGPC layouts | C | Original design | 5 special-stage springs removed in Z1-Z4 (logged in manifests and provenance headers) | Implemented | `test_emerald_ring_check.c`, `provenance.py --audit`, trace/device gates |
| DV-002 | Display: 160x120 LetterBox window derived from virtual 240x160 camera | C | GBA camera (Tier A) | View cropped to 160x120; live HUD omits Score to preserve the 64-sprite budget during Boss 1/4, exposing `SCORE` in the SCR2 Pause Menu (0 OAM sprites) | Implemented | Trace diff (camera) |
| DV-003 | Menus: SonicN flow order (Title -> Main Menu -> Character Select -> Zone/Act, plus Options and saved-progress `CONTINUE`), NGPC-native SCR2 drawing (`src/ngpc/sn_menu_flow.c`, `src/ngpc/ui_overlay.c`); debug selectors gated behind `#if SN_DEBUG_BUILD` | B/C | SonicN flow | Lightened SCR2 panel layout and 8x8 tile font; Pause Menu exposes `SCORE` and `BGM ON/OFF` | Implemented | `test_menu_flow.c` |
| DV-004 | Tiny Chao Garden via `tcg_ngpc` module | A (TCG GBA) | `tcg_ngpc` | Owned by `tcg_ngpc` | Deferred P5 | `tcg_ngpc` gates |
| DV-005 | Character Select: Sonic selectable; Tails, Knuckles, and Amy shown locked and rejected on confirm (`sn_menu_char_is_unlocked`) | C | n/a | Locked character slots with reject feedback | Implemented | `test_menu_flow.c` |
| DV-006 | Audio: T6W28 arrangements of SA1 songs and SFX (`tools/extract_sa1_audio.py`, `tools/sa1_bgm_mix.json`) | A data / C mix | Hashed SA1 Europe m4a (`0x6DD790`) | 3 squares + noise; 2 `"authored": true` mix layers (Tone 1 chord arpeggio, Tone 2 kick thump); 14/18 SFX direct m4a sequence, 4/18 PCM SFX (`SE_RING` 102, `SE_SPIN_ATTACK` 109, `SE_RINGS_LOST` 118, `SE_GOAL` 135) converted via DFT spectral-to-PSG; 0 hand-written SFX | Implemented | `provenance.py --audit` plus `sa1_bgm_mix.json` |
| DV-007 | Palettes: K2GE 3-color + transparent conversion (`tools/k2ge_palette_from_gba.py`, `assets/palette_overrides.json`) | A data / C overrides | Hashed GBA/SonicN BGR555 palettes | 16 SCR1 + 16 SPR palettes derived algorithmically per zone (`g_nghz1_spr_pals`, `g_sbz_spr_pals`, `g_cpz_spr_pals`, `g_imz_spr_pals` with 0 IMZ sprite overrides); 6 logged overrides in `assets/palette_overrides.json` (`shared` SPR slot 3 HUD font, `sbz` backdrop `0x0221`, `cpz` backdrop `0x0302`, `imz` SCR1 slot 13 pine+snow, `shared` SPR slot 11 Eggman, `title` backdrop `0x0400`) | Implemented | Converter output hashes plus `provenance.py --audit` |
| DV-008+ | Cutscene slots (`sn_scene_play` in `src/ngpc/sn_scenes.c`) between acts/zones and after boss clears, plus Moon Zone unlock gate (all 7 emeralds + final zone clear bit `SN_FINAL_ZONE_CLEAR_BIT` `0x40u`); one row per scene added when built | A sim | GBA trace / hook stubs | Every slot is a marked `PROTOTYPE_STUB` no-op until built; Moon Zone entry is a `PROTOTYPE_STUB` hook | Hooks Implemented (scenes Future) | `test_moon_zone_gate.c` (trace diff when scenes built) |
| DV-009 | English-only text extracted from the multi-language Europe ROM | C | n/a | 4 languages omitted | Planned | Extractor manifest |
| DV-010 | K2GE VRAM tile pruning, BG period tiling, title scaling, Z4 OAM sprite scaling/mirroring, and shield alpha-fill conversion | A art / C reduction | Hashed SA1 Europe ROM + SonicN OAM | SCR2 parallax pruned to <= 64 tiles/zone (`z1`: 184 to 64, `z2`: 80 to 64, `z3`: 71 to 64, `z4`: 16-col period and 191 to 64); IMZ1 FG dense-window same-palette merge (75 tiles to 253/255 slots); retail shields (`aid` 750/751) scaled 48x48 to 24x24 with GBA 50% alpha interior fill keyed to K2GE transparency; title art scaled 240x160 to 160x152 (305/380 tiles); 26 Z4 badnik/prop/Boss 4 sprites extracted (`OBJ_SPR` 128..153) scaled to fit K2GE 36-cell simultaneous OAM budget (see Phase 7 notes) | Implemented | Extractor assertions, contact-sheet review, plus `provenance.py --audit` |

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
- `shared` SPR slot 11 (`0x0000, 0x0112, 0x012D, 0x08CF`): Boss 1-4 Eggman cockpit sprites preserve crimson coat and peach skin across all four zones.
- `title` backdrop slot 0 (`0x0400`): deep royal blue fill matching the outer title sky border.

## Phase 6 Game Flow and Exemption Details

### DV-001 Ring-Check Emerald and Special-Stage Object Removal
- **Threshold constant:** `SN_EMERALD_RING_REQ` (`50u`) defined once in `src/core/sn_player.h` and evaluated in `sn_player_try_award_act_emerald`.
- **Award rules:** Checked strictly at `SN_IA_STAGE_GOAL` on non-boss acts (`has_boss == 0u`). Boss acts never award emeralds. Each act can award at most one emerald (tracked in `act_emeralds_mask`, SNDV v3 offset `0x16..0x17`), awarded sequentially into bits `0..6` of `emeralds_mask` (capped at 7 emeralds, `0x7Fu`), and persisted via `sn_save_v2_write`.
- **Removed SA1 special-stage entry objects:** Verified against `sa2-main/include/constants/sa1/interactables.h` and `special_spring.c` that `IA__SPECIAL_SPRING` (ID `102`) is the sole special-stage entry interactable in SA1. Filtered in `tools/extract_nghz_assets.py`, `tools/extract_sbz_assets.py`, `tools/extract_cpz_assets.py`, and `tools/extract_imz_assets.py`, with removed positions recorded in generated manifests (`build/gen_assets/*_manifest.json`) and `PROVENANCE` header notes:
  - `nghz_act1`: IA `102` @ `(10912, 488)`
  - `sbz_act2`: IA `102` @ `(3696, 296)`
  - `cpz_act1`: IA `102` @ `(5104, 296)`
  - `imz_act1`: IA `102` @ `(3040, 584)`
  - `imz_act2`: IA `102` @ `(6032, 728)`
- **Time bonus table (Tier A extracted):** `tools/extract_time_bonus.py` decodes the SA1 Europe ROM `CreateStageResults` Thumb ladder (`0x057520..0x0575CF`) into `src/core/sn_time_bonus_table.h`, registered in `tools/provenance.py` (`TRACKED_GENERATED_FILES`) and verified by `tests/harness/test_time_bonus.c`.

### DV-003 and DV-005 Menu Backbone
- **State machine:** `src/ngpc/sn_menu_flow.c` implements Title -> Main Menu ([`CONTINUE` when `g_save.valid && g_save.unlocked_act > 0u`, clamped to `< SN_ACT_COUNT`], `START`, `OPTIONS`) -> Character Select (`SONIC` unlocked; `TAILS`, `KNUCKLES`, `AMY` locked and rejected on confirm) -> Zone 1 Act 1, plus Options toggles (`CTRL: B-JMP/A-JMP` saved to SNDV v3, `BGM: ON/OFF`).
- **Pause overlay:** `ui_overlay_draw_pause` displays live `SCORE` (0 OAM sprites, preserving the 64-sprite budget during Boss 1/4) and a `BGM ON/OFF` toggle alongside `RESUME`, `RESTART ACT`, `CTRL`, and `TITLE`. `PAD_B` confirms actions; `PAD_A` and `PAD_OPTION` safely resume gameplay.
- **Debug gating:** Zone Select, Boss Select, `PERF` HUD, and the SA1 art splash screen are compiled strictly behind `#if SN_DEBUG_BUILD`.

### DV-008+ Cutscene Slots and Moon Zone Gate
- **Cutscene hooks:** `sn_scene_play(SnSceneId id)` in `src/ngpc/sn_scenes.c` is invoked on new-game start (`SN_SCENE_INTRO`), between acts/zones, and after boss clears via `sn_scene_for_act_clear(act_index)`. Every slot is marked `PROTOTYPE_STUB` no-op until built.
- **Moon Zone gate:** `sn_moon_zone_is_unlocked` / `sn_moon_zone_try_enter` require all 7 emeralds (`(emeralds_mask & 0x7Fu) == 0x7Fu`) plus the final zone clear bit (`SN_FINAL_ZONE_CLEAR_BIT = 0x40u` in `zones_cleared_hi`), invoking the `PROTOTYPE_STUB` `SN_SCENE_MOON_ZONE_ENTER` hook when met.

## Phase 7 Zone 4 (Ice Mountain) Pilot Details

### DV-007 and DV-010 Zone 4 Sprite Extraction and Palette Derivation
- **Dedicated Zone 4 sprite palette (`g_imz_spr_pals`):** Derived algorithmically via `tools/k2ge_palette_from_gba.py` from the extracted IMZ badnik, prop, and Boss 4 OAM histograms (15 algorithmic slots + shared slot 3 HUD override; 0 new IMZ sprite overrides). Wired into `SN_ACT_IMZ_1` and `SN_ACT_IMZ_2` in `src/core/sn_act.c` in place of `g_nghz1_spr_pals`.
- **Real Z4 badnik, prop, and Boss 4 sprites (`OBJ_SPR` indices `128..153`, 26 sprites total, replacing all reused placeholders):**
  - Yukimaru (`aid` 420/421/422): ground snow-crab scaled to 24x16 (`imz_yukimaru_0/1`), wall variant (`aid` 421) vertically mirrored from retail half-sprite (`mirror_half_grid_v`) and scaled to 16x24 (`imz_yukimaru_w`), snowball projectile (`aid` 422) at native 12x12 (`imz_snowball`).
  - Drisame (`aid` 423/424): shark scaled 40x15 to 32x16 (`imz_drisame_0/1`), ice encasement (`aid` 424) scaled to 32x24 (`imz_drisame_ice`).
  - Kuraa (`aid` 425): horizontally mirrored from retail half-sprite (`mirror_half_grid_h`) and scaled to 20x24 (`imz_kuraa_0/1`); electric shock variant (`aid` 425 var 1) horizontally mirrored and scaled 40x40 to 24x24 (`imz_kuraa_zap`, PAL 9 so PAL 8 remains dedicated to explosion VFX).
  - Pen (`aid` 426/428): penguin scaled to 16x24 (`imz_pen_0/1`), rolling snowball projectile (`aid` 428) scaled to 16x14 (`imz_pen_proj`).
  - IMZ props (`aid` 523/524/529/555/532): horizontal platform 32x16 (`imz_plat_horz`), square platform 24x24 (`imz_plat_sq`), skating stone 32x20 (`imz_skating_stone`), ice block 24x24 (`imz_ice_block`), and full air bubble 16x16 (`imz_air_bubble`).
  - Boss 4 Egg Spider (`aid` 628/626/629/630): spider walk/shake frames (`aid` 628) scaled 64x58 to 32x30 (`boss4_walk0`: 15 cells, `boss4_walk1/shake`: 16 cells), defeated body (`aid` 626) scaled to 32x26 (`boss4_body`: 16 cells), Eggman cockpit (`aid` 629) scaled to 24x14 (`boss4_eggman/laugh/hurt`: 6 cells), and icicle platform (`aid` 630) scaled 27x35 to 16x24 (`boss4_icicle`: 6 cells each). Peak Boss 4 simultaneous OAM usage is 34 cells (`16 + 6 + 2*6`), within the 36-cell dynamic OAM budget; the 10-sprite water wave crest is disabled during Boss 4 lock and deferred after HUD/Player/Boss objects in all water acts. With HUD (10) + worst-case uncurled Sonic (31), total Boss 4 demand still reaches 75/64 (curled Sonic 11 fits at 55/64) and Boss 1 (29 cells) reaches 70/64 (idle 24 fits at 63/64); further trimming in `extract_nghz_assets.py` / `extract_imz_assets.py` is tracked separately to keep worst-case standing poses at or below 64 hardware sprites.
- **IMZ level provenance (`tools/extract_imz_assets.py`):** Cross-checked against `build/level_diff/z4_a1.json` and `z4_a2.json` (`diff_bytes=0`, 6/6 ROM sections matched against SA1 Europe ROM), reading SA1 Europe ROM directly whenever any section differs, with SA1 Europe SHA-256 stamped in every generated IMZ `.c`/`.h` header and DV-001 IA 102 filtering preserved.
- **Z1-Z4 K2GE Parallax BG extraction (`tools/extract_parallax_bg.py`):** All four zones remain 100% ROM-extracted from SA1 Europe (zero programmer art) within the 64-tile SCR2 VRAM budget (`z1_nghz`: 32-col seamless period with sky-gradient keying, `178 -> 64` tiles; `z2_sbz`: 32-col period, `80 -> 64` tiles; `z3_cpz`: 32-col period with sky keying, `71 -> 64` tiles; `z4_imz`: 8-col period with sky keying, `96 -> 64` tiles).
- **Boss 1-4 Eggman sprite palette (`assets/palette_overrides.json`, slot 11):** Explicit DV-007 override (`0x0000, 0x0112, 0x012D, 0x08CF`) preserves Eggman's crimson coat and peach skin within K2GE's 3-color sprite limit across all four zones.
- **DV-002 Smooth Presentation Viewport (`SnViewCam`):** The 160x120 NGPC LetterBox window is derived strictly inside `[cam->x..cam->x+80, cam->y..cam->y+40]` with `+/-2 px/f` horizontal look-ahead slew and vertical deadzone (`src/core/sn_camera.c`), eliminating 1-frame turn snaps without touching virtual 240x160 `SnCamera` simulation state.

