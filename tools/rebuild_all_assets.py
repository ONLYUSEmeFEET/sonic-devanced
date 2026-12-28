#!/usr/bin/env python3
"""
rebuild_all_assets.py - Deterministic master rebuild of all generated assets
and provenance audit (Phase 1.1 / TD-07).

Runs all active core-table and build/gen_assets/ generators in dependency order,
then executes tools/provenance.py --audit.
"""

from __future__ import annotations

import argparse
import pathlib
import subprocess
import sys
import time
from typing import Sequence, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent

# Tracked generated headers/sources under src/core/ (5 files)
CORE_TABLE_GENERATORS: Tuple[str, ...] = (
    "tools/extract_sine_table.py",
    "tools/extract_player_tables.py",
    "tools/gen_entity_tables.py",
    "tools/extract_time_bonus.py",
)

# Generated assets under build/gen_assets/ (112 .c/.h + 7 *_manifest.json).
# Order respects module imports:
#   - extract_nghz_assets.py before Z2-Z7, characters, boss_xtra_bg, endings
#   - extract_tails_assets.py before extract_amy_assets.py
#   - extract_sa1_audio.py generates all 5 audio banks (zone1, imz, aiz, z6, z7)
ASSET_GENERATORS: Tuple[str, ...] = (
    "tools/build_z80_drv.py",
    "tools/extract_nghz_assets.py",
    "tools/extract_sbz_assets.py",
    "tools/extract_cpz_assets.py",
    "tools/extract_imz_assets.py",
    "tools/extract_aiz_assets.py",
    "tools/extract_z6_assets.py",
    "tools/extract_z7_assets.py",
    "tools/extract_tails_assets.py",
    "tools/extract_knuckles_assets.py",
    "tools/extract_amy_assets.py",
    "tools/extract_parallax_bg.py",
    "tools/extract_boss_xtra_bg.py",
    "tools/extract_boss_x3_bg.py",
    "tools/extract_title_screen.py",
    "tools/extract_sa1_menus.py",
    "tools/extract_sa1_endings.py",
    "tools/extract_sa1_audio.py",
    "external/tcg_ngpc/tools/extract_tcg_assets.py",
)


def run_step(cmd: Sequence[str], *, dry_run: bool = False) -> int:
    printable = " ".join(cmd)
    if dry_run:
        print(f"[dry-run] {printable}")
        return 0
    print(f"[rebuild] Running: {printable}", flush=True)
    t0 = time.monotonic()
    proc = subprocess.run(cmd, cwd=str(REPO_ROOT))
    dt = time.monotonic() - t0
    if proc.returncode != 0:
        print(
            f"[FAIL] {printable} exited with code {proc.returncode} ({dt:.2f}s)",
            file=sys.stderr,
        )
        return proc.returncode
    print(f"[OK] {printable} ({dt:.2f}s)", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Rebuild all generated assets in deterministic order and run provenance audit."
    )
    ap.add_argument(
        "--skip-core",
        action="store_true",
        help="Skip regenerating tracked src/core/ table files.",
    )
    ap.add_argument(
        "--dry-run",
        action="store_true",
        help="Print commands in execution order without running them.",
    )
    args = ap.parse_args()

    steps = list(ASSET_GENERATORS)
    if not args.skip_core:
        steps = list(CORE_TABLE_GENERATORS) + steps

    rc = run_step([sys.executable, "tools/k2ge_art_standard.py", "--self-test"], dry_run=args.dry_run)
    if rc != 0:
        return rc

    for script in steps:
        rc = run_step([sys.executable, script], dry_run=args.dry_run)
        if rc != 0:
            return rc

    rc = run_step([sys.executable, "tools/provenance.py", "--audit"], dry_run=args.dry_run)
    if rc != 0:
        return rc

    rc = run_step(
        [sys.executable, "tools/sprite_studio.py", "--apply-overrides"],
        dry_run=args.dry_run,
    )
    if rc != 0:
        return rc

    return run_step(
        [sys.executable, "tools/audit_art_pipeline.py", "--metrics-only"],
        dry_run=args.dry_run,
    )


if __name__ == "__main__":
    raise SystemExit(main())
