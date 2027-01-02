# Sonic Devanced (v1.1)

Sonic Devanced brings *Sonic Advance* to the Neo Geo Pocket Color. It includes all 7 zones plus The Moon Zone, all 4 playable characters, Time Attack, Normal and True Endings, and the full Tiny Chao Garden. Designed to pair with [Chao Bridge](https://github.com/ONLYUSEmeFEET/chao-bridge) for Chao transfers.

*AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.*

<p align="center">
  <img src="docs/screenshots/title_screen.png" width="320" alt="Sonic Devanced Title Screen">
</p>

## Screenshots

| Neo Green Hill Zone | Playable Tails |
| :---: | :---: |
| <img src="docs/screenshots/shot_nghz_run.png" width="240" alt="Sonic in Neo Green Hill Zone Act 1"> | <img src="docs/screenshots/shot_tails_fly.png" width="240" alt="Tails flying in Neo Green Hill Zone"> |

| Main Menu | Character Select |
| :---: | :---: |
| <img src="docs/screenshots/shot_main_menu.png" width="240" alt="Sonic Devanced Main Menu"> | <img src="docs/screenshots/shot_char_select.png" width="240" alt="Character Select screen"> |

| Tiny Chao Garden | Ring Shop |
| :---: | :---: |
| <img src="docs/screenshots/shot_chao_garden.png" width="240" alt="Integrated Tiny Chao Garden"> | <img src="docs/screenshots/shot_chao_shop.png" width="240" alt="Tiny Chao Garden Ring Shop"> |

## What's Included

- All 7 zones plus The Moon Zone
- All 4 playable characters (Sonic, Tails, Knuckles, and Amy)
- 7 Hidden Chaos Emeralds placed directly in the original Special Spring alcoves
- Integrated Tiny Chao Garden with shared ring transfer from main stages
- Time Attack, Sound Test, Normal/Easy difficulty, button swap, and Normal and True Endings
- Full T6W28 sound chip audio
- Compatible with [Chao Bridge](https://github.com/ONLYUSEmeFEET/chao-bridge) to move or copy Chao and eggs between Sonic Devanced, GBA Tiny Chao Garden, Sega Dreamcast, Nintendo GameCube, and PC Steam (SA2/SADX)

## Controls

| Button | Stages | Menus | Chao Garden |
| :--- | :--- | :--- | :--- |
| **D-Pad** | Move / Crouch | Move cursor | Move hand |
| **B** | Jump / Air ability | Confirm | Pick up / Pet / Confirm |
| **A** | Attack / Trick | Back | Back / Chao Stats |
| **OPTION** | Pause | Start | Garden Menu |

You can swap `A` and `B` jump/attack in **Option** or the **Pause** menu.

## How to Play

No game files are included. You need your own copy of `Sonic The Hedgehog - Pocket Adventure (World).ngc` (`CRC32: 356F0849`).

1. Grab `Sonic_Devanced_v1.1_patch.zip` from the [Releases page](https://github.com/ONLYUSEmeFEET/sonic-devanced/releases) and extract `sonic_devanced_v1.1.bps`.
2. Patch your base ROM using [RomPatcher.js](https://www.marcrobledo.com/RomPatcher.js/) or [Flips](https://www.romhacking.net/utilities/1040/).
3. Play in RetroArch (Beetle NeoPop), Ares, NgpCraftEmulator, or on real hardware with a flashcart.

## Good to Know

- **Moon Zone:** Beat X-Zone as **Sonic** with all 7 Chaos Emeralds to enter The Moon Zone and get the True Ending.
- **Chao Bridge:** Grab `ChaoBridge` from the [Chao Bridge Releases page](https://github.com/ONLYUSEmeFEET/chao-bridge/releases) to move your Chao between consoles without touching your Sonic progress.

## Building & Technical Details

Builds with the [NgpCraft Toolchain](https://github.com/Tixul/NgpCraft_Toolchain) (`.\tools\setup_toolchain.cmd` then `.\tools\build.cmd`).

For memory maps, save formats, and verification notes, see [docs/internals.md](docs/internals.md), [docs/divergences.md](docs/divergences.md), and [docs/REIMPL_STATUS.md](docs/REIMPL_STATUS.md).

---

Created by [ONLYUSEmeFEET](https://github.com/ONLYUSEmeFEET) (AJ Ryan) with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity. Licensed under the [MIT License](LICENSE).
