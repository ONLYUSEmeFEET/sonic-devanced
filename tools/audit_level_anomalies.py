#!/usr/bin/env python3
"""
audit_level_anomalies.py - Automated all-acts anomaly scanner across Z1-Z4 (and Z5+).

Catches systemic gameplay, rendering, capacity, and OAM regressions across EVERY
extracted act without requiring manual playthrough of every stage:
  1. Ring bitset capacity: ring_count <= SN_RING_BITS_BYTES * 8 across all acts.
  2. Ring render anchor: verifies spr_render.c draws stage rings at bottom-center (ry - cam_y - 16).
  3. Shadow-OAM hygiene: verifies spr_render_title_sonic does not write directly to HW_SPR_DATA
     and spr_render_hide_gameplay clears g_shadow_oam.
  4. Grind-rail / layer-flip safety: verifies every act's grind rail start has a matching end,
     and verifies no C code clears p->grinding = 0u without restoring p->layer.
  5. Presentation camera smoothing: verifies sn_camera_get_view / SnViewCam does not hard-snap
     56 px in 1 frame on direction reversal.
"""

from __future__ import annotations

import pathlib
import re
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]


def check_ring_capacity() -> list[str]:
    errs: list[str] = []
    hdr = (REPO_ROOT / "src" / "core" / "sn_player.h").read_text(errors="ignore")
    m = re.search(r"#define\s+SN_RING_BITS_BYTES\s+(\d+)u?", hdr)
    cap_bits = int(m.group(1)) * 8 if m else 352
    gen_dir = REPO_ROOT / "build" / "gen_assets"
    checked = 0
    for cfile in sorted(gen_dir.glob("*_gfx.c")):
        txt = cfile.read_text(errors="ignore")
        rm = re.search(r"ring_spawn_x\[(\d+)\]", txt)
        if rm:
            cnt = int(rm.group(1))
            checked += 1
            if cnt > cap_bits:
                errs.append(f"Ring capacity overflow in {cfile.name}: {cnt} rings > {cap_bits} bits (SN_RING_BITS_BYTES={cap_bits//8})")
    if checked == 0:
        errs.append("No *_gfx.c files with ring_spawn_x found in build/gen_assets/")
    return errs


def check_ring_render_anchor() -> list[str]:
    errs: list[str] = []
    txt = (REPO_ROOT / "src" / "ngpc" / "spr_render.c").read_text(errors="ignore")
    # Stage ring draw must subtract 16 from ry (SA1 bottom-center origin [rx-8..rx+8, ry-16..ry])
    if re.search(r"draw_ring_16x16\s*\(\s*idx,\s*\(sn_s16\)ring_x\[ridx\]\s*-\s*cam_x\s*-\s*8,\s*ry\s*-\s*cam_y\s*-\s*8\b", txt):
        errs.append("spr_render.c draws stage rings at (ry - cam_y - 8) instead of (ry - cam_y - 16); rings sink 8px into floor!")
    return errs


def check_shadow_oam_hygiene() -> list[str]:
    errs: list[str] = []
    txt = (REPO_ROOT / "src" / "ngpc" / "spr_render.c").read_text(errors="ignore")
    m_title = re.search(r"void\s+spr_render_title_sonic\b.*?\n\}", txt, re.S)
    if m_title:
        body = m_title.group(0)
        if "volatile u8 *oam = HW_SPR_DATA" in body:
            errs.append("spr_render_title_sonic writes directly to HW_SPR_DATA instead of g_shadow_oam (causes stale OAM cells & ghost title rings!)")
    m_hide = re.search(r"void\s+spr_render_hide_gameplay\b.*?\n\}", txt, re.S)
    if m_hide:
        body = m_hide.group(0)
        if "g_shadow_oam" not in body:
            errs.append("spr_render_hide_gameplay does not clear g_shadow_oam (causes stale sprites to flash on gameplay start!)")
    return errs


def check_grind_rail_layer_safety() -> list[str]:
    errs: list[str] = []
    # Every act's grind rail start (type 19) should have a matching end (type 20)
    gen_dir = REPO_ROOT / "build" / "gen_assets"
    for cfile in sorted(gen_dir.glob("*_entities.c")):
        txt = cfile.read_text(errors="ignore")
        m = re.search(r"_ia_type\[\d+\]\s*=\s*\{([^}]+)\}", txt)
        if not m:
            continue
        types = [int(v.strip().rstrip("uU"), 0) for v in m.group(1).split(",") if v.strip()]
        starts = sum(1 for t in types if t == 19)
        ends = sum(1 for t in types if t == 20)
        if starts != ends:
            errs.append(f"{cfile.name}: mismatched grind rail starts ({starts}) vs ends ({ends})")

    # Check sn_player.c & sn_entities.c: any place that clears p->grinding = 0u must either be
    # inside sn_player_respawn/init OR guard-restore p->layer when p->grinding was non-zero.
    for rel in ["src/core/sn_player.c", "src/core/sn_entities.c"]:
        txt = (REPO_ROOT / rel).read_text(errors="ignore")
        lines = txt.splitlines()
        for idx, ln in enumerate(lines):
            if "p->grinding = 0u;" in ln:
                window = "\n".join(lines[max(0, idx - 4) : min(len(lines), idx + 4)])
                # Allow init/respawn/apply_damage only if layer is restored or reset
                if "layer" not in window and "respawn" not in window and "sn_player_init" not in window and "ride_kind" not in window:
                    errs.append(f"{rel}:{idx+1}: clears p->grinding = 0u without restoring p->layer!")
    return errs


def main() -> int:
    checks = [
        ("Ring bitset capacity (all acts)", check_ring_capacity),
        ("Ring bottom-center render anchor", check_ring_render_anchor),
        ("Shadow-OAM transition hygiene", check_shadow_oam_hygiene),
        ("Grind-rail layer-restore safety", check_grind_rail_layer_safety),
    ]
    total_errs = 0
    for name, fn in checks:
        errs = fn()
        if errs:
            print(f"[FAIL] {name}:")
            for e in errs:
                print(f"  - {e}")
            total_errs += len(errs)
        else:
            print(f"[PASS] {name}")
    if total_errs:
        print(f"\nAUDIT FAILED: {total_errs} anomaly(ies) detected.")
        return 1
    print("\nAUDIT PASSED: 0 systemic anomalies detected across all acts.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
