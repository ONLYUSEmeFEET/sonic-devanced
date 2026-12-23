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
| DV-001 | Special stages replaced by 7 direct collectible Hidden Chaos Emeralds at all 7 retail SA1 `IA__SPECIAL_SPRING` (ID 102) alcove coordinates (`Z1A1`, `Z2A2`, `Z3A1`, `Z4A1`, `Z4A2`, `Z5A2`, `Z6A2`). No ring requirement on touch; banked to `SNDV v3` flash on act clear (restored on death/restart); replaced by a 1-UP monitor on revisit once banked | C | Original design on retail SA1 IA 102 coordinates | Uses ROM/sa2-main `ChaosEmerald.png` (`OBJ_SPR_CHAOS_EMERALD`, 4 cells, PAL 7) with gentle bob, sparkle VFX, and 7-slot emerald tracker on Pause and Act Clear | Implemented | `test_emerald_ring_check.c`, `verify_all_zones_objects.py` (14/14, 0 exclusions), `provenance.py --audit`, trace/device gates |
| DV-002 | Display: 160x120 LetterBox window derived from virtual 240x160 camera | C | GBA camera (Tier A) | View cropped to 160x120; live HUD omits Score to preserve the 64-sprite budget during Boss 1/4, exposing `SCORE` in the SCR2 Pause Menu (0 OAM sprites) | Implemented | Trace diff (camera) |
| DV-003 | Menus: SonicN flow order (Title -> Main Menu -> Character Select -> Zone/Act, plus Options and saved-progress `CONTINUE`), NGPC-native SCR2 drawing (`src/ngpc/sn_menu_flow.c`, `src/ngpc/ui_overlay.c`); debug selectors gated behind `#if SN_DEBUG_BUILD` | B/C | SonicN flow | Lightened SCR2 panel layout and 8x8 tile font; Pause Menu exposes `SCORE` and `BGM ON/OFF` | Implemented | `test_menu_flow.c` |
| DV-004 | Tiny Chao Garden via `tcg_ngpc` module | A (TCG GBA) | `tcg_ngpc` | Owned by `tcg_ngpc` | Deferred P5 | `tcg_ngpc` gates |
| DV-005 | Character Select: Sonic selectable; Tails, Knuckles, and Amy shown locked and rejected on confirm (`sn_menu_char_is_unlocked`) | C | n/a | Locked character slots with reject feedback | Implemented | `test_menu_flow.c` |
| DV-006 | Audio: T6W28 arrangements of SA1 songs and SFX (`tools/extract_sa1_audio.py`, `tools/sa1_bgm_mix.json`) | A data / C mix | Hashed SA1 Europe m4a (`0x6DD790`) | 3 squares + noise across Z1-Z7 (Z5 `aiz_audio_bank`, Z6 `z6_audio_bank`, and Z7 `z7_audio_bank` with 7 tracks in Chip 1 `f_const2`, audited T6W28 register bounds MIDI 43..76); 2 `"authored": true` mix layers (Tone 1 chord arpeggio, Tone 2 kick thump); 14/18 SFX direct m4a sequence, 4/18 PCM SFX (`SE_RING` 102, `SE_SPIN_ATTACK` 109, `SE_RINGS_LOST` 118, `SE_GOAL` 135) converted via DFT spectral-to-PSG; 0 hand-written SFX | Implemented | `provenance.py --audit` plus `sa1_bgm_mix.json` |
| DV-007 | Palettes: K2GE 3-color + transparent conversion (`tools/k2ge_palette_from_gba.py`, `assets/palette_overrides.json`) | A data / C overrides | Hashed GBA/SonicN BGR555 palettes | 16 SCR1 + 16 SPR palettes derived algorithmically per zone (`g_nghz1_spr_pals`, `g_sbz_spr_pals`, `g_cpz_spr_pals`, `g_imz_spr_pals`, `g_aiz_spr_pals`, `g_z6_spr_pals`, `g_z7_spr_pals`, `g_moon_spr_pals`, plus `g_z7_act1_scr1_pals`, `g_z7_act2_scr1_pals`, and algorithmic green Normal Shield PAL 7 with 0 new IMZ/AIZ/Z6/Z7 overrides); 6 logged overrides in `assets/palette_overrides.json` (`shared` SPR slot 3 HUD font, `sbz` backdrop `0x0221`, `cpz` backdrop `0x0302`, `imz` SCR1 slot 13 pine+snow, `shared` SPR slot 11 Eggman, `title` backdrop `0x0400`) | Implemented | Converter output hashes plus `provenance.py --audit` |
| DV-008+ | Cutscene slots (`sn_scene_play` in `src/ngpc/sn_scenes.c`) between acts/zones and after boss clears, plus Moon Zone unlock gate (all 7 emeralds + final zone clear bit `SN_FINAL_ZONE_CLEAR_BIT` `0x40u`); one row per scene added when built | A sim | GBA trace / hook stubs | Cutscene slots (`sn_scene_play`) remain marked `PROTOTYPE_STUB` no-ops until built; Moon Zone entry (`sn_moon_zone_try_enter`) is live and launches `SN_ACT_Z7_2` (The Moon Zone) on X-Zone clear | Moon Zone Live (cutscenes Future) | `test_moon_zone_gate.c`, `test_z7_regression.c` (trace diff when scenes built) |
| DV-009 | English-only text extracted from the multi-language Europe ROM | C | n/a | 4 languages omitted | Planned | Extractor manifest |
| DV-010 | K2GE VRAM tile pruning, BG period tiling, title scaling, Z4-Z7 OAM sprite scaling/mirroring, widened `u16` `spr_id`, Super Sonic dual-layer frames, and shield alpha-fill conversion | A art / C reduction | Hashed SA1 Europe ROM + SonicN OAM (`action_char4.bin` + `action_char8.bin`) | SCR2 parallax pruned to <= 64 tiles/zone (`z1`: 184 to 64, `z2`: 80 to 64, `z3`: 71 to 64, `z4`: 16-col period and 191 to 64, `z5`: 16-col mirrored period and 146 to 64, `z6_erz`: 6/64, `z6_caz`: 27/64, `z7_xzone`: 170 to 64/64, `z7_moon`: 185 to 64/64); dense-window same-palette FG merges on IMZ1 (75 merges to 253/255) and Z6A1 ERZ (94 merges to 252/255; AIZ1/AIZ2/Z6A2/Z7A1/Z7A2 fit with 0 merges at 238/218/120/100/63); `spr_id` widened `sn_u8 -> sn_u16` (`NGHZ1_OBJ_SPR_COUNT = 309`, 54 new sprites `255..308`) and 11 golden Super Sonic frames appended (`NGHZ1_SONIC_FRAME_COUNT = 80`); retail shields (`aid` 750/751) scaled 48x48 to 24x24 with GBA 50% alpha interior fill keyed to K2GE transparency and distinct green Normal Shield (PAL 7) vs blue Magnetic Shield (PAL 5) plus dedicated Invincibility and Magnetic Shield monitor icons; title art scaled 240x160 to 160x152 (305/380 tiles); Z4-Z7 boss sprites scaled to fit the K2GE 36-cell simultaneous OAM budget (see Phases 7-10) | Implemented | Extractor assertions, contact-sheet review, `test_z7_regression.c`, plus `provenance.py --audit` |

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

### DV-001 Direct Collectible Hidden Chaos Emeralds (IA 102 Restoration)
- **Retail alcove coordinates restored (0 exclusions in `verify_all_zones_objects.py`):** All 7 SA1 `IA__SPECIAL_SPRING` (ID `102`) coordinates are kept verbatim in the generated NGPC act layouts and mapped 1:1 to Chaos Emerald bits `0..6` via `SnActDesc.emerald_bit`:
  - Bit 0 (`0x01`): `nghz_act1` (Z1A1) @ `(10912, 488)`
  - Bit 1 (`0x02`): `sbz_act2` (Z2A2) @ `(3696, 296)`
  - Bit 2 (`0x04`): `cpz_act1` (Z3A1) @ `(5104, 296)`
  - Bit 3 (`0x08`): `imz_act1` (Z4A1) @ `(3040, 584)`
  - Bit 4 (`0x10`): `imz_act2` (Z4A2) @ `(6032, 728)`
  - Bit 5 (`0x20`): `aiz_act2` (Z5A2) @ `(6800, 200)`
  - Bit 6 (`0x40`): `z6_act2` (Z6A2) @ `(6216, 248)`
- **Pickup, banking, and revisit rules:** Touching an unbanked `SN_IA_HIDDEN_EMERALD` (no ring requirement) sets `p->emerald_awarded = 1u`, marks `p->emeralds_mask` and `p->act_emeralds_mask`, spawns sparkle VFX, and plays `SN_SFX_EMERALD`. Progress is committed to `SNDV v3` flash only on act clear (`STATE_ACT_CLEAR`); dying or restarting before clearing restores the banked mask from `g_save` and respawns the emerald. Revisiting an act whose emerald is already banked replaces the emerald with a breakable 1-UP monitor (`OBJ_SPR_ITEMBOX_1UP`). The legacy 50-ring goal-post trigger (`sn_player_try_award_act_emerald`) is retired.
- **Sprite and UI:** `OBJ_SPR_CHAOS_EMERALD` (`309u`, 16x16 = 4 K2GE cells, PAL 7) is extracted in memory from `sa2-main/graphics/sa1/ui/special_stage/ChaosEmerald.png`. Pause Menu and Act Clear display all 7 emerald slots.
- **Time bonus table (Tier A extracted):** `tools/extract_time_bonus.py` decodes the SA1 Europe ROM `CreateStageResults` Thumb ladder (`0x057520..0x0575CF`) into `src/core/sn_time_bonus_table.h`, registered in `tools/provenance.py` (`TRACKED_GENERATED_FILES`) and verified by `tests/harness/test_time_bonus.c`.

### DV-003 and DV-005 SA1 Single-Player Menu Parity and 12-Stage Time Attack
- **State machine (`src/ngpc/sn_menu_flow.c`):** Implements SA1's single-player menu architecture: Title (ROM-extracted SA1 title artwork on SCR1 in both Release and Debug) -> Main Menu (`GAME START`, `TIME ATTACK`, `TINY CHAO GARDEN` [Reserved/Coming Soon per DV-004], `OPTION`, plus `#if SN_DEBUG_BUILD` `DEBUG SELECT`) -> Character Select (`SONIC` unlocked; `TAILS`, `KNUCKLES`, `AMY` visibly locked with buzz/flash feedback per DV-005) -> Course/Zone Select (any unlocked act up to `unlocked_act`, plus `THE MOON ZONE` once all 7 emeralds + X-Zone clear are earned, with per-act emerald badges for the 7 emerald acts) -> Stage Intro Title Card (ROM-extracted SA1 zone banners in Chip 1 `f_const2`) -> SA1 Stage Results (with `COLLECT 7 EMRLDS` prompt after clearing X-Zone with `< 7` emeralds). Link-cable `VS` mode is omitted.
- **Time Attack (`SNTA` v1 at Chip 1 `0x9FC000`):** Supports all 12 main stages (`Z1A1..Z6A2`) via `COURSE` and `RECORDS`, with centisecond timing (`M:SS:CC`), zero lives-loss instant restart on death, and persistent personal bests stored in Chip 1's reserved upper save sector (`0x9FC000`) while keeping the 256-byte `SNDV v3` TCG binary contract (`0x18..0xFF`) 100% untouched.
- **OPTION submenu:** Full `SOUND TEST` (BGM `01..28` and SFX `01..18`), `DIFFICULTY` (`NORMAL`/`EASY`, reducing main boss HP from 8 to 6 hits in `main.c` without altering Tier-A trace builds), `TIME LIMIT` (`ON`/`OFF`), `CONTROLS` (`B-JMP`/`A-JMP`), `BGM` (`ON`/`OFF`), and two-step `DELETE DATA` (wipes progression and Time Attack records while preserving shared `CHAO` / `ring_bank` data). All OPTION flags pack into unused bits `3..5` of `SNDV v3` byte `0x08` (defaulting to `0` on legacy v3 saves).
- **Pause overlay:** `ui_overlay_draw_pause` displays live `SCORE`, 7-emerald slot strip, and `BGM ON/OFF` toggle alongside `RESUME`, `RESTART ACT`, `CTRL`, and `EXIT MENU` (0 OAM sprites).
- **SA1 Menu Artwork (`tools/extract_sa1_menus.py` -> `build/gen_assets/sa1_menu_gfx.{h,c}`):** Extracts the 4 SA1 character portraits (`icon_lives/*`), mini Chaos Emerald icon, and all 9 SA1 Stage Intro Zone Banners (`stage_intro/*`) strictly in memory from `sa2-main.zip` into Chip 1 `f_const2` (`5,080 B`), preserving the `524,288 B` TCG reservation.

### DV-008+ Cutscene Slots and Moon Zone Gate
- **Cutscene hooks:** `sn_scene_play(SnSceneId id)` in `src/ngpc/sn_scenes.c` is invoked on new-game start (`SN_SCENE_INTRO`), between acts/zones, and after boss clears via `sn_scene_for_act_clear(act_index)`. Every slot is marked `PROTOTYPE_STUB` no-op until built.
- **Moon Zone gate:** `sn_moon_zone_is_unlocked` / `sn_moon_zone_try_enter` require all 7 emeralds (`(emeralds_mask & 0x7Fu) == 0x7Fu`) plus the final zone clear bit (`SN_FINAL_ZONE_CLEAR_BIT = 0x40u` in `zones_cleared_hi`). Starting in Phase 10, `sn_moon_zone_try_enter` is live (no longer a `PROTOTYPE_STUB`) and transitions X-Zone clear directly into `SN_ACT_Z7_2` (The Moon Zone) after firing `SN_SCENE_MOON_ZONE_ENTER`.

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

## Phase 8 Zone 5 (Angel Island) Details

### DV-001, DV-006, DV-007, and DV-010 Zone 5 Extraction and Reductions
- **DV-001 IA 102 filtering:** Filtered in `tools/extract_aiz_assets.py` (logged in `build/gen_assets/aiz_manifest.json` and `PROVENANCE` headers): `aiz_act2` removes IA `102` @ `(6800, 200)`; `aiz_act1` has 0 IA `102` objects.
- **Chip 1 (`f_const2`) ROM placement:** Generated Zone 5 level collision, foreground graphics, entity tables (`aiz_act{1,2}_{coll,gfx,entities}.{h,c}`), Zone 5 parallax BG arrays (`s_bg_z5_aiz_*` in `zone_parallax_bg.c`), and Zone 5 BGM bank (`aiz_audio_bank.{h,c}`) are placed in Chip 1 (`CS1`, `0x800000..0x9F7FFF`, section `f_const2`), preserving Chip 0 headroom and the Chip 1 `524,288 B` TCG reservation plus `32,768 B` Save Bank B.
- **DV-006 Zone 5 Audio (`aiz_audio_bank.{h,c}`, `19,472 B` in Chip 1 `f_const2`):** Extracted from SA1 Europe ROM `gSongTable`:
  - `SN_BGM_AIZ_1` (`16u`, SA1 song 20 `MUS_ANGEL_ISLAND__ACT_1`, 5,185 frames, loop 887, `7,694 B`).
  - `SN_BGM_AIZ_2` (`17u`, SA1 song 21 `MUS_ANGEL_ISLAND__ACT_2`, 4,299 frames, loop 0, `5,972 B`).
  - `SN_BGM_BOSS_5` (`18u`, SA1 song 31 `MUS_BOSS_MECHA_KNUCKLES`, 3,411 frames, loop 379, `5,806 B`).
  - T6W28 PSG register bounds enforced (`lead 52..76`, `harm 48..72`, bass `+12` semitone shift on song 31 to prevent below-floor divider wrap).
- **DV-007 Zone 5 Palettes (0 new overrides):**
  - `g_aiz_scr1_pals`: 16/16 algorithmic slots, 0 overrides, backdrop `0x0FF7` (hash `44467d2c33b8320b`).
  - `g_aiz_spr_pals`: 14 algorithmic slots + existing shared overrides (slot 3 HUD, slot 11 Eggman), 0 new AIZ overrides (hash `c7a1b6e924476ef7`); `SHARED_SLOTS = (4, 5, 8, 12, 14)` and Z1 Buzzer slot 7 are preserved so PAL 8 stays dedicated to explosion VFX.
- **DV-010 Zone 5 Foreground, Parallax, and Sprites:**
  - **AIZ1 / AIZ2 FG VRAM:** `aiz_act1` uses `238/255` VRAM slots (529 ROM FG tiles, peak screen FG `163/255`, 0 dense-window merges); `aiz_act2` uses `218/255` VRAM slots (584 ROM FG tiles, peak screen FG `160/255`, 0 dense-window merges). Both acts matched SA1 Europe ROM across 6/6 terrain sections (`diff_bytes=0`) and 100% of `sa2-main` CSV objects.
  - **Zone 5 Parallax (`g_sn_parallax_bgs[4]`, `z5_aiz`):** Extracted directly from SA1 Europe ROM (`tiles=0x63F3E8`, `tm=0x6417E8`, `pal=0x57EF0C`) using a 16-col mirrored seamless period (`mirror_half=True`, `sky_key_dist2=12000`), pruned `146 -> 64` VRAM tiles (`1,024 B` tiles + `1,024 B` map) in Chip 1 `f_const2`.
  - **Real Z5 badnik, prop, and Boss 5 sprites (`OBJ_SPR` indices `154..203`, 50 sprites total, 0 half-sprite mirroring, 0 reused placeholders):**
    - Leon (`aid` 430): walk scaled 45x22 to 32x16 (`aiz_leon_0/1`), tongue attack scaled 62x23 to 40x16 (`aiz_leon_atk`).
    - Wamu (`aid` 431): native 14x14 head, 14x16 body, 10x11 tail (`aiz_wamu_head/body/tail`).
    - AIZ props (`aid` 535..547, 552, 558, 457, 595, 571, 568, 565): horizontal platform 48x24 to 32x16, long vertical platform 32x80 to 16x40, long horizontal platform 80x32 to 40x16, spiked platforms 48x48 to 24x24, spring platform 26x41 to 16x28 and 26x52 to 16x34, iron ball 48x48 to 24x24, run wheel 32x32 to 24x24, bounce block 32x22 to 24x16, arrow platform 40x40 to 24x24, lift rope native 4x32 and handle 24x19 to 24x16, bowl 96x39 to 40x18, skating stone 48x32 to 32x20, water splash 43x20 to 32x16, torch 22x36 to 16x24, boulder 31x32 to 24x24, breakable wall 32x64 to 24x48, steep booster 32x22 to 24x18 (H-flipped for CW/CCW), mud splash 40x13 to 32x12, updraft debris native 8x10.
    - Boss 5 Mecha Knuckles (`aid` 631..658): Phase 1 and Phase 2 upright/glide/cover/punch/launch/hit/defeated frames scaled to 24x32 / 32x18 / 32x16 (native 24x24 spin and 32x24 ground), homing rocket 46x12 to 32x8 (4 cells), defeat debris 22x24 to 16x16 (4 cells). Peak Boss 5 simultaneous OAM demand is 22 cells (`14 + 2*4`, or `26` with 3 rockets), well within the 36-cell dynamic OAM budget; post-defeat Eggmobile, Eggman, and Capsule reuse existing `OBJ_SPR` 56..60 and 19.
    - **Scaled platform draw-Y alignment (`src/core/sn_entities.c`):** Center-anchored scaled moving/crumbling platform sprites (`IA 21`, `IA 22`, `IA 24`, `IA 55`, `IA 85`, `IA 89`) apply visual-only `sn_entities_add_draw` Y offsets (`-5`/`-16` for AIZ `LONG_H`/`LONG_V`, `+3`/`+7` for IMZ/CPZ square, `+6`/`+7` for SBZ/CPZ/IMZ/AIZ thin/crumble, `+11`/`+7` for AIZ/IMZ arrow platforms) so the visual platform top sits flush under Sonic's standing feet while oracle-verified SA1 physics hitboxes remain completely untouched.
- **SA1 `CreateEntity_Leon` uninitialized heap note:** In retail GBA SA1 `CreateEntity_Leon` (`0x0806E9C4`), `leon->unk4E` (attack cooldown) is never initialized and reads stale `IwramMalloc` heap bytes (`0` in fresh IWRAM, non-zero when IWRAM slots are recycled). Sonic Devanced deterministically initializes Leon's cooldown to `0` (verified against `scen_z5_badniks.gbatrace`, 240/240 frames).

## Phase 9 Zone 6 (Egg Rocket / Cosmic Angel) Details

### DV-001, DV-006, DV-007, and DV-010 Zone 6 Extraction and Reductions
- **DV-001 IA 102 filtering:** Filtered in `tools/extract_z6_assets.py` (logged in `build/gen_assets/z6_manifest.json` and `PROVENANCE` headers): `z6_act2` removes IA `102` @ `(6216, 248)` (`524 -> 523` IAs); `z6_act1` has 0 IA `102` objects (`382` IAs).
- **Chip 1 (`f_const2`) ROM placement (`391,162 B` total for Zone 6):** Generated Zone 6 collision, foreground graphics, and entity tables (`z6_act1`: `210,459 B` [coll `90,536` + gfx `115,998` + ent `3,925`]; `z6_act2`: `158,149 B` [coll `74,264` + gfx `78,461` + ent `5,424`]), parallax BG arrays (`2,704 B` in `zone_parallax_bg.c`), and audio bank (`19,850 B` in `z6_audio_bank.c`) live in Chip 1 (`CS1`, `0x800000..0x9F7FFF`, section `f_const2`), preserving Chip 0 headroom plus the `524,288 B` TCG reservation and `32,768 B` Save Bank B.
- **DV-006 Zone 6 Audio (`z6_audio_bank.{h,c}`, `19,850 B` in Chip 1 `f_const2`: `19,778 B` blob + `72 B` `g_z6_bgm_songs[3]`):** Extracted from SA1 Europe ROM `gSongTable`:
  - `SN_BGM_Z6_1` (`19u`, SA1 song 22 Egg Rocket, 4,224 frames, loop 768, `5,632 B`).
  - `SN_BGM_Z6_2` (`20u`, SA1 song 23 Cosmic Angel, 4,405 frames, loop 0, `7,385 B`).
  - `SN_BGM_BOSS_6` (`21u`, SA1 song 32 Boss Egg Snake, 7,392 frames, loop 1,920, `6,761 B`).
  - T6W28 PSG register bounds audited across all 3 tracks and 3 tone channels: all emitted MIDI notes stay strictly in `[43..76]` (dividers `[146..980]/1023`, 0 below-floor wraps, 0 shrill `>80` notes).
- **DV-007 Zone 6 Palettes (0 new overrides in `assets/palette_overrides.json`):**
  - `g_z6_act1_scr1_pals` (ERZ): 16/16 algorithmic slots, 0 overrides, backdrop `0x0410` (`pal0`), hash `84147507d527b6dd`.
  - `g_z6_act2_scr1_pals` (CAZ): 16/16 algorithmic slots, 0 overrides, backdrop `0x0323` (derived algorithmically from SA1 Europe ROM `zone_6_act_2_bg` modal opaque pixel because GBA `pal[0]=0x0090` green is 100% covered by opaque BG3), hash `90d5295ea8ab32c6`.
  - `g_z6_spr_pals`: 14 algorithmic slots + existing shared overrides (slot 3 HUD, slot 11 Eggman), 0 new Z6 overrides, hash `d1b2764fa0d35922`; `SHARED_SLOTS = (4, 5, 8, 12, 14)` and Z1 Buzzer slot 7 are preserved so PAL 8 stays dedicated to explosion VFX.
- **DV-010 Zone 6 Foreground, Parallax, and Sprites:**
  - **ERZ / CAZ FG VRAM:** `z6_act1` (ERZ, 44x83 metatiles) has 630 ROM FG tiles (334 comp metas) compressed into `252/255` VRAM slots via 94 near-identical same-palette dense-window merges (max pixel diff `<= 12/64`; peak screen FG `144/255`). `z6_act2` (CAZ, 110x26 metatiles) has 449 ROM FG tiles (218 comp metas) fitting in `120/255` VRAM slots with 0 merges (peak screen FG `96/255`). Both acts matched SA1 Europe ROM across 6/6 terrain sections (`diff_bytes=0`) and 100% of `sa2-main` CSV entities.
  - **Zone 6 Parallax BGs (`SN_BG_ZONE_COUNT = 7u` in `zone_parallax_bg.{h,c}`):**
    - `z6_erz` (`SN_BG_Z6_ERZ = 5u`, ROM `0x641CB4`/`0x646CB4`, 32x128, row_start=0): `6/64` VRAM tiles (0 pruned), `1,184 B` in `f_const2`.
    - `z6_caz` (`SN_BG_Z6_CAZ = 6u`, ROM `0x648CD0`/`0x64B4D0`, 64x29, row_start=12): `27/64` VRAM tiles (0 pruned), `1,520 B` in `f_const2`.
  - **Real Z6 badnik, prop, and Boss 6 sprites (`OBJ_SPR` indices `204..254`, 51 new sprites, `NGHZ1_OBJ_SPR_COUNT = 255/255`, `+7,387 B` in Chip 0):**
    - Badniks: Mirror (`aid` 432, 24x24 / 16x24), Oct (`aid` 433, 16x24 with `mirror_half_grid_h`), Plasma projectile (`aid` 435, native 10x10). Mole reuses existing `OBJ_SPR_SBZ_MOLE_HATCH`/`UP` (`69`/`70`, Z6 PAL 9 synced).
    - Z6 props: vertical booster (`aid` 472, 14x32), Act 1 / Act 2 horizontal, square, large, bounce, and crumbling platforms (`aid` 507, 517..519, 598..602), spring platform (`aid` 582), iron ball (`aid` 510, 24x24), antigrav (`aid` 511, 16x13 drawn x2 for `512`), ferris hub/seg (`aid` 530/531), spiked barrel (`aid` 516, 24x20 V-flipped for down and 24x16 mid), wide/slim conveyors (`aid` 508/509, 48x12 and 32x12), propeller (`aid` 515), Act 1 / Act 2 pipes (`aid` 584..587, 590..591), track air corner (`aid` 592, 16x16 H/V-flipped), breakable wall (`aid` 596, 24x48), and ERZ/Boss 6 debris (`aid` 696, 16x16). Reuses Trampoline (`74`), Steep Booster (`183`), and post-boss Eggmobile/Eggman (`56`/`57`).
    - Boss 6 Egg Snake (`aid` 659..664): body/flip frames (`244..246`, 9 cells, V-flipped for spikes-up `var 3`), Eggman cockpit (`247..249`, 4 cells), laser emitter (`252`, `mirror_half_grid_h`, 3 cells), bridge segment (`250`, 16x16, 4 cells), defeat spike (`251`, 8x8, 1 cell), and laser projectile (`253..254`, 8x8, 1 cell). Peak Boss 6 simultaneous OAM is `36/36 cells` (`body(9) + eggman(4) + laser(3) + 5*seg(20)`), strictly within the 36-cell dynamic OAM budget.
    - **Scaled platform draw-Y alignment (`src/core/sn_entities.c`, `src/core/sn_boss_z6.c`):** Visual-only draw-Y offsets (`+6` for Z6 `IA 21`/`22`/`24`, `+3` for Z6 `IA 55`, `+1`/`+3`/`-1` for Z6 `IA 99` d0=0/1/2, and `-5` for Boss 6 bridge segments) keep visual platform tops within `<= 1 px` of Sonic's standing feet (verified by `test_z6_regression.c`) while leaving SA1 physics hitboxes untouched.
- **Candidate future Tier C override (currently keeping canonical SA1 Europe parity):** In Egg Rocket Zone (`z6_act1`) near the ending, the `160x120` NGPC viewport crop (`DV-002`) makes timing jumps across the moving `PLATFORM_SQUARE` pair at `(2616, 800)` and `(2872, 784)` (and the upper pair at `(2104, 384)` and `(2248, 440)`) alongside the `OCT` badniks at `(2672, 712)` and `(2888, 880)` noticeably harder than on GBA `240x160`. Canonical SA1 Europe positions are preserved for now; revisit as a logged Tier C override later if desired.
- **Shield and Invincibility presentation follow-up (resolved in Phase 10):** Magnetic Shield ring attraction (`44x44` px) is active in `sn_player.c`, and active Invincibility renders 4 orbiting sparkle stars instead of a shield bubble. In Phase 10, widening `spr_id` (`sn_u8 -> sn_u16`) resolved the deferred presentation items: dedicated ROM-extracted `OBJ_SPR_ITEM_MAG_SHIELD` (`255u`) and `OBJ_SPR_ITEM_INVINC` (`256u`) monitor icons were added, and Normal Shield (`OBJ_SPR_SHIELD`, `17u`) plus its monitor (`OBJ_SPR_ITEMBOX_SHIELD`, `45u`) moved to dedicated algorithmic green PAL 7 (`0x00A0`) distinct from blue Magnetic Shield PAL 5.

## Phase 10 Zone 7 (X-Zone and The Moon Zone) Details

### DV-001, DV-006, DV-007, DV-008+, and DV-010 Zone 7 Extraction and Reductions
- **DV-001 IA 102 filtering:** Checked in `tools/extract_z7_assets.py` (logged in `build/gen_assets/z7_manifest.json` and `PROVENANCE` headers): both `z7_act1` (31 IAs) and `z7_act2` (0 IAs) contain 0 IA `102` special-stage springs. Both acts are boss acts (`has_boss == 1u`) and never award Chaos Emeralds.
- **Chip 1 (`f_const2`) ROM placement (`73,351 B` total for Zone 7, ~71.6 KiB):** Generated Zone 7 collision, foreground graphics, and entity tables (`z7_act1`: `23,792 B` [coll `14,496` + gfx `8,985` + ent `311`]; `z7_act2`: `16,980 B` [coll `8,700` + gfx `8,257` + ent `23`]), parallax BG arrays (`4,224 B` in `zone_parallax_bg.c`), and audio bank (`28,355 B` in `z7_audio_bank.c`) live in Chip 1 (`CS1`, `0x800000..0x9F7FFF`, section `f_const2`), preserving Chip 0 headroom plus the `524,288 B` TCG reservation and `32,768 B` Save Bank B. Zero-count tables (`z7_act1` items; `z7_act2` rings, IAs, items) emit 1-element C89 dummy arrays with `*_COUNT 0u`.
- **DV-006 Zone 7 Audio (`z7_audio_bank.{h,c}`, `28,355 B` in Chip 1 `f_const2`: `28,187 B` blob + `168 B` `g_z7_bgm_songs[7]`):** Extracted from SA1 Europe ROM `gSongTable`:
  - `SN_BGM_Z7_1` (`22u`, SA1 song 24 `MUS_X_ZONE`, `12,051 B`).
  - `SN_BGM_BOSS_7` (`23u`, SA1 song 25 `MUS_FINAL_BOSS` / Egg X, `5,785 B`).
  - `SN_BGM_Z7_2` (`24u`, SA1 song 26 `MUS_EXTRA_BOSS` / Moon Zone, `3,324 B`).
  - `SN_BGM_FINAL_CLEAR` (`25u`, SA1 song 35 `MUS_FINAL_CLEAR`, `513 B`).
  - `SN_BGM_EXTRA_CLEAR` (`26u`, SA1 song 36 `MUS_EXTRA_CLEAR`, `695 B`).
  - `SN_BGM_BOSS_WRECKER` (`27u`, SA1 song 49 `MUS_BOSS_EGG_WRECKER`, `2,079 B`).
  - `SN_BGM_BOSS_DRILLSTER` (`28u`, SA1 song 50 `MUS_BOSS_EGG_DRILLSTER`, `3,740 B`).
  - T6W28 PSG register bounds audited across all 7 tracks and 3 tone channels: all emitted MIDI notes stay strictly in `[43..76]` (0 below-floor wraps, 0 shrill notes).
- **DV-007 Zone 7 Palettes (0 new overrides in `assets/palette_overrides.json`):**
  - `g_z7_act1_scr1_pals` (X-Zone): 16/16 algorithmic slots, 0 overrides, modal opaque backdrop `0x0410` (from ROM BG, `pal0=0x05B3`), hash `a2dd6a36e6dadd1c`.
  - `g_z7_act2_scr1_pals` (The Moon Zone): 16/16 algorithmic slots, 0 overrides, modal opaque backdrop `0x0000` (from ROM BG, `pal0=0x05C9`), hash `5c430ae7b4983786`.
  - `g_z7_spr_pals`: 14 algorithmic slots + existing shared overrides (slot 3 HUD, slot 11 Eggman), 0 new Z7 overrides, hash `4bdaa5e6991456e6`.
  - `g_moon_spr_pals`: 14 algorithmic slots + existing shared overrides (slot 3 HUD, slot 11 Eggman), 0 new Moon overrides, hash `8277e38d1d47aabf`.
  - `g_supersonic_pal_a` (`0x0000, 0x0057, 0x00FF, 0x0FFF`) and `g_supersonic_pal_b` (`0x0000, 0x0159, 0x05AF, 0x022F`): automatic PAL 0 switch in `src/ngpc/spr_render.c` when Super Sonic frames or `g_moon_spr_pals` are active.
  - Algorithmic green Normal Shield PAL 7 (`0x0000, 0x0000, 0x00A0, 0x0FFF`, derived from alpha-keyed `750` + `706 v4`): added to `SHARED_SLOTS = (4, 5, 7, 8, 12, 14)` so Normal Shield (PAL 7) is visually distinct from blue Magnetic Shield (PAL 5) while keeping PAL 8 dedicated to explosion VFX.
- **DV-008+ Moon Zone Entry Live:** Defeating Boss X3 Egg X sets `SN_FINAL_ZONE_CLEAR_BIT` (`0x40u` in `zones_cleared_hi`) and maps `sn_scene_for_act_clear(SN_ACT_Z7_1)` to `SN_SCENE_FINAL_ZONE_CLEAR`. When all 7 Chaos Emeralds (`0x7Fu`) and `0x40u` are set, `sn_moon_zone_try_enter` launches `SN_ACT_Z7_2` (The Moon Zone) directly; clearing Super Egg Robo maps `sn_scene_for_act_clear(SN_ACT_Z7_2)` to `SN_SCENE_TRUE_ENDING`.
- **DV-010 Zone 7 Foreground, Parallax, Widened `u16` Sprites, and Super Sonic:**
  - **X-Zone / Moon Zone FG VRAM:** `z7_act1` (X-Zone, 40x10 metatiles) has 113 ROM FG tiles (21 comp metas) fitting in `100/255` VRAM slots with 0 merges (peak screen FG `100/255`). `z7_act2` (The Moon Zone, 32x3 metatiles) has 77 ROM FG tiles (23 comp metas) fitting in `63/255` VRAM slots with 0 merges (peak screen FG `57/255`). Both acts matched SA1 Europe ROM across 6/6 terrain sections (`diff_bytes=0`) and 100% of `sa2-main` CSV entities.
  - **Zone 7 Parallax BGs (`SN_BG_ZONE_COUNT = 9u` in `zone_parallax_bg.{h,c}`):**
    - `z7_xzone` (`SN_BG_Z7_XZONE = 7u`, ROM `0x64C36C`/`0x65136C`, 16-col mirrored period): pruned `170 -> 64/64` VRAM tiles, `2,112 B` in `f_const2`.
    - `z7_moon` (`SN_BG_Z7_MOON = 8u`, ROM `0x651A30`/`0x653430`, 32-col period): pruned `185 -> 64/64` VRAM tiles, `2,112 B` in `f_const2`.
  - **Widened `spr_id` (`sn_u8 -> sn_u16`), Super Sonic frames, and Zone 7 sprites (`NGHZ1_OBJ_SPR_COUNT = 309u`, 54 new sprites `255..308`; `NGHZ1_SONIC_FRAME_COUNT = 80u`, 11 new golden Super Sonic frames `69..79`; `+10,575 B` Chip 0 ROM, `+287 B` RAM BSS):**
    - Resolved power-up monitor icons: `OBJ_SPR_ITEM_MAG_SHIELD` (`255u`, `706 v5`, PAL 5 blue) and `OBJ_SPR_ITEM_INVINC` (`256u`, `706 v6`, PAL 3) complete all 6 distinct monitor icons alongside green PAL 7 Normal Shield (`17u`, `45u`).
    - X-Zone prop: `OBJ_SPR_Z7_FALL_BLOCK` (`257u`, `aid 574`, native 16x24, 6 cells).
    - Boss X1 Egg Wrecker (`258..266`): body (12c), Eggman cockpit (6c), mount (2c), 4 chain links (4x1c), wrecking ball (9c), thrust (1c). Peak priority OAM is `34/36` cells.
    - Boss X2 Egg Drillster (`267..274`): body (12c), Eggman cockpit (4c), drill (4c), 4 wheels (4x4c). Peak priority OAM is `36/36` cells.
    - Boss X3 Egg X (`275..289`): body (12c), Eggman cockpit (4c), rotary shield halves (2x4c), grapple hand (6c), up to 4 drawn arm rings (4x1c) or 4 beam orbs / 2 bombs. Peak priority OAM is `34/36` cells.
    - Super Sonic (`SN_FRAME_SUPER_FLY0..3` `69..72`, `SN_FRAME_SUPER_FAST0..3` `73..76`, `SN_FRAME_SUPER_HURT` `77`, `SN_FRAME_SUPER_TRANS0..1` `78..79`, `20..25` cells/frame, max `11/16` scanline sprites) and dash VFX (`OBJ_SPR_SUPER_DASH_0`/`1`, `OBJ_SPR_SUPER_SPARKLE`).
    - Extra Boss Super Egg Robo (`293..308`): torso (`293..294`, decoded from canonical 8bpp `action_char8.bin` `aid 666`, scaled to 24x28, 11/10c), head (6c), fists/arms (6c), arm joints (1c), legs (4c), ring/trap capsules (2/4/1c), ground laser (3c), eye charge (1c), and rocks (4/1/1c). Peak priority OAM is `33/36` cells (`torso(11) + head(6) + front arm(6) + leg(4) + back arm(6)` or `torso(11) + head(6) + front arm(6) + 2*leg(8) + 2*joint(2)`), verified by `test_z7_regression.c`.

## Boss Parity Audit (Zones 1-7 + Extra Boss) Presentation Notes
- **Simulation parity across all 10 bosses (Tier A GBA SA1 Europe oracle):** Boss 1 (`sn_boss_z1.c`), Boss 2 (`sn_boss_z2.c`), Boss 3 (`sn_boss_z3.c`), Boss 4 (`sn_boss_z4.c`), Boss 5 (`sn_boss_z5.c`), Boss 6 (`sn_boss_z6.c`), Boss X1/X2/X3 (`sn_boss_z7.c`), and Extra Boss Super Egg Robo (`sn_boss_xtra.c`) are gated against live GBA `gTasks` RAM (`boss_hp`, `boss_state`, `boss_x`, `boss_y`) across all 56 traces (`tools/gba_oracle/run_trace.py`, `tests/trace/pc_trace.c`, `src/ngpc/sn_trace_runner.c`, 0 mismatches on PC and NGPC `ares-v131`).
- **DV-010 OAM presentation caps while preserving full SA1 simulation pools:**
  - Boss 1: 5 arm segments (`32/36` cells).
  - Boss 3: off-screen pipes outside the 160x120 NGPC view are culled while all 8 pipes simulate in SA1's 280x200 world chamber (`<= 33/36` cells).
  - Boss 4: all 8 FIFO icicles simulate in physics at retail ceiling `y=1632` (with `+26` visual draw Y alignment for the centered NGPC spider sprite), while K2GE draws at most the 2 nearest on-screen icicles (`34/36` cells max).
  - Boss 6: all 8 laser projectile slots (`SN_B6_MAX_PROJS = 8u`) simulate in physics while off-screen bridge segments are culled to keep peak combat OAM within `<= 36` cells; upside-down Eggman cockpit (`body_var == 3`) is V-flipped (`0x02u`).
  - Extra Boss Super Egg Robo: all 16 rock slots (`SN_XTRA_ROCKS = 16u`) simulate in physics with unconditional SA1 PRNG advancement while K2GE caps drawn rocks to 6 after priority boss parts and Super Sonic's dash aura; fists draw at the `+23 px` hitbox center and ground lasers draw rising upward from the lunar floor.
- **DV-010/DV-011 K2GE Dual-BG Giant Super Egg Robo (MS4):**
  - On NGPC K2GE, The Moon Zone (`SN_ACT_Z7_2`) renders the Earth and smooth scrolling lunar floor together on `SCR2` (`z7_moon`, 64 tiles, zero HBlank interrupts, with rows 24..31 cleared to pure space black so vertical camera pan never wraps floor tiles onto the sky) and renders the full connected 1:1 retail Super Egg Robo body (head `aid 665`, 8bpp torso `aid 666`, thighs/boots `aid 667 v0..v3`, shins `aid 668 v0..v1`, and hip bearing `aid 669`, composited in `tools/extract_boss_xtra_bg.py` -> `build/gen_assets/boss_xtra_scr1.{h,c}`, `72x112 px`, `102/255` VRAM tiles, `16` SCR1 palettes, `2,140 B` in Chip 1 `f_const2`) on `SCR1` using hardware `HW_SCR1_OFS_X/Y` scroll and VBlank `HW_PAL_SCR1` hurt-flash palette swaps.
  - Removing static head/torso/leg OAM sprites drops boss priority OAM from `33` cells to `4..12` cells (keeping only articulated fists, elbow joints, eye charge orb, ground lasers, rocks, and capsules in OAM, freeing >= 20 OAM sprites for Super Sonic and hazards).
  - Presentation-only `SN_BV_MOON_FRAMING` (`src/core/sn_camera.c`) frames Super Sonic (>= 14 px margin) and the SCR1 Giant Super Egg Robo simultaneously inside `160x120` without touching virtual `SnCamera` simulation state (`0` trace diffs on `scen_boss_xtra` and `scen_moon_super`).



