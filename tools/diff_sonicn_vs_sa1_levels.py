#!/usr/bin/env python3
"""
diff_sonicn_vs_sa1_levels.py - Compare SonicN etcdata.bin collision, metatiles,
tilemaps, and entity layouts against SA1 Europe ROM / sa2-main map data across
Zones 1-7 (all 14 acts).

Outputs:
  build/level_diff/<act>.json   (e.g. z1_a1.json .. z7_a2.json)
  build/level_diff/summary.json

Each JSON records SHA-256 digests for both sources (SonicN etcdata.bin and
Sonic Advance Europe GBA ROM, plus sa2-main.zip) and per-section comparison
metrics (size, byte diffs, differing indices, and ROM presence checks).
"""

from __future__ import annotations

import csv
import hashlib
import io
import json
import pathlib
import sys
import zipfile
from typing import Dict, List, Optional, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "tools"))
import extract_nghz_assets as eng  # noqa: E402

ETCDATA_PATH = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14" / "system" / "apps" / "sonicn" / "etcdata.bin"
SA1_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
OUT_DIR = REPO_ROOT / "build" / "level_diff"

ACTS = [
    {
        "id": "z1_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_1/act_1",
        "w_meta": 136,
        "h_meta": 14,
        "off_hmap": 0x06C700,
        "off_rot": 0x06CD30,
        "off_meta": 0x06CE70,
        "off_front": 0x070210,
        "off_back": 0x070330,
        "off_flags": 0x070590,
        "off_enemies": 0x13C440,
        "off_items": 0x13C590,
        "off_ias": 0x13C630,
        "off_rings": 0x13CA60,
    },
    {
        "id": "z1_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_1/act_2",
        "w_meta": 120,
        "h_meta": 15,
        "off_hmap": 0x078980,
        "off_rot": 0x079030,
        "off_meta": 0x079200,
        "off_front": 0x07C9D0,
        "off_back": 0x07CAD0,
        "off_flags": 0x07CD50,
        "off_enemies": 0x13CE30,
        "off_items": 0x13CF70,
        "off_ias": 0x13D010,
        "off_rings": 0x13D5A0,
    },
    {
        "id": "z2_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_2/act_1",
        "w_meta": 108,
        "h_meta": 16,
        "off_hmap": 0x0850C0,
        "off_rot": 0x0856B0,
        "off_meta": 0x085840,
        "off_front": 0x089DA0,
        "off_back": 0x089EB0,
        "off_flags": 0x08A170,
        "off_enemies": 0x13D9C0,
        "off_items": 0x13DA60,
        "off_ias": 0x13DAE0,
        "off_rings": 0x13DED0,
    },
    {
        "id": "z2_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_2/act_2",
        "w_meta": 94,
        "h_meta": 20,
        "off_hmap": 0x0924D0,
        "off_rot": 0x092AC0,
        "off_meta": 0x092C50,
        "off_front": 0x097EA0,
        "off_back": 0x097FE0,
        "off_flags": 0x0982C0,
        "off_enemies": 0x13E220,
        "off_items": 0x13E2D0,
        "off_ias": 0x13E360,
        "off_rings": 0x13E970,
    },
    {
        "id": "z3_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_3/act_1",
        "w_meta": 74,
        "h_meta": 27,
        "off_hmap": 0x0A05E0,
        "off_rot": 0x0A0BD0,
        "off_meta": 0x0A0DA0,
        "off_front": 0x0A5D10,
        "off_back": 0x0A5DB0,
        "off_flags": 0x0A6190,
        "off_enemies": 0x13EC70,
        "off_items": 0x13ED70,
        "off_ias": 0x13EE20,
        "off_rings": 0x13FAC0,
    },
    {
        "id": "z3_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_3/act_2",
        "w_meta": 80,
        "h_meta": 29,
        "off_hmap": 0x0AE4B0,
        "off_rot": 0x0AEAA0,
        "off_meta": 0x0AEC70,
        "off_front": 0x0B5360,
        "off_back": 0x0B5410,
        "off_flags": 0x0B5890,
        "off_enemies": 0x13FFD0,
        "off_items": 0x140120,
        "off_ias": 0x140220,
        "off_rings": 0x1410F0,
    },
    {
        "id": "z4_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_4/act_1",
        "w_meta": 109,
        "h_meta": 30,
        "off_hmap": 0x0BEB70,
        "off_rot": 0x0BF1E0,
        "off_meta": 0x0BF3F0,
        "off_front": 0x0C8350,
        "off_back": 0x0C8480,
        "off_flags": 0x0C8970,
        "off_enemies": 0x1416B0,
        "off_items": 0x1417A0,
        "off_ias": 0x141880,
        "off_rings": 0x141E70,
    },
    {
        "id": "z4_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_4/act_2",
        "w_meta": 92,
        "h_meta": 26,
        "off_hmap": 0x0D0BA0,
        "off_rot": 0x0D1210,
        "off_meta": 0x0D1420,
        "off_front": 0x0D9D10,
        "off_back": 0x0D9DD0,
        "off_flags": 0x0DA260,
        "off_enemies": 0x142360,
        "off_items": 0x142480,
        "off_ias": 0x142540,
        "off_rings": 0x142B20,
    },
    {
        "id": "z5_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_5/act_1",
        "w_meta": 93,
        "h_meta": 28,
        "off_hmap": 0x0E36A0,
        "off_rot": 0x0E3EB0,
        "off_meta": 0x0E4110,
        "off_front": 0x0EBA10,
        "off_back": 0x0EBAF0,
        "off_flags": 0x0EC010,
        "off_enemies": 0x143030,
        "off_items": 0x143120,
        "off_ias": 0x1431E0,
        "off_rings": 0x143830,
    },
    {
        "id": "z5_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_5/act_2",
        "w_meta": 100,
        "h_meta": 18,
        "off_hmap": 0x0F4250,
        "off_rot": 0x0F4A60,
        "off_meta": 0x0F4CC0,
        "off_front": 0x0FBC30,
        "off_back": 0x0FBCC0,
        "off_flags": 0x0FC030,
        "off_enemies": 0x143BE0,
        "off_items": 0x143CB0,
        "off_ias": 0x143D30,
        "off_rings": 0x144250,
    },
    {
        "id": "z6_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_6/act_1",
        "w_meta": 44,
        "h_meta": 83,
        "off_hmap": 0x104270,
        "off_rot": 0x1046D0,
        "off_meta": 0x104810,
        "off_front": 0x10AD30,
        "off_back": 0x10AEE0,
        "off_flags": 0x10B5E0,
        "off_enemies": 0x1444C0,
        "off_items": 0x144680,
        "off_ias": 0x1447A0,
        "off_rings": 0x145500,
    },
    {
        "id": "z6_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_6/act_2",
        "w_meta": 110,
        "h_meta": 26,
        "off_hmap": 0x1137F0,
        "off_rot": 0x113E50,
        "off_meta": 0x114010,
        "off_front": 0x118D20,
        "off_back": 0x118E00,
        "off_flags": 0x119220,
        "off_enemies": 0x145B10,
        "off_items": 0x145DD0,
        "off_ias": 0x145EC0,
        "off_rings": 0x146FB0,
    },
    {
        "id": "z7_a1",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_7/act_1",
        "w_meta": 40,
        "h_meta": 10,
        "off_hmap": 0x11F910,
        "off_rot": 0x11FA10,
        "off_meta": 0x11FA60,
        "off_front": 0x1207C0,
        "off_back": 0x1207E0,
        "off_flags": 0x120830,
        "off_enemies": 0x147780,
        "off_items": 0x1477C0,
        "off_ias": 0x1477E0,
        "off_rings": 0x1478E0,
    },
    {
        "id": "z7_a2",
        "sa1_dir": "sa2-main/data/sa1/maps/zone_7/act_2",
        "w_meta": 32,
        "h_meta": 3,
        "off_hmap": 0x11AD40,
        "off_rot": 0x11AE00,
        "off_meta": 0x11AE10,
        "off_front": 0x11B6C0,
        "off_back": 0x11B6D0,
        "off_flags": 0x11B700,
        "off_enemies": 0x147730,
        "off_items": 0x147750,
        "off_ias": 0x147760,
        "off_rings": 0x147770,
    },
]


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def diff_bytes(sn_data: bytes, sa1_data: bytes) -> Dict[str, object]:
    n = min(len(sn_data), len(sa1_data))
    diff_count = 0
    first_diffs: List[Dict[str, object]] = []
    for i in range(n):
        if sn_data[i] != sa1_data[i]:
            diff_count += 1
            if len(first_diffs) < 8:
                first_diffs.append({"offset": i, "sonicn": sn_data[i], "sa1": sa1_data[i]})
    tail_len = abs(len(sn_data) - len(sa1_data))
    tail_nonzero = 0
    if tail_len > 0:
        longer = sa1_data if len(sa1_data) > len(sn_data) else sn_data
        tail_nonzero = sum(1 for b in longer[n:] if b != 0)
    return {
        "sonicn_bytes": len(sn_data),
        "sa1_bytes": len(sa1_data),
        "common_bytes": n,
        "diff_bytes": diff_count,
        "size_delta": len(sa1_data) - len(sn_data),
        "tail_nonzero_bytes": tail_nonzero,
        "sonicn_sha256": sha256_bytes(sn_data),
        "sa1_sha256": sha256_bytes(sa1_data),
        "common_bytes_match": (diff_count == 0),
        "first_diffs": first_diffs,
    }


def parse_sa1_entity_csv(txt: str) -> List[Tuple[int, int, str]]:
    """Parse sa2-main headerless entity CSV: first line is Adv2,<KIND>,<gw>,<gh>, rows are rx,ry,lx,ly[,...]."""
    rows = list(csv.reader(io.StringIO(txt)))
    out: List[Tuple[int, int, str]] = []
    for r in rows[1:]:
        if len(r) < 4 or not r[0].strip().lstrip("-").isdigit():
            continue
        rx, ry, lx, ly = int(r[0]), int(r[1]), int(r[2]), int(r[3])
        wx = rx * 256 + lx * 8
        wy = ry * 256 + ly * 8
        label = r[4].strip() if len(r) >= 5 else ""
        out.append((wx, wy, label))
    return out


def parse_sonicn_entities(raw: bytes, kind: str) -> List[Tuple[int, int, bytes]]:
    """
    Parse SonicN LZ-decompressed entity grid using extract_nghz_assets.parse_etc_entity_grid.
    Strides: ring=2, item=3, enemy=7, ia=7.
    """
    stride = {"ring": 2, "item": 3, "enemy": 7, "ia": 7}[kind]
    return eng.parse_etc_entity_grid(raw, stride)


def main() -> int:
    if not ETCDATA_PATH.is_file():
        print(f"[FAIL] Missing SonicN etcdata.bin: {ETCDATA_PATH}", file=sys.stderr)
        return 1
    if not SA1_EU_ROM.is_file():
        print(f"[FAIL] Missing SA1 Europe ROM: {SA1_EU_ROM}", file=sys.stderr)
        return 1
    if not SA2_ZIP.is_file():
        print(f"[FAIL] Missing sa2-main.zip: {SA2_ZIP}", file=sys.stderr)
        return 1

    etc = ETCDATA_PATH.read_bytes()
    rom = SA1_EU_ROM.read_bytes()
    etc_sha = sha256_bytes(etc)
    rom_sha = sha256_bytes(rom)
    zip_sha = sha256_bytes(SA2_ZIP.read_bytes())

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    summary_acts: Dict[str, object] = {}

    with zipfile.ZipFile(SA2_ZIP) as z:
        for act in ACTS:
            act_id = act["id"]
            sa1_dir = act["sa1_dir"]

            # Decompress SonicN sections
            sn_hmap = eng.sn_etc_decomp(etc, act["off_hmap"])
            sn_rot = eng.sn_etc_decomp(etc, act["off_rot"])
            sn_meta = eng.sn_etc_decomp(etc, act["off_meta"])
            sn_front = eng.sn_etc_decomp(etc, act["off_front"])
            sn_back = eng.sn_etc_decomp(etc, act["off_back"])
            sn_flags = eng.sn_etc_decomp(etc, act["off_flags"])

            # Load SA1 decomp map binaries (sourced from sa2-main.zip verified against Europe ROM)
            sa1_hmap = z.read(f"{sa1_dir}/tilemaps/fg/height_map.coll")
            sa1_rot = z.read(f"{sa1_dir}/tilemaps/fg/tile_rot.coll")
            sa1_meta = z.read(f"{sa1_dir}/tilemaps/fg/metatiles.tilemap2")
            sa1_front = z.read(f"{sa1_dir}/tilemaps/fg/map_front.bin")
            sa1_back = z.read(f"{sa1_dir}/tilemaps/fg/map_back.bin")
            sa1_flags = z.read(f"{sa1_dir}/tilemaps/fg/flags.coll")

            sections = {
                "height_map": diff_bytes(sn_hmap, sa1_hmap),
                "tile_rot": diff_bytes(sn_rot, sa1_rot),
                "metatiles": diff_bytes(sn_meta, sa1_meta),
                "map_front": diff_bytes(sn_front, sa1_front),
                "map_back": diff_bytes(sn_back, sa1_back),
                "coll_flags": diff_bytes(sn_flags, sa1_flags),
            }

            # Check direct uncompressed presence inside SA1 Europe ROM for each section
            rom_hits = {}
            for sname, blob in (
                ("height_map", sa1_hmap),
                ("tile_rot", sa1_rot),
                ("metatiles", sa1_meta),
                ("map_front", sa1_front),
                ("map_back", sa1_back),
                ("coll_flags", sa1_flags),
            ):
                idx = rom.find(blob)
                rom_hits[sname] = f"0x{0x08000000 + idx:08X}" if idx >= 0 else None
                sections[sname]["sa1_eu_rom_offset"] = rom_hits[sname]

            # Entity layout count comparisons
            entity_summary: Dict[str, object] = {}
            for label, etc_off, csv_name, kind in (
                ("enemies", act["off_enemies"], "entities/enemies.csv", "enemy"),
                ("itemboxes", act["off_items"], "entities/itemboxes.csv", "item"),
                ("interactables", act["off_ias"], "entities/interactables.csv", "ia"),
                ("rings", act["off_rings"], "entities/rings.csv", "ring"),
            ):
                sn_raw = eng.sn_etc_decomp(etc, etc_off)
                sn_ents = parse_sonicn_entities(sn_raw, kind)
                sa1_rows = parse_sa1_entity_csv(z.read(f"{sa1_dir}/{csv_name}").decode("utf-8"))
                sn_coords = sorted((x, y) for x, y, _ in sn_ents)
                sa1_coords = sorted((x, y) for x, y, _ in sa1_rows)
                entity_summary[label] = {
                    "sonicn_decomp_bytes": len(sn_raw),
                    "sonicn_count": len(sn_ents),
                    "sa1_count": len(sa1_rows),
                    "count_match": (len(sn_ents) == len(sa1_rows)),
                    "coord_list_match": (sn_coords == sa1_coords),
                }

            report = {
                "act": act_id,
                "dimensions_metatiles": {"w": act["w_meta"], "h": act["h_meta"]},
                "sources": {
                    "sonicn_etcdata": {
                        "path": "reference/sonicn/retail_v1.0.14/system/apps/sonicn/etcdata.bin",
                        "sha256": etc_sha,
                    },
                    "sa1_europe_rom": {
                        "path": "reference/sonic_advance/roms/Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba",
                        "sha256": rom_sha,
                    },
                    "sa2_main_zip": {
                        "path": "reference/sonic_advance/sa2-main.zip",
                        "sha256": zip_sha,
                        "act_dir": sa1_dir,
                    },
                },
                "sections": sections,
                "entities": entity_summary,
                "all_common_terrain_match": all(s["common_bytes_match"] for s in sections.values()),
            }

            out_path = OUT_DIR / f"{act_id}.json"
            out_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

            total_diff = sum(s["diff_bytes"] for s in sections.values())
            matched_rom = sum(1 for v in rom_hits.values() if v is not None)
            summary_acts[act_id] = {
                "all_common_terrain_match": report["all_common_terrain_match"],
                "total_common_diff_bytes": total_diff,
                "sa1_eu_rom_uncompressed_hits": f"{matched_rom}/6",
                "entities": {k: {"sn": v["sonicn_count"], "sa1": v["sa1_count"]} for k, v in entity_summary.items()},
            }
            print(
                f"[{act_id}] terrain_match={report['all_common_terrain_match']} "
                f"diff_bytes={total_diff} rom_hits={matched_rom}/6 "
                f"ents=(E:{entity_summary['enemies']['sonicn_count']}/{entity_summary['enemies']['sa1_count']},"
                f"I:{entity_summary['itemboxes']['sonicn_count']}/{entity_summary['itemboxes']['sa1_count']},"
                f"IA:{entity_summary['interactables']['sonicn_count']}/{entity_summary['interactables']['sa1_count']},"
                f"R:{entity_summary['rings']['sonicn_count']}/{entity_summary['rings']['sa1_count']})"
            )

    summary = {
        "sources": {
            "sonicn_etcdata_sha256": etc_sha,
            "sa1_europe_rom_sha256": rom_sha,
            "sa2_main_zip_sha256": zip_sha,
        },
        "acts": summary_acts,
    }
    (OUT_DIR / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"[PASS] diff_sonicn_vs_sa1_levels: wrote {len(ACTS)} act reports + summary.json to {OUT_DIR.relative_to(REPO_ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
