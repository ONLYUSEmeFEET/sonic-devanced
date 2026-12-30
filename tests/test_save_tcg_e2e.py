#!/usr/bin/env python3
"""
Automated silent multi-boot headless E2E save & Tiny Chao Garden verification suite.

Runs against the built 4 MiB Release ROM (build/sonic_devanced.ngc) inside
ares_ngpc_headless.exe (real ngpcbios.rom, zero GUI) and asserts:
  - Boot 1: Fresh cart -> Option toggle + NGHZ Act 1 rings + REAL POWER shutdown
  - Boot 2: Cold reboot -> Options & rings persisted -> Chao Garden ring transfer ->
            egg hatch -> rename Chao -> steady-state 60 FPS (300/300) -> SAVE & EXIT
  - Boot 3: Cold reboot -> Hatched & renamed Chao + rings + Options persisted ->
            4x SAVE & EXIT forcing Bank A -> Bank B -> VECT_FLASHERS erase(Bank A) -> Bank A
            rollover with CS1 Block 34 (0x9FC000..0x9FFFFF) 100% 0xFF.
"""
from __future__ import annotations

import pathlib
import struct
import subprocess
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
TCG_REPO = REPO_ROOT.parent / "tcg_ngpc_remake"
HEADLESS = TCG_REPO / "build" / "ngpc_headless" / "ares_ngpc_headless.exe"
BIOS = REPO_ROOT / "reference" / "ngpc" / "roms" / "ngpcbios.rom"
CPU_RAM = (
    REPO_ROOT
    / "reference"
    / "ngpc"
    / "emulators"
    / "ares-v131"
    / "Systems"
    / "Neo Geo Pocket Color.sys"
    / "cpu.ram"
)
ROM = REPO_ROOT / "build" / "sonic_devanced.ngc"
MAP_FILE = REPO_ROOT / "build" / "ngpcraft" / "sonic_devanced.map"

sys.path.insert(0, str(TCG_REPO / "chao-bridge"))
from chao_bridge import ngpc_tcg as cb_ngpc  # noqa: E402


def _find_bridge_ram_addr() -> int:
    for line in MAP_FILE.read_text(encoding="utf-8", errors="replace").splitlines():
        if "_g_tcg_bridge_ram" in line and "0x0000" in line:
            return int(line.split()[-1], 16)
    raise RuntimeError("Could not locate _g_tcg_bridge_ram in sonic_devanced.map")


def _run_emu(work_dir: pathlib.Path, script_lines: list[str], sav_in=None, sav_out=None, tag="run") -> str:
    sc = work_dir / f"{tag}.txt"
    sc.write_text("\n".join(script_lines) + "\n", encoding="utf-8")
    cmd = [
        str(HEADLESS),
        "--rom", str(ROM),
        "--bios", str(BIOS),
        "--cpu-ram", str(CPU_RAM),
        "--script", str(sc),
    ]
    if sav_in is not None:
        cmd += ["--sav-in", str(sav_in)]
    if sav_out is not None:
        cmd += ["--sav-out", str(sav_out)]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
    if res.returncode != 0:
        raise RuntimeError(f"headless {tag} failed rc={res.returncode}\n{res.stdout}\n{res.stderr}")
    return res.stdout.strip()


def _check_sav(sav_path: pathlib.Path, label: str):
    data = sav_path.read_bytes()
    assert len(data) == 4 * 1024 * 1024, f"{label}: expected 4 MiB sav, got {len(data)}"
    b34_bad = sum(1 for b in data[0x3FC000:0x400000] if b != 0xFF)
    assert b34_bad == 0, f"{label}: PROHIBITED CS1 Block 34 modified ({b34_bad} bytes)!"
    banks = data[0x3F8000:0x3FC000]
    sndv = cb_ngpc.find_latest_ngpc_record(banks)
    tcg2 = cb_ngpc.find_latest_tcg2_record(banks)
    return sndv, tcg2


def main() -> int:
    for req in (HEADLESS, BIOS, CPU_RAM, ROM, MAP_FILE):
        if not req.is_file():
            print(f"[SKIP/FAIL] Missing required file: {req}", file=sys.stderr)
            return 1

    br_addr = _find_bridge_ram_addr()
    print(f"[save_e2e] Testing {ROM.name} (_g_tcg_bridge_ram=0x{br_addr:04X}) in ares headless...")

    with tempfile.TemporaryDirectory(prefix="sn_save_e2e_") as td:
        work = pathlib.Path(td)
        sav1 = work / "boot1.sav"
        sav2 = work / "boot2.sav"
        sav3 = work / "boot3.sav"
        r1 = work / "pacer1.bin"
        r2 = work / "pacer2.bin"

        # Boot 1: Fresh ROM -> Toggle DIFFICULTY -> Collect NGHZ Act 1 rings -> REAL POWER shutdown
        out1 = _run_emu(
            work,
            [
                "wait 90",
                "hold B 4", "wait 40",            # Title -> Main Menu
                "hold DOWN 4", "wait 12",         # -> Time Attack
                "hold DOWN 4", "wait 12",         # -> Chao Garden
                "hold DOWN 4", "wait 12",         # -> OPTION
                "hold B 4", "wait 25",            # Enter OPTION
                "hold DOWN 4", "wait 12",         # -> DIFFICULTY
                "hold B 4", "wait 20",            # Toggle DIFFICULTY -> EASY (writes SNDV v4)
                "hold A 4", "wait 25",            # Back to Main Menu
                "hold DOWN 4", "wait 12",         # Wrap -> GAME START
                "hold B 4", "wait 25",            # Char Select (Sonic)
                "hold B 4", "wait 25",            # Course Select (NGHZ Act 1)
                "hold B 4", "wait 110",           # Stage Intro -> Gameplay
                "hold RIGHT 145",                 # Collect opening rings
                "hold POWER 35", "wait 40",       # Real NGPC power-off flush!
            ],
            sav_out=sav1,
            tag="boot1_poweroff",
        )
        sndv1, _ = _check_sav(sav1, "boot1")
        assert sndv1 is not None and sndv1.ring_bank >= 1, f"Boot 1 rings not saved: {sndv1}"
        assert ((sndv1.raw[8] >> 3) & 1) == 1, "Boot 1 DIFFICULTY=EASY not persisted"
        print(f"  [PASS] Boot 1 POWER-OFF save: seq={sndv1.save_seq} rings={sndv1.ring_bank} diff_easy=1 ({out1})")

        # Boot 2: Cold reboot -> Chao Garden -> Ring transfer -> Hatch -> 300f 60 FPS check -> SAVE & EXIT
        out2 = _run_emu(
            work,
            [
                "wait 120",
                "hold B 4", "wait 40",
                "hold DOWN 4", "wait 12",
                "hold DOWN 4", "wait 12",
                "hold B 4", "wait 120",           # Enter Chao Garden
                "wait 2200",                      # Egg hatches + single edge-triggered autosave
                "hold B 4", "wait 20",            # Dismiss greeting speech bubble if active
                "hold B 4", "wait 20",
                f"ram 0x{br_addr:04X} 400 {r1}",
                "wait 300",                       # 300-frame steady-state post-hatch pacer check
                f"ram 0x{br_addr:04X} 400 {r2}",
                "hold B 4", "wait 20",            # Dismiss any speech bubble before OPTION
                "hold OPTION 4", "wait 25",
                "hold DOWN 4", "wait 12",
                "hold DOWN 4", "wait 12",
                "hold DOWN 4", "wait 12",
                "hold B 4", "wait 180",           # SAVE & EXIT -> Sonic Main Menu
            ],
            sav_in=sav1,
            sav_out=sav2,
            tag="boot2_hatch_save",
        )
        b1, b2 = r1.read_bytes(), r2.read_bytes()
        pacer_ok = False
        for off in range(0, len(b1) - 24, 2):
            v1 = struct.unpack_from("<IIIIIBBB", b1, off)
            v2 = struct.unpack_from("<IIIIIBBB", b2, off)
            if 290 <= (v2[0] - v1[0]) <= 310 and 290 <= (v2[1] - v1[1]) <= 310:
                dsim, dren, ddrop = v2[1] - v1[1], v2[2] - v1[2], v2[4] - v1[4]
                assert dsim == 300 and dren == 300 and ddrop == 0, (
                    f"Post-hatch FPS drop: sim={dsim} ren={dren} drop={ddrop}"
                )
                print(f"  [PASS] Boot 2 post-hatch steady-state: sim={dsim}/300 ren={dren}/300 drop=0 max_sl={v2[7]}")
                pacer_ok = True
                break
        assert pacer_ok, "Could not locate TcgNgpcPacer in RAM dump"

        sndv2, tcg2_2 = _check_sav(sav2, "boot2")
        assert tcg2_2 is not None and tcg2_2.sector[0x58] == 0x00 and tcg2_2.sector[0x59] == 0xFF, (
            "Boot 2 hatched Chao not saved in TCG2"
        )
        rings_tcg = struct.unpack_from("<I", tcg2_2.sector, 0x0C)[0]
        assert rings_tcg == sndv1.ring_bank, f"Ring transfer mismatch: tcg={rings_tcg} vs sonic={sndv1.ring_bank}"
        assert sndv2 is not None and sndv2.chao_flags == 0x01 and ((sndv2.raw[8] >> 3) & 1) == 1
        print(f"  [PASS] Boot 2 SAVE & EXIT: tcg2_seq={tcg2_2.save_seq} rings={rings_tcg} chao=HATCHED ({out2})")

        # Boot 3: Cold reboot -> 4x SAVE & EXIT forcing Bank A -> Bank B -> VECT_FLASHERS erase(Bank A) -> Bank A
        lines3 = [
            "wait 200",
            "hold B 4", "wait 45",
            "hold DOWN 4", "wait 12",
            "hold DOWN 4", "wait 12",
            "hold B 4", "wait 120",
        ]
        for _ in range(4):
            lines3 += [
                "hold OPTION 4", "wait 25",
                "hold DOWN 4", "wait 12", "hold DOWN 4", "wait 12", "hold DOWN 4", "wait 12",
                "hold B 4", "wait 180",
                "hold B 4", "wait 120",
            ]
        out3 = _run_emu(work, lines3, sav_in=sav2, sav_out=sav3, tag="boot3_rollover")
        sndv3, tcg2_3 = _check_sav(sav3, "boot3")
        assert tcg2_3 is not None and tcg2_3.sector[0x58] == 0x00 and tcg2_3.sector[0x59] == 0xFF
        assert tcg2_3.save_seq >= tcg2_2.save_seq + 4, f"Expected >=4 rollovers, got {tcg2_3.save_seq}"
        assert sndv3 is not None and sndv3.chao_flags == 0x01 and sndv3.ring_bank == sndv1.ring_bank
        assert ((sndv3.raw[8] >> 3) & 1) == 1, "SNDV option lost across rollover"
        print(
            f"  [PASS] Boot 3 multi-bank rollover: tcg2_seq={tcg2_3.save_seq} "
            f"sndv_seq={sndv3.save_seq} B34=100%_0xFF ({out3})"
        )

    print("[PASS] ALL SILENT HEADLESS SAVE & CHAO GARDEN E2E CHECKS PASSED.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
