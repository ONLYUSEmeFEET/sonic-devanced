#!/usr/bin/env python3
"""
run_trace.py - Driver for capturing GBA oracle traces (.gbatrace) via mGBA
and verifying Europe vs USA trace equivalence.

Usage:
  python tools/gba_oracle/run_trace.py --rom <rom.gba> --script <in.inputs> --frames 600 --out <out.gbatrace>
  python tools/gba_oracle/run_trace.py --rom <rom.gba> --corpus tests/corpus --out-dir build/traces/gba
  python tools/gba_oracle/run_trace.py --check-regions
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import subprocess
import sys
from typing import Optional

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
DEFAULT_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
DEFAULT_US_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (USA) (En,Ja).gba"
DEFAULT_MGBA_DIR = REPO_ROOT / "tools" / "emulator" / "mgba"
SYMBOLS_JSON = SCRIPT_DIR / "symbols_sa1.json"
TRACE_LUA = SCRIPT_DIR / "trace.lua"
TRACE_DIFF = REPO_ROOT / "tools" / "trace_diff.py"


def find_mgba(explicit: Optional[str]) -> Optional[pathlib.Path]:
    if explicit:
        p = pathlib.Path(explicit)
        return p if p.is_file() else None
    for cand in ("mgba-sdl.exe", "mGBA.exe", "mgba-sdl", "mgba"):
        p = DEFAULT_MGBA_DIR / cand
        if p.is_file():
            return p
    return None


def mgba_supports_cli_script(exe: pathlib.Path) -> bool:
    try:
        res = subprocess.run([str(exe), "--help"], capture_output=True, text=True, timeout=10)
        txt = (res.stdout or "") + (res.stderr or "")
        return "--script" in txt
    except Exception:
        return False


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def run_single(
    mgba_exe: pathlib.Path,
    rom_path: pathlib.Path,
    script_path: pathlib.Path,
    frames: int,
    out_path: pathlib.Path,
    act_id: Optional[int],
) -> int:
    if not mgba_supports_cli_script(mgba_exe):
        gui_exe = mgba_exe.parent / "mGBA.exe"
        gui_hint = gui_exe if gui_exe.is_file() else mgba_exe
        print(
            f"[BLOCKED] Installed mGBA ({mgba_exe}) does not expose a CLI --script flag.\n"
            f"  Official mGBA 0.10.5 embeds Lua 5.4 in the GUI (Tools -> Scripting... -> Load script)\n"
            f"  and does not support headless script execution from the command line.\n"
            f"  To record interactively:\n"
            f"    1. Launch: {gui_hint} \"{rom_path}\"\n"
            f"    2. Set globals in Scripting console: SNTR_INPUTS, SNTR_OUT, SNTR_FRAMES={frames}\n"
            f"    3. Load script: {TRACE_LUA}\n"
            f"  Expected output: {out_path}",
            file=sys.stderr,
        )
        return 3

    out_path.parent.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["SNTR_SYMBOLS_JSON"] = str(SYMBOLS_JSON)
    env["SNTR_INPUTS"] = str(script_path)
    env["SNTR_OUT"] = str(out_path)
    env["SNTR_FRAMES"] = str(frames)
    if act_id is not None:
        env["SNTR_ACT_ID"] = str(act_id)

    cmd = [str(mgba_exe), "--script", str(TRACE_LUA), str(rom_path)]
    print(f"[run_trace] Running: {' '.join(cmd)}")
    res = subprocess.run(cmd, env=env, timeout=max(60, frames // 10 + 30))
    if res.returncode != 0:
        print(f"[FAIL] mGBA exited with code {res.returncode}", file=sys.stderr)
        return res.returncode
    if not out_path.is_file():
        print(f"[FAIL] mGBA finished without creating {out_path}", file=sys.stderr)
        return 1
    print(f"[PASS] Wrote {out_path} ({out_path.stat().st_size} bytes)")
    return 0


def check_regions() -> int:
    print("[check-regions] Checking SA1 Europe vs USA ROM metadata:")
    for label, p in (("Europe", DEFAULT_EU_ROM), ("USA", DEFAULT_US_ROM)):
        if not p.is_file():
            print(f"  {label}: MISSING ({p})")
            return 2
        raw = p.read_bytes()
        title = raw[0xA0:0xAC].decode("ascii", errors="replace").rstrip("\x00")
        code = raw[0xAC:0xB0].decode("ascii", errors="replace")
        maker = raw[0xB0:0xB2].decode("ascii", errors="replace")
        ver = raw[0xBC]
        print(f"  {label}: title={title!r} code={code} maker={maker} rev={ver} size={len(raw)} sha256={sha256_file(p)}")

    eu_dir = REPO_ROOT / "build" / "traces" / "gba_eu"
    us_dir = REPO_ROOT / "build" / "traces" / "gba_us"
    if not eu_dir.is_dir() or not us_dir.is_dir():
        print(
            "[check-regions] Trace directories build/traces/gba_eu and build/traces/gba_us not populated yet.\n"
            "  Cannot certify Europe vs USA runtime trace equivalence without recorded .gbatrace files."
        )
        return 3
    res = subprocess.run([sys.executable, str(TRACE_DIFF), "--corpus-a", str(eu_dir), "--corpus-b", str(us_dir)])
    return res.returncode


def main() -> int:
    ap = argparse.ArgumentParser(description="Capture Sonic Advance GBA oracle traces via mGBA.")
    ap.add_argument("--rom", default=str(DEFAULT_EU_ROM), help="Path to SA1 GBA ROM")
    ap.add_argument("--script", default=None, help="Path to .inputs script")
    ap.add_argument("--frames", type=int, default=600, help="Frames to capture")
    ap.add_argument("--out", default=None, help="Output .gbatrace path")
    ap.add_argument("--corpus", default=None, help="Directory of *.inputs scripts")
    ap.add_argument("--out-dir", default=str(REPO_ROOT / "build" / "traces" / "gba"), help="Output directory for --corpus")
    ap.add_argument("--act-id", type=int, default=None, help="Optional act_id override")
    ap.add_argument("--mgba-exe", default=None, help="Explicit path to mGBA executable")
    ap.add_argument("--check-regions", action="store_true", help="Compare Europe vs USA ROM metadata and traces")
    args = ap.parse_args()

    if args.check_regions:
        return check_regions()

    if not SYMBOLS_JSON.is_file():
        print(f"[FAIL] Missing {SYMBOLS_JSON}; run python tools/gba_oracle/gen_symbols.py", file=sys.stderr)
        return 1
    if not TRACE_LUA.is_file():
        print(f"[FAIL] Missing {TRACE_LUA}", file=sys.stderr)
        return 1

    # Verify symbol provenance loads cleanly
    syms = json.loads(SYMBOLS_JSON.read_text(encoding="utf-8"))
    if "gPlayer" not in syms.get("symbols", {}):
        print(f"[FAIL] {SYMBOLS_JSON} missing gPlayer", file=sys.stderr)
        return 1

    mgba_exe = find_mgba(args.mgba_exe)
    if mgba_exe is None:
        print(
            "[BLOCKED] mGBA is not installed in tools/emulator/mgba/.\n"
            "  Run: powershell -NoProfile -ExecutionPolicy Bypass -File tools/setup_toolchain.ps1 -InstallMgba",
            file=sys.stderr,
        )
        return 2

    rom_path = pathlib.Path(args.rom)
    if not rom_path.is_file():
        print(f"[FAIL] ROM not found: {rom_path}", file=sys.stderr)
        return 1

    if args.corpus:
        cdir = pathlib.Path(args.corpus)
        scripts = sorted(cdir.glob("*.inputs"))
        if not scripts:
            print(f"[FAIL] No .inputs files found in {cdir}", file=sys.stderr)
            return 1
        out_dir = pathlib.Path(args.out_dir)
        for sp in scripts:
            out_p = out_dir / (sp.stem + ".gbatrace")
            rc = run_single(mgba_exe, rom_path, sp, args.frames, out_p, args.act_id)
            if rc != 0:
                return rc
        return 0

    if not args.script or not args.out:
        ap.error("Specify either --check-regions, --corpus DIR, or both --script and --out.")
    return run_single(mgba_exe, rom_path, pathlib.Path(args.script), args.frames, pathlib.Path(args.out), args.act_id)


if __name__ == "__main__":
    sys.exit(main())
