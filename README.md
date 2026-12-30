# Sonic Devanced (v1.0)

Sonic Devanced is a Neo Geo Pocket Color backport of *Sonic Advance*, presented in SonicN's 160x120 LetterBox framing. It brings all 7 zones plus The Moon Zone, all 4 playable characters, Time Attack, Normal and True Endings, and the full Tiny Chao Garden to Neo Geo Pocket Color as a BPS patch applied to *Sonic The Hedgehog: Pocket Adventure*.

*AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.*

<p align="center">
  <img src="docs/screenshots/title_screen.png" width="320" alt="Sonic Devanced Title Screen">
</p>

## Screenshots

| Neo Green Hill Zone Act 1 | Playable Tails in Flight |
| :---: | :---: |
| <img src="docs/screenshots/shot_nghz_run.png" width="240" alt="Sonic running through Neo Green Hill Zone Act 1 in 160x120 LetterBox"> | <img src="docs/screenshots/shot_tails_fly.png" width="240" alt="Tails flying over Neo Green Hill Zone palm trees and ocean"> |
| *160x120 LetterBox gameplay at 60 fps* | *All 4 characters playable from the start* |

| Main Menu with Chao Garden | Character Select |
| :---: | :---: |
| <img src="docs/screenshots/shot_main_menu.png" width="240" alt="Sonic Devanced Main Menu showing Game Start, Time Attack, Chao Garden, and Option"> | <img src="docs/screenshots/shot_char_select.png" width="240" alt="Player Select screen featuring Sonic, Tails, Knuckles, and Amy"> |
| *Jump straight into stages, Time Attack, or Chao Garden* | *Sonic, Tails, Knuckles, and Amy unlocked* |

| Integrated Tiny Chao Garden | Ring Shop & Ring Transfer |
| :---: | :---: |
| <img src="docs/screenshots/shot_chao_garden.png" width="240" alt="Hatched Chao inside the integrated Neo Geo Pocket Color Tiny Chao Garden"> | <img src="docs/screenshots/shot_chao_shop.png" width="240" alt="Tiny Chao Garden Ring Shop with fruits, rare pink egg, and trumpet"> |
| *Hatch, raise, name, and play minigames with your Chao* | *Rings collected in Sonic acts transfer directly into the garden* |

## What's Included

- **All 7 Zones + The Moon Zone:** Play from Neo Green Hill Zone through X-Zone, including all 10 bosses and the Extra Boss in The Moon Zone.
- **All 4 Playable Characters:** Sonic, Tails, Knuckles, and Amy are unlocked from the start with their full GBA movesets and 6-color sprites.
- **Direct Hidden Chaos Emeralds:** All 7 Chaos Emeralds sit directly in the original Special Spring alcoves across Zones 1-6. Touch one and clear the act to bank it.
- **Integrated Tiny Chao Garden:** Launch the full Tiny Chao Garden straight from the Main Menu. Rings you earn across Sonic acts transfer directly into your Chao Garden ring bank, alongside egg hatching, the fruit and toy shop, Chao stats, 95-symbol naming, and the Rock-Paper-Scissors and Memory Match minigames.
- **Time Attack, Options, & Endings:** Compete for personal bests across all 12 main stages in Time Attack. Customize difficulty (Normal or Easy), Time Limit, BGM, and jump button mapping in Option, listen to all 31 tracks in Sound Test, and unlock character-specific Normal and True Endings.
- **Neo Geo Pocket Color PSG Audio:** Every stage theme, boss theme, ending theme, and sound effect is arranged for the Neo Geo Pocket Color T6W28 sound chip.
- **Chao Bridge Compatible Saves:** Your flash save works directly with our [Chao Bridge](https://github.com/ONLYUSEmeFEET/chao-bridge) save transporter without disturbing your Sonic story progress or Time Attack records.

## Controls

| Button | Stages | Menus | Tiny Chao Garden |
| :--- | :--- | :--- | :--- |
| **D-Pad** | Move, crouch, look up or down | Move cursor | Move hand cursor |
| **B** | Jump / Midair ability (default `B-JMP`) | Confirm / Select | Pick up, drop, pet, or confirm |
| **A** | Character attack / Trick | Back / Cancel | Back / Open Chao Stats |
| **OPTION** | Pause menu (Score, Emeralds, Options) | Start on Title Screen | Open Garden Menu (Shop, Stats, Name, Save) |

You can swap `A` and `B` (`B-JMP` or `A-JMP`) at any time in **Option** or from the **Pause** menu.

## How to Play

*Note: No copyrighted game files are included in this repository or in release downloads. You need your own legally dumped copy of `Sonic The Hedgehog - Pocket Adventure (World).ngc` (`CRC32: 356F0849`).*

1. Download the latest `Sonic_Devanced_v1.0_patch.zip` from the Releases page and extract `sonic_devanced_v1.0.bps`.
2. Open [RomPatcher.js](https://www.marcrobledo.com/RomPatcher.js/) in your browser or launch [Floating IPS (Flips)](https://www.romhacking.net/utilities/1040/) on desktop.
3. Select your clean `Sonic The Hedgehog - Pocket Adventure (World).ngc` ROM as the base file, select `sonic_devanced_v1.0.bps` as the patch, and save the patched `.ngc` ROM.
4. Load the patched ROM in **RetroArch (`mednafen_ngp` / Beetle NeoPop)**, **Ares**, **NgpCraftEmulator**, or on real Neo Geo Pocket Color hardware via a flashcart.

## Transferring Chao with Chao Bridge

Sonic Devanced pairs directly with our companion **[Chao Bridge](https://github.com/ONLYUSEmeFEET/chao-bridge)** desktop application. Chao Bridge lets you move or copy your Chao and unhatched eggs between:

- **Sonic Devanced** (Neo Geo Pocket Color flash saves)
- **GBA Tiny Chao Garden** (*Sonic Advance 1*, *Sonic Advance 2*, *Sonic Pinball Party*)
- **Sega Dreamcast** (*Sonic Adventure* / *Sonic Adventure 2* VMU)
- **Nintendo GameCube** (*Sonic Adventure 2: Battle* / *Sonic Adventure DX* `.gci`)
- **PC Steam** (*Sonic Adventure 2* / *Sonic Adventure DX*)

Chao Bridge automatically creates timestamped backups before editing any save file and preserves your Sonic Devanced stage unlocks, Chaos Emeralds, options, and Time Attack records. Download `ChaoBridge` from the [Chao Bridge Releases page](https://github.com/ONLYUSEmeFEET/chao-bridge/releases).

## Good to Know

- **Automatic Saving:** Progress and rings save automatically when you clear an act, change settings in Option, choose **SAVE & EXIT** inside the Tiny Chao Garden, or power off the console cleanly.
- **Unlocking The Moon Zone:** Clear X-Zone with all 7 Chaos Emeralds while playing as **Sonic** to enter The Moon Zone and unlock the True Ending. Clearing X-Zone as Tails, Knuckles, or Amy plays their Normal Ending.
- **Public Release Scope:** Public releases include only the standard playable patch (`sonic_devanced_v1.0.bps`) without debug menus or frame-timing overlays.

## Building from Source

Sonic Devanced builds with the open-source MIT-licensed [NgpCraft Toolchain](https://github.com/Tixul/NgpCraft_Toolchain) and Python 3.11+ on Windows. All game assets are extracted locally from your own hashed reference dumps listed in `manifests/`.

```powershell
.\tools\setup_toolchain.cmd
.\tools\build.cmd
python tools\make_bps.py --verify
```

## Technical Details

For the dual-chip cartridge layout, flash save format, SonicN binary atlas, and automated verification commands, see [docs/internals.md](docs/internals.md). Intentional presentation reductions are logged in [docs/divergences.md](docs/divergences.md), and live oracle verification results live in [docs/REIMPL_STATUS.md](docs/REIMPL_STATUS.md).

---

Created by [ONLYUSEmeFEET](https://github.com/ONLYUSEmeFEET) with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity. Licensed under the [MIT License](LICENSE). Original games by Sonic Team, Dimps, SNK, and Sega.
