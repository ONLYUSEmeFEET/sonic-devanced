#!/usr/bin/env python3
"""
gen_internals.py - Generate docs/internals.md from build/sonicn_retail_v1.0.14.elf.e32map.json
and manifests/canonical_sonicn_v1.0.14.sha256.
"""

import collections
import json
import os
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAP_PATH = os.path.join(REPO_ROOT, "build", "sonicn_retail_v1.0.14.elf.e32map.json")
MANIFEST_PATH = os.path.join(REPO_ROOT, "manifests", "canonical_sonicn_v1.0.14.sha256")
OUT_PATH = os.path.join(REPO_ROOT, "docs", "internals.md")


def load_manifest_hashes():
    hashes = {}
    if os.path.isfile(MANIFEST_PATH):
        with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
            for line in f:
                s = line.strip()
                if not s or s.startswith("#"):
                    continue
                parts = s.split(None, 1)
                if len(parts) == 2:
                    hashes[parts[1].strip()] = parts[0].lower()
    return hashes


def main():
    if not os.path.isfile(MAP_PATH):
        print(f"ERROR: run tools/inspect_retail.cmd first to generate {MAP_PATH}", file=sys.stderr)
        return 1

    m = json.load(open(MAP_PATH, "r", encoding="utf-8"))
    hashes = load_manifest_hashes()
    h = m["header"]
    imps = m["imports"]
    thunks = m["thunks"]
    app_sha = hashes.get("system/apps/sonicn/sonicn.app", "(run retail_manifest.py)")

    by_dll = collections.OrderedDict()
    for imp in imps:
        by_dll.setdefault(imp["dll"], []).append(imp)

    lines = []
    lines.append("# SonicN Retail v1.0.14 Binary Atlas (Internals)")
    lines.append("")
    lines.append("Generated automatically by `tools/gen_internals.py` from `build/sonicn_retail_v1.0.14.elf.e32map.json`.")
    lines.append("")
    lines.append("## 1. Canonical Binary Identity")
    lines.append("")
    lines.append("| Field | Value |")
    lines.append("|---|---|")
    lines.append(f"| Canonical E32 | `system/apps/sonicn/sonicn.app` (Retail v1.0.14) |")
    lines.append(f"| SHA-256 | `{app_sha}` |")
    lines.append(f"| UID1 / UID2 / UID3 | `0x{h['uid1']:08X}` / `0x{h['uid2']:08X}` / `0x{h['uid3']:08X}` |")
    lines.append(f"| CPU / Flags / Tools | `0x{h['cpu']:04X}` (ARMv4/ARMI) / `0x{h['flags']:08X}` / `0x{h['tools_version']:08X}` |")
    lines.append(f"| Image Base | `0x{h['code_base']:08X}` |")
    lines.append(f"| `.text` Size / Total Code Size | `0x{h['text_sz']:X}` / `0x{h['code_sz']:X}` bytes |")
    lines.append(f"| E32 File Offset Formula | `{m['va_to_e32_file_offset_formula']}` |")
    lines.append(f"| Export 1 (`NewApplication`) | `0x{m['exports'][0]['va']:08X}` |")
    lines.append(f"| DLL Imports / Resolved | {len(imps)} total across {h['dll_ref_cnt']} DLL blocks ({sum(1 for x in imps if x['mangled'])}/{len(imps)} resolved via Symbian 6.1 SDK) |")
    lines.append(f"| ARM IAT Thunks Matched | {len(thunks)} / {len(imps)} |")
    lines.append("")
    lines.append("## 2. Verified Subsystem Addresses (Retail v1.0.14)")
    lines.append("")
    lines.append("| Virtual Address | Subsystem | Ground-Truth Notes |")
    lines.append("|---|---|---|")
    lines.append("| `0x10000018`-`0x10000440` | Symbian `CFbsBitmap` / `CFbsBitGc` setup | Creates 12-bit RGB444 (`EColor4K`, mode `0xA`) framebuffers |")
    lines.append("| `0x10003248` | Display mode scaler (`switch(mode)`) | Mode 0 (`0x1000326C`) LetterBox 3/4 scale `180x120` (clipped `176x120` at `Y=44`, 44 px bars); Mode 1 (`0x10003B54`) unscaled crop `176x160` at `Y=24`; Mode 2 (`0x10003CC4`) 3/4 X + unscaled Y `176x160` at `Y=24`; Mode 3 (`0x10003F44`) unscaled top-left menu blit |")
    lines.append("| `0x10004498` | Display buffer clear | Clears `176x208` N-Gage framebuffer (stride `0x200` bytes) |")
    lines.append("| `0x10004544` | Virtual GBA PPU frame composer | Reads virtual `DISPCNT`, `BG0CNT`-`BG3CNT`, `BG0HOFS/VOFS`-`BG3HOFS/VOFS`, `BLDCNT`, `BLDALPHA`, `BLDY` |")
    lines.append("| `0x100047C8` | Priority compositor (`prio 3..0`) | Renders regular BGs (`0x10004C08`), affine BGs (`0x10004EB0`), and OBJs (`0x10004F60`), then invokes `0x100078A8` |")
    lines.append("| `0x100078A8` | RGB444 brightness/fade post-pass | Applies fade table across 240 visible pixels per row (`stride = 0x200`) |")
    lines.append("| `0x10016090`-`0x100163B0` | AppView & bitmap fade helper | Loads `images.mbm`, allocates 12-bit `EColor4K` surfaces, handles RGB444 fade |")
    lines.append("| `0x100163BC` | `export_ord_1` (`NewApplication`) | Primary Symbian application factory entry point |")
    lines.append("| `0x100163FC` | `CSonicNAppUi::ConstructL` | Checks `User::Language()`, invokes `NOKIAFC`, allocates `CSonicNAppView` (`0x86920` bytes) at `[AppUi + 0x60]` (`vtable = 0x1014EF88`) |")
    lines.append("| `0x100165BC` | `NOKIAFC` call site | Calls `NOKIAFC[101f8a5b].DLL` ordinal 1 (retail MMC check) |")
    lines.append("| `0x10016990` | `CSonicNAppView::ConstructL` | Initializes window, `CPeriodic`, virtual GBA memory banks, and `images.mbm` |")
    lines.append("| `0x100170D8` | `CPeriodic` tick callback | Drives frame update (`0x10017260` -> `0x100172D4` / `0x100180C0`) |")
    lines.append("| `0x10018328`, `0x10018420` | `CWindowGc` screen blitters | Blits LetterBox top/bottom borders and `176x208` frame via `[SystemGc + 0xC4]` |")
    lines.append("| `0x100188C8` | `CSonicNAppView::OfferKeyEventL` | Maps Symbian scan codes (`0x0E`-`0x11` D-pad, `0x35`/`0x37` A/B, `0x31`/`0x33` L/R, `0xA4`/`0xA5` Start/Select, `0x7F` `#` mode toggle, `0x30` `'0'` mute) |")
    lines.append("| `0x100EB2C4` | Audio stream initialization | Calls `MEDIACLIENTAUDIOSTREAM` ordinal 2 (`CMdaAudioOutputStream::NewLegacyL`) |")
    lines.append("")
    lines.append("## 3. Retail Import Summary by DLL")
    lines.append("")
    lines.append("| DLL | Imports | SDK Resolved | Notes |")
    lines.append("|---|---:|---:|---|")
    notes_map = {
        "BITGDI": "Ord 170 is N-Gage S60 1.2 extension (CFbsBitmapDevice::NewL)",
        "CONE": "Ord 318 is N-Gage S60 1.2 extension (CCoeControl)",
        "FBSCLI": "Ord 156 is N-Gage S60 1.2 extension (CFbsBitmap::Load)",
        "MEDIACLIENTAUDIOSTREAM": "Ord 2 confirmed as CMdaAudioOutputStream::NewLegacyL (epoc6)",
        "NOKIAFC": "Ord 1 is N-Gage retail MMC/license check",
    }
    for dll, items in by_dll.items():
        stem = items[0]["dll_stem"]
        rc = sum(1 for x in items if x["mangled"])
        note = notes_map.get(stem, "All ordinals resolved from Symbian 6.1 S60 1.2 SDK")
        lines.append(f"| `{dll}` | {len(items)} | {rc} | {note} |")
    lines.append("")
    lines.append("## 4. Canonical Retail Data Files")
    lines.append("")
    lines.append("| File | Role |")
    lines.append("|---|---|")
    lines.append("| `system/apps/sonicn/sonicn.app` | Main ARMv4T Symbian E32 executable (code + GBA engine data) |")
    lines.append("| `system/apps/sonicn/action_char4.bin` | 4bpp 8x8 tile bank (sprites and background tiles) |")
    lines.append("| `system/apps/sonicn/action_char8.bin` | 8bpp 8x8 tile bank (256-color tiles) |")
    lines.append("| `system/apps/sonicn/etcdata.bin` | BGR555 palettes, tilemaps, metatile chunks, collision/object tables |")
    lines.append("| `system/apps/sonicn/snd000.bin`-`snd007.bin`, `snd099.bin` | `KCMA` N-Gage audio banks |")
    lines.append("| `system/apps/sonicn/images.mbm`, `volume.mbm` | Symbian multi-bitmap UI assets |")
    lines.append("")
    lines.append("## 5. Complete Import & IAT Map (233 Entries)")
    lines.append("")
    lines.append("| Idx | IAT VA | DLL | Ord | Resolved Symbol |")
    lines.append("|---:|---|---|---:|---|")
    for imp in imps:
        sym = imp["demangled"] or imp["mangled"] or "(N-Gage extension / unresolved)"
        sym = sym.replace("|", "\\|")
        lines.append(f"| {imp['iat_index']} | `0x{imp['iat_va']:08X}` | `{imp['dll_stem']}` | {imp['ordinal']} | `{sym}` |")
    lines.append("")

    with open(OUT_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"Wrote {OUT_PATH} ({len(lines)} lines)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
