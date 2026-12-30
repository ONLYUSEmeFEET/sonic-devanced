param(
    [string]$Version = "v1.0",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$RepoRoot = Split-Path -Parent $PSScriptRoot
$RelDir   = Join-Path $RepoRoot "build\release"
$RhdnDir  = Join-Path $RelDir "rhdn"
New-Item -ItemType Directory -Path $RelDir -Force | Out-Null

if (-not $SkipBuild) {
    Write-Host "=== 1. Building Clean Release 4 MiB ROM (SN_DEBUG_BUILD=0, SN_TRACE_BUILD=0) ==="
    & (Join-Path $PSScriptRoot "build.ps1") -Size 4M
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

$CfgPath = Join-Path $RepoRoot "build\sn_build_config.h"
$CfgText = Get-Content -Raw $CfgPath
if ($CfgText -notmatch "SN_DEBUG_BUILD 0" -or $CfgText -notmatch "SN_TRACE_BUILD 0") {
    throw "Refusing to package release: build\sn_build_config.h is not a clean Release config!"
}

Write-Host "=== 2. Building & Verifying Release BPS v1 Patch ==="
$BpsName = "sonic_devanced_$Version.bps"
$BpsPath = Join-Path $RelDir $BpsName
& python (Join-Path $PSScriptRoot "make_bps.py") --out $BpsPath --verify
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "=== 3. Staging Clean Public Release ZIP (Release Patch Only, No Debug Patch) ==="
$PatchStage = Join-Path $RelDir "stage_patch"
if (Test-Path $PatchStage) { Remove-Item $PatchStage -Recurse -Force }
New-Item -ItemType Directory -Path $PatchStage -Force | Out-Null

Copy-Item $BpsPath $PatchStage
Copy-Item (Join-Path $RepoRoot "README.md") $PatchStage
Copy-Item (Join-Path $RepoRoot "LICENSE") $PatchStage

$PatchZip = Join-Path $RelDir "Sonic_Devanced_${Version}_patch.zip"
if (Test-Path $PatchZip) { Remove-Item $PatchZip -Force }
Compress-Archive -Path "$PatchStage\*" -DestinationPath $PatchZip

$BpsHash = (Get-FileHash $BpsPath -Algorithm SHA256).Hash.ToLowerInvariant()
$ZipHash = (Get-FileHash $PatchZip -Algorithm SHA256).Hash.ToLowerInvariant()
$BpsSize = (Get-Item $BpsPath).Length
$ZipSize = (Get-Item $PatchZip).Length

Write-Host "=== 4. Writing GitHub Release Notes Draft ==="
$NotesPath = Join-Path $RelDir "RELEASE_NOTES_${Version}.md"
$Notes = @"
# Sonic Devanced $Version

First public release of **Sonic Devanced**, a Neo Geo Pocket Color backport of *Sonic Advance* in SonicN's 160x120 LetterBox framing with the full integrated Tiny Chao Garden.

*AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.*

## Highlights

- **All 7 Zones + The Moon Zone:** Neo Green Hill through X-Zone, all 10 bosses, plus The Moon Zone extra boss when playing as Sonic with all 7 Chaos Emeralds.
- **All 4 Playable Characters:** Sonic, Tails, Knuckles, and Amy unlocked from the start with full GBA movesets and 6-color sprites.
- **Integrated Tiny Chao Garden:** Accessible directly from the Main Menu with shared ring transfers from Sonic acts, egg hatching, shop, stats, 95-symbol naming, toys, and both minigames.
- **Chao Bridge Support:** Move or copy Chao and unhatched eggs between Sonic Devanced, GBA Tiny Chao Garden, Sega Dreamcast, Nintendo GameCube, and PC Steam (SA2/SADX) using **[Chao Bridge](https://github.com/ONLYUSEmeFEET/chao-bridge/releases)**.
- **Reliable Flash Saving:** Automatic flash saving across RetroArch (Beetle NeoPop / mednafen_ngp), Ares, NgpCraftEmulator, and real NGPC flashcarts.
- **Time Attack, Options, & Endings:** 12-stage Time Attack records, Sound Test (31 tracks), Normal/Easy difficulty, button swap, and character-specific Normal and True Endings.

## How to Apply

No copyrighted ROMs are included. You need your own clean dump of ``Sonic The Hedgehog - Pocket Adventure (World).ngc`` (``CRC32: 356F0849``).

1. Download ``Sonic_Devanced_${Version}_patch.zip`` and extract ``$BpsName``.
2. Patch your base ROM with [RomPatcher.js](https://www.marcrobledo.com/RomPatcher.js/) or [Floating IPS (Flips)](https://www.romhacking.net/utilities/1040/).
3. Play in **RetroArch (mednafen_ngp / Beetle NeoPop)**, **Ares**, **NgpCraftEmulator**, or on real Neo Geo Pocket Color hardware with a flashcart.

*Note: This public release includes only the standard playable patch (no debug patch).*

## Verification Checksums

| File | Size | SHA-256 |
| :--- | ---: | :--- |
| ``$BpsName`` | $BpsSize B | ``$BpsHash`` |
| ``Sonic_Devanced_${Version}_patch.zip`` | $ZipSize B | ``$ZipHash`` |
"@
Set-Content -Path $NotesPath -Value $Notes -Encoding UTF8

Write-Host "=== 5. Building ROMhacking.net Submission Bundle (build\release\rhdn) ==="
if (Test-Path $RhdnDir) { Remove-Item $RhdnDir -Recurse -Force }
New-Item -ItemType Directory -Path "$RhdnDir\stage", "$RhdnDir\screenshots" -Force | Out-Null

$RhdnReadme = @"
Sonic Devanced ($Version)
Neo Geo Pocket Color Backport of Sonic Advance

Created by ONLYUSEmeFEET (AJ Ryan)
AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.

ABOUT
-----
Sonic Devanced brings Sonic Advance to the Neo Geo Pocket Color in SonicN's 160x120
LetterBox framing. It includes all 7 zones plus The Moon Zone, all 4 playable characters
(Sonic, Tails, Knuckles, and Amy), Time Attack, Normal and True Endings, T6W28 PSG audio,
and the full integrated Tiny Chao Garden.

WHAT'S INCLUDED
---------------
- All 7 Zones + The Moon Zone (Neo Green Hill through X-Zone, all 10 bosses, plus Extra Boss)
- All 4 playable characters unlocked from the start with full movesets and 6-color sprites
- 7 Direct Hidden Chaos Emeralds placed in the original Special Spring alcoves
- Integrated Tiny Chao Garden with shared ring transfer from Sonic acts, egg hatching,
  rotating fruit and toy shop, Chao stats, 95-symbol naming, and RPS + Memory Match minigames
- 12-stage Time Attack, Sound Test (31 tracks), Normal/Easy difficulty, Time Limit and BGM
  toggles, A/B jump swap, and character-specific Normal and True Endings
- Compatible with Chao Bridge (https://github.com/ONLYUSEmeFEET/chao-bridge) to move or copy
  Chao and eggs between Sonic Devanced, GBA Tiny Chao Garden, Sega Dreamcast, Nintendo
  GameCube, and PC Steam (SA2/SADX)

BASE ROM (NO-INTRO VERIFIED)
----------------------------
File:   Sonic The Hedgehog - Pocket Adventure (World).ngc
Size:   2,097,152 bytes (2 MB)
CRC32:  356F0849
MD5:    B8A899AE2B0F1DFA0DB5417DE745A51E
SHA-1:  3FE15D4374C4CA073AA0393FCFCAD0055BD345AB

HOW TO PATCH
------------
1. Open RomPatcher.js (https://www.marcrobledo.com/RomPatcher.js/) or Floating IPS (Flips).
2. Select your clean Sonic The Hedgehog - Pocket Adventure (World).ngc base ROM.
3. Select $BpsName as the patch file and save the patched 4 MB .ngc ROM.
4. Play in RetroArch (Beetle NeoPop / mednafen_ngp), Ares, NgpCraftEmulator, or on real
   Neo Geo Pocket Color hardware via a flashcart.

CONTROLS
--------
- D-Pad:  Move / Crouch / Look (Stages) | Move Hand Cursor (Chao Garden)
- B:      Jump / Midair Ability (default B-JMP) | Confirm | Pick Up / Pet (Chao Garden)
- A:      Attack / Trick | Back / Cancel | Open Chao Stats (Chao Garden)
- OPTION: Pause Menu (Score, Emeralds, Options) | Garden Menu (Chao Garden)

LINKS
-----
- Project & Source: https://github.com/ONLYUSEmeFEET/sonic-devanced
- Chao Bridge App:  https://github.com/ONLYUSEmeFEET/chao-bridge
"@
Set-Content -Path "$RhdnDir\stage\README.txt" -Value $RhdnReadme -Encoding UTF8
Copy-Item $BpsPath "$RhdnDir\stage\"
Copy-Item (Join-Path $RepoRoot "LICENSE") "$RhdnDir\stage\"

$RhdnZip = Join-Path $RhdnDir "Sonic_Devanced_${Version}_rhdn.zip"
Compress-Archive -Path "$RhdnDir\stage\*" -DestinationPath $RhdnZip
Remove-Item "$RhdnDir\stage" -Recurse -Force

# Copy native 1x (160x152) screenshots for RHDN upload
Copy-Item (Join-Path $RepoRoot "docs\screenshots\*.png") "$RhdnDir\screenshots\"

$RhdnZipHash = (Get-FileHash $RhdnZip -Algorithm SHA256).Hash.ToLowerInvariant()
$RhdnSubPath = Join-Path $RhdnDir "RHDN_SUBMISSION.md"
$RhdnSub = @"
# ROMhacking.net Submission Draft: Sonic Devanced $Version

Copy-paste the fields below into the ROMhacking.net **Submit Hack** form.

## Form Fields

- **Hack Title:** ``Sonic Devanced``
- **Category:** ``Complete``
- **Platform:** ``Neo Geo Pocket Color``
- **Original Game:** ``Sonic The Hedgehog - Pocket Adventure``
- **Version:** ``$Version``
- **Author:** ``ONLYUSEmeFEET (AJ Ryan)``
- **Patch Format:** ``BPS`` (``$BpsName``, ``$BpsSize`` bytes)
- **Genre:** ``Platforming``
- **Project Page:** ``https://github.com/ONLYUSEmeFEET/sonic-devanced``
- **Companion Tool (Chao Bridge):** ``https://github.com/ONLYUSEmeFEET/chao-bridge``

## ROM Information (No-Intro Verified)

- **Clean ROM:** ``Sonic The Hedgehog - Pocket Adventure (World).ngc``
- **File Size:** ``2,097,152 bytes`` (2 MB)
- **CRC32:** ``356F0849``
- **MD5:** ``B8A899AE2B0F1DFA0DB5417DE745A51E``
- **SHA-1:** ``3FE15D4374C4CA073AA0393FCFCAD0055BD345AB``

## Description (Ready to Paste)

Sonic Devanced is a Neo Geo Pocket Color backport of Sonic Advance, presented in SonicN's 160x120 LetterBox framing. It brings all 7 zones plus The Moon Zone, all 4 playable characters, Time Attack, Normal and True Endings, T6W28 PSG audio, and the full integrated Tiny Chao Garden to Neo Geo Pocket Color as a BPS patch applied to Sonic The Hedgehog - Pocket Adventure.

AI Disclosure: Developed with AI assistance from Gemini 4 (Gemini 4 Neon) in Google Antigravity.

Key Features:
- All 7 Zones + The Moon Zone: Play from Neo Green Hill Zone through X-Zone, including all 10 bosses and the Extra Boss in The Moon Zone.
- All 4 Playable Characters: Sonic, Tails, Knuckles, and Amy are unlocked from the start with their full GBA movesets and 6-color sprites.
- Direct Hidden Chaos Emeralds: All 7 Chaos Emeralds sit in the original Special Spring alcoves across Zones 1-6. Touch one and clear the act to bank it.
- Integrated Tiny Chao Garden: Launch the full Tiny Chao Garden straight from the Main Menu. Rings collected across Sonic acts transfer directly into the garden, alongside egg hatching, the fruit and toy shop, stats, 95-symbol naming, and the Rock-Paper-Scissors and Memory Match minigames.
- Chao Bridge Compatible: Move or copy your Chao and unhatched eggs between Sonic Devanced, GBA Tiny Chao Garden, Sega Dreamcast, Nintendo GameCube, and PC Steam (SA2/SADX) using our companion Chao Bridge app (https://github.com/ONLYUSEmeFEET/chao-bridge).
- Time Attack, Options, and Endings: 12-stage Time Attack records, Sound Test (31 tracks), Normal/Easy difficulty, Time Limit and BGM toggles, A/B jump swap, and character-specific Normal and True Endings.
- Reliable Flash Saving: Works across RetroArch (Beetle NeoPop / mednafen_ngp), Ares, NgpCraftEmulator, and real Neo Geo Pocket Color flashcarts.

## Native 1x (160x152) Screenshots to Upload

All screenshots in ``screenshots/`` are verified native 1x hardware-resolution PNGs (``160x152``):
1. **Title Screen:** ``screenshots/title_screen.png``
2. **Neo Green Hill Zone Act 1:** ``screenshots/shot_nghz_run.png``
3. **Playable Tails in Flight:** ``screenshots/shot_tails_fly.png``
4. **Integrated Tiny Chao Garden:** ``screenshots/shot_chao_garden.png``
5. **Ring Shop & Ring Transfer:** ``screenshots/shot_chao_shop.png``
6. **Character Select (4 Playable Characters):** ``screenshots/shot_char_select.png``

## Bundle Checksum

- ``Sonic_Devanced_${Version}_rhdn.zip`` SHA-256: ``$RhdnZipHash``
"@
Set-Content -Path $RhdnSubPath -Value $RhdnSub -Encoding UTF8

Write-Host "=== 6. Cleanliness Audit (Zero ROMs, Zero Debug Files, Zero AI Workspace Files) ==="
Add-Type -AssemblyName System.IO.Compression.FileSystem
$ForbiddenExt = @('.ngc', '.ngp', '.gba', '.flash', '.ngf', '.srm', '.sav', '.sps', '.xps', '.gci', '.vms', '.vmi', '.dci', '.bin', '.rom', '.bak', '.exe')
$ForbiddenNames = @('AGENTS.md', 'GEMINI.md', 'CHARTER.md', 'CHARTER_TCG.md', 'PROJECT_CONTEXT.md')
foreach ($z in @($PatchZip, $RhdnZip)) {
    $arc = [System.IO.Compression.ZipFile]::OpenRead($z)
    try {
        foreach ($entry in $arc.Entries) {
            $ext = [System.IO.Path]::GetExtension($entry.Name).ToLowerInvariant()
            if ($ForbiddenExt -contains $ext -or $ForbiddenNames -contains $entry.Name -or $entry.Name -match 'debug') {
                throw "FORBIDDEN FILE IN RELEASE ZIP ($z): $($entry.FullName)"
            }
            Write-Host "  + [$(Split-Path -Leaf $z)] $($entry.FullName) ($($entry.Length) B)"
        }
        Write-Host "  CLEAN: $(Split-Path -Leaf $z) ($($arc.Entries.Count) files)"
    } finally {
        $arc.Dispose()
    }
}

Write-Host "RELEASE PACKAGING COMPLETE."
Write-Host "  GitHub ZIP:  $PatchZip"
Write-Host "  Notes:       $NotesPath"
Write-Host "  RHDN Bundle: $RhdnDir"
