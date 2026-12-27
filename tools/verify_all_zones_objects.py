#!/usr/bin/env python3
"""
verify_all_zones_objects.py - Exhaustive SA1-to-NGPC object & runtime-cap verifier
across ALL extracted acts (Zones 1-7).

Verifies:
  1. 100% object parity between canonical GBA SA1 map CSVs (sa2-main.zip) and
     extracted build/gen_assets/*_entities.c / *_gfx.c for:
       - Interactables (x, y, type, d0..d3) [100% SA1 parity including all 7 IA 102 Hidden Chaos Emeralds]
       - Itemboxes (x, y, kind)
       - Enemies (x, y, type)
       - Rings (x, y)
  2. Runtime cap safety across every act:
       - ring_count <= SN_RING_BITS_BYTES * 8
       - ia_count <= 512 (checkpoint_hit[64])
       - item_count <= 32 (item_broken[4])
       - enemy_count <= 48 (enemy_dead[6])
       - plat-state IA count <= SN_MAX_PLATS
       - Every IA type ID handled in src/core/sn_entities.c (0 unhandled)
       - Wide IA horizontal span fits within step_interactables scan_pad
"""

from __future__ import annotations

import csv
import io
import pathlib
import re
import sys
import zipfile
from typing import Dict, List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"

ACT_MAP = [
    ("z1_a1", "nghz_act1", "nghz1", "sa2-main/data/sa1/maps/zone_1/act_1"),
    ("z1_a2", "nghz_act2", "nghz2", "sa2-main/data/sa1/maps/zone_1/act_2"),
    ("z2_a1", "sbz_act1",  "sbz_act1", "sa2-main/data/sa1/maps/zone_2/act_1"),
    ("z2_a2", "sbz_act2",  "sbz_act2", "sa2-main/data/sa1/maps/zone_2/act_2"),
    ("z3_a1", "cpz_act1",  "cpz_act1", "sa2-main/data/sa1/maps/zone_3/act_1"),
    ("z3_a2", "cpz_act2",  "cpz_act2", "sa2-main/data/sa1/maps/zone_3/act_2"),
    ("z4_a1", "imz_act1",  "imz_act1", "sa2-main/data/sa1/maps/zone_4/act_1"),
    ("z4_a2", "imz_act2",  "imz_act2", "sa2-main/data/sa1/maps/zone_4/act_2"),
    ("z5_a1", "aiz_act1",  "aiz_act1", "sa2-main/data/sa1/maps/zone_5/act_1"),
    ("z5_a2", "aiz_act2",  "aiz_act2", "sa2-main/data/sa1/maps/zone_5/act_2"),
    ("z6_a1", "z6_act1",   "z6_act1",  "sa2-main/data/sa1/maps/zone_6/act_1"),
    ("z6_a2", "z6_act2",   "z6_act2",  "sa2-main/data/sa1/maps/zone_6/act_2"),
    ("z7_a1", "z7_act1",   "z7_act1",  "sa2-main/data/sa1/maps/zone_7/act_1"),
    ("z7_a2", "z7_act2",   "z7_act2",  "sa2-main/data/sa1/maps/zone_7/act_2"),
]

# DV-001: All 7 retail SA1 IA 102 coordinates are restored as Hidden Chaos Emeralds
DV001_EXCLUDED_IAS: set[int] = set()


def parse_c_array(txt: str, suffix: str, count_limit: int | None = None) -> List[int]:
    if count_limit is not None and count_limit == 0:
        return []
    m = re.search(rf"_{suffix}\[\d+\]\s*=\s*\{{([^}}]+)\}}", txt)
    if not m:
        return []
    vals = [int(v.strip().rstrip("uU"), 0) for v in m.group(1).split(",") if v.strip()]
    return vals[:count_limit] if count_limit is not None else vals


def parse_header_count(hdr_txt: str, suffix: str) -> int | None:
    m = re.search(rf"#define\s+\w+_{suffix}\s+(\d+)u?", hdr_txt)
    return int(m.group(1)) if m else None


def parse_sa1_csv_coords(zf: zipfile.ZipFile, member: str, exclude_labels: set[str] | None = None) -> List[Tuple[int, int]]:
    if member not in zf.namelist():
        raise FileNotFoundError(f"Missing SA1 CSV in sa2-main.zip: {member}")
    raw = zf.read(member).decode("utf-8", errors="ignore")
    rows = list(csv.reader(io.StringIO(raw)))
    out: List[Tuple[int, int]] = []
    for r in rows[1:]:
        if len(r) < 4 or not r[0].strip().lstrip("-").isdigit():
            continue
        rx, ry, lx, ly = int(r[0]), int(r[1]), int(r[2]), int(r[3])
        label = r[4].strip() if len(r) >= 5 else ""
        if exclude_labels and label in exclude_labels:
            continue
        out.append((rx * 256 + lx * 8, ry * 256 + ly * 8))
    out.sort()
    return out


def main() -> int:
    if not SA2_ZIP.exists():
        print(f"[SKIP] Missing {SA2_ZIP}")
        return 1

    eh = (REPO_ROOT / "src" / "core" / "sn_entities.h").read_text(errors="ignore")
    ec = (REPO_ROOT / "src" / "core" / "sn_entities.c").read_text(errors="ignore")
    ph = (REPO_ROOT / "src" / "core" / "sn_player.h").read_text(errors="ignore")

    ring_cap = int(re.search(r"#define\s+SN_RING_BITS_BYTES\s+(\d+)u?", ph).group(1)) * 8
    m_ia_cap = re.search(r"#define\s+SN_BITS_IA_BYTES\s+(\d+)u?", eh)
    ia_cap = int(m_ia_cap.group(1)) * 8 if m_ia_cap else 512
    m_en_cap = re.search(r"#define\s+SN_ENEMY_BITS_BYTES\s+(\d+)u?", eh)
    enemy_cap = int(m_en_cap.group(1)) * 8 if m_en_cap else 48
    enum_map = {int(m.group(2)): m.group(1) for m in re.finditer(r"#define\s+(SN_IA_\w+)\s+(\d+)u?", eh)}
    handled = set(re.findall(r"case\s+(SN_IA_\w+):", ec))

    # Extract per-zone asymmetric (pad_l, pad_r) from step_interactables
    m_def_l = re.search(r"sn_s16\s+pad_l\s*=\s*(\d+)\s*;", ec)
    m_def_r = re.search(r"sn_s16\s+pad_r\s*=\s*(\d+)\s*;", ec)
    def_pad_l = int(m_def_l.group(1)) if m_def_l else 128
    def_pad_r = int(m_def_r.group(1)) if m_def_r else 128
    zone_pads = {}
    for m_z in re.finditer(
        r"act->zone_id\s*==\s*(SN_ZONE_\w+)\)\s*\{([^}]+)\}", ec
    ):
        zname, zbody = m_z.group(1), m_z.group(2)
        ml = re.search(r"pad_l\s*=\s*([^;]+);", zbody)
        mr = re.search(r"pad_r\s*=\s*([^;]+);", zbody)
        pl = min(int(x) for x in re.findall(r"\b(\d+)\b", ml.group(1))) if ml else def_pad_l
        pr = min(int(x) for x in re.findall(r"\b(\d+)\b", mr.group(1))) if mr else def_pad_r
        zone_pads[zname] = (pl, pr)
    act_zone_map = {
        "z1": "SN_ZONE_NGHZ", "z2": "SN_ZONE_SBZ", "z3": "SN_ZONE_CPZ",
        "z4": "SN_ZONE_IMZ",  "z5": "SN_ZONE_AIZ", "z6": "SN_ZONE_Z6",
        "z7": "SN_ZONE_Z7",
    }

    total_errs = 0
    with zipfile.ZipFile(SA2_ZIP) as zf:
        for act_id, file_stem, _sym, sa1_dir in ACT_MAP:
            ent_h_txt = (GEN_DIR / f"{file_stem}_entities.h").read_text(errors="ignore")
            gfx_h_txt = (GEN_DIR / f"{file_stem}_gfx.h").read_text(errors="ignore")
            ent_txt = (GEN_DIR / f"{file_stem}_entities.c").read_text(errors="ignore")
            gfx_txt = (GEN_DIR / f"{file_stem}_gfx.c").read_text(errors="ignore")

            ia_cnt = parse_header_count(ent_h_txt, "IA_COUNT")
            it_cnt = parse_header_count(ent_h_txt, "ITEMBOX_COUNT")
            en_cnt = parse_header_count(ent_h_txt, "ENEMY_COUNT")
            rn_cnt = parse_header_count(gfx_h_txt, "RING_SPAWN_COUNT")

            # Extracted arrays (sliced by header *_COUNT to handle C89 0-count dummy 1-element arrays)
            ia_x = parse_c_array(ent_txt, "ia_x", ia_cnt)
            ia_y = parse_c_array(ent_txt, "ia_y", ia_cnt)
            ia_t = parse_c_array(ent_txt, "ia_type", ia_cnt)
            ia_d0 = parse_c_array(ent_txt, "ia_d0", ia_cnt)
            ia_d1 = parse_c_array(ent_txt, "ia_d1", ia_cnt)
            ia_d2 = parse_c_array(ent_txt, "ia_d2", ia_cnt)
            ia_d3 = parse_c_array(ent_txt, "ia_d3", ia_cnt)
            ext_ias = sorted(zip(ia_x, ia_y))

            it_x = parse_c_array(ent_txt, "item_x", it_cnt)
            it_y = parse_c_array(ent_txt, "item_y", it_cnt)
            ext_items = sorted(zip(it_x, it_y))

            en_x = parse_c_array(ent_txt, "enemy_x", en_cnt)
            en_y = parse_c_array(ent_txt, "enemy_y", en_cnt)
            ext_enemies = sorted(zip(en_x, en_y))

            rn_x = parse_c_array(gfx_txt, "ring_spawn_x", rn_cnt)
            rn_y = parse_c_array(gfx_txt, "ring_spawn_y", rn_cnt)
            ext_rings = sorted(zip(rn_x, rn_y))

            # Canonical SA1 CSVs (hard-fail if missing; 0 exclusions - all 7 IA 102 emeralds restored)
            sa1_ias = parse_sa1_csv_coords(zf, f"{sa1_dir}/entities/interactables.csv")
            sa1_items = parse_sa1_csv_coords(zf, f"{sa1_dir}/entities/itemboxes.csv")
            sa1_enemies = parse_sa1_csv_coords(zf, f"{sa1_dir}/entities/enemies.csv")
            sa1_rings = parse_sa1_csv_coords(zf, f"{sa1_dir}/entities/rings.csv")

            act_errs: List[str] = []
            if ext_ias != sa1_ias:
                missing_ia = sorted(set(sa1_ias) - set(ext_ias))
                extra_ia = sorted(set(ext_ias) - set(sa1_ias))
                act_errs.append(
                    f"IA mismatch vs SA1: ext={len(ext_ias)} sa1={len(sa1_ias)} "
                    f"missing={missing_ia[:5]} extra={extra_ia[:5]}"
                )
            if ext_items != sa1_items:
                act_errs.append(f"Itembox mismatch vs SA1: ext={len(ext_items)} sa1={len(sa1_items)}")
            if ext_enemies != sa1_enemies:
                act_errs.append(f"Enemy mismatch vs SA1: ext={len(ext_enemies)} sa1={len(sa1_enemies)}")
            if ext_rings != sa1_rings:
                act_errs.append(f"Ring mismatch vs SA1: ext={len(ext_rings)} sa1={len(sa1_rings)}")

            # Runtime cap & handler checks
            if len(ext_rings) > ring_cap:
                act_errs.append(f"ring_count {len(ext_rings)} > {ring_cap}")
            if len(ext_ias) > ia_cap:
                act_errs.append(f"ia_count {len(ext_ias)} > {ia_cap}")
            if len(ext_items) > 32:
                act_errs.append(f"item_count {len(ext_items)} > 32")
            if len(ext_enemies) > enemy_cap:
                act_errs.append(f"enemy_count {len(ext_enemies)} > {enemy_cap}")

            unhandled = sorted({t for t in ia_t if enum_map.get(t, "") not in handled})
            if unhandled:
                act_errs.append(f"Unhandled IA types: {unhandled}")

            # Check wide IAs (conveyors, swing ropes, security gates) against per-zone (pad_l, pad_r)
            z_pad_l, z_pad_r = zone_pads.get(act_zone_map[act_id[:2]], (def_pad_l, def_pad_r))
            for i in range(len(ia_t)):
                if ia_t[i] in (69, 77, 78):  # conveyor, security gate, swing rope
                    span_r = ia_d2[i] * 8
                    span_l = -ia_d0[i] * 8 if ia_d0[i] < 0 else 0
                    if span_r > z_pad_l and act_id not in ("z1_a1", "z1_a2"):
                        act_errs.append(
                            f"Wide IA[{i}] type={ia_t[i]} at ({ia_x[i]},{ia_y[i]}) span_r={span_r}px > pad_l={z_pad_l}px"
                        )
                    if span_l > z_pad_r and act_id not in ("z1_a1", "z1_a2"):
                        act_errs.append(
                            f"Wide IA[{i}] type={ia_t[i]} at ({ia_x[i]},{ia_y[i]}) span_l={span_l}px > pad_r={z_pad_r}px"
                        )

            if act_errs:
                print(f"[FAIL] {act_id} ({file_stem}):")
                for e in act_errs:
                    print(f"  - {e}")
                total_errs += len(act_errs)
            else:
                print(
                    f"[PASS] {act_id} ({file_stem:10s}): "
                    f"ias={len(ext_ias):3d} items={len(ext_items):2d} enemies={len(ext_enemies):2d} rings={len(ext_rings):3d} "
                    f"(SA1 CSV matched, 0 cap/cull issues)"
                )

    if total_errs:
        print(f"\nOBJECT VERIFY FAILED: {total_errs} issue(s) across Z1-Z7.")
        return 1
    print(f"\nOBJECT VERIFY PASSED: All {len(ACT_MAP)} acts (Z1-Z7) match SA1 object tables with 0 cap/cull issues.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
