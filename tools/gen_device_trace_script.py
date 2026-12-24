#!/usr/bin/env python3
"""
gen_device_trace_script.py - Embed .inputs trace scripts into a ROM header
(build/gen_trace_corpus.h) for the SN_TRACE_BUILD NGPC device trace gate.

Matches the .inputs parser in tests/trace/pc_trace.c.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
from typing import List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent

# Canonical SNTR button bit positions (matches pc_trace.c and trace_format.py)
BTN_MAP = {
    "A": 1 << 0,
    "B": 1 << 1,
    "SELECT": 1 << 2,
    "SEL": 1 << 2,
    "START": 1 << 3,
    "RIGHT": 1 << 4,
    "LEFT": 1 << 5,
    "UP": 1 << 6,
    "DOWN": 1 << 7,
    "R": 1 << 8,
    "L": 1 << 9,
}

CHIP1_DIR_BYTES = 4096
CHIP1_TRACE_MAX = 0xC0000        # 0x930000..0x9EFFFF (above Tails/Knux/Z7 Chip 1 ROM data, leave top 64 KB for save + margin)
CHIP1_BATCH_TARGET = 0x98000     # ~608 KB target per batch so each ares-v131 run finishes well within 120s timeout
SNTR_HDR_SIZE = 24
SNTD_V2_REC_BASE = 54            # 46B fixed payload + 8B DV tag (compact SNTD v2; +8B per active obj slot)
SNTD_V2_SLOT_RESERVE = 65536     # conservative reserve for scattered-ring frames across corpus
MAX_CASES_PER_BATCH = 64


def parse_btns(tok: str) -> int:
    m = 0
    for part in tok.split("+"):
        p = part.strip().upper()
        if p in BTN_MAP:
            m |= BTN_MAP[p]
    return m


def parse_inputs(path: pathlib.Path, max_frames: int | None = None) -> dict:
    cfg = {
        "name": path.stem[:23],
        "act_id": 0,
        "char_id": 0,
        "frames": 300,
        "has_warp_x": 0,
        "has_warp_y": 0,
        "warp_x": 0,
        "warp_y": 0,
        "init_rings": 0,
        "hurt_frame": -1,
        "segs": [],
    }
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        s = raw.strip()
        if not s:
            continue
        if s.startswith("#"):
            for key, field in (
                ("act=", "act_id"),
                ("char=", "char_id"),
                ("frames=", "frames"),
                ("init_rings=", "init_rings"),
                ("rings=", "init_rings"),
                ("hurt_frame=", "hurt_frame"),
            ):
                m = re.search(rf"{re.escape(key)}(-?\d+)", s)
                if m:
                    cfg[field] = int(m.group(1))
            mx = re.search(r"warp_x=(-?\d+)", s)
            if mx:
                cfg["has_warp_x"] = 1
                cfg["warp_x"] = int(mx.group(1))
            my = re.search(r"warp_y=(-?\d+)", s)
            if my:
                cfg["has_warp_y"] = 1
                cfg["warp_y"] = int(my.group(1))
            continue
        for tok in s.split(","):
            t = tok.strip()
            if not t:
                continue
            m2 = re.match(r"^(\d+)-(\d+):([A-Za-z+]+)$", t)
            if m2:
                a, b, btns = int(m2.group(1)), int(m2.group(2)), m2.group(3)
                cfg["segs"].append((a, b, parse_btns(btns)))
                continue
            m1 = re.match(r"^(\d+):([A-Za-z+]+)$", t)
            if m1:
                a, btns = int(m1.group(1)), m1.group(2)
                cfg["segs"].append((a, a + 2, parse_btns(btns)))
    if max_frames is not None and cfg["frames"] > max_frames:
        cfg["frames"] = max_frames
    return cfg


def est_batch_flash(cases: List[dict]) -> int:
    total = CHIP1_DIR_BYTES + SNTD_V2_SLOT_RESERVE
    for c in cases:
        total += SNTR_HDR_SIZE + c["frames"] * SNTD_V2_REC_BASE
    return total


def partition_batches(all_cases: List[dict]) -> List[List[dict]]:
    if len(all_cases) <= MAX_CASES_PER_BATCH and est_batch_flash(all_cases) <= CHIP1_BATCH_TARGET:
        return [all_cases]
    batches: List[List[dict]] = []
    cur: List[dict] = []
    for c in all_cases:
        single_sz = est_batch_flash([c])
        if single_sz > CHIP1_TRACE_MAX:
            raise ValueError(f"Single case {c['name']} ({single_sz:,d} B) exceeds Chip 1 limit {CHIP1_TRACE_MAX:,d} B")
        if cur and (len(cur) >= MAX_CASES_PER_BATCH or est_batch_flash(cur + [c]) > CHIP1_BATCH_TARGET):
            batches.append(cur)
            cur = [c]
        else:
            cur.append(c)
    if cur:
        batches.append(cur)
    return batches


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate build/gen_trace_corpus.h for SN_TRACE_BUILD.")
    ap.add_argument("--corpus", type=pathlib.Path, default=REPO_ROOT / "tests" / "corpus")
    ap.add_argument("--script", type=pathlib.Path, default=None, help="Embed a single .inputs script instead of corpus")
    ap.add_argument("--max-frames", type=int, default=None, help="Optional cap on frames per case")
    ap.add_argument("--batch", type=int, default=None, help="0-based batch index for multi-batch device trace runs")
    ap.add_argument("--print-batch-count", action="store_true", help="Print number of batches required and exit")
    ap.add_argument("--out", type=pathlib.Path, default=REPO_ROOT / "build" / "gen_trace_corpus.h")
    args = ap.parse_args()

    if args.script is not None:
        paths = [args.script]
    else:
        paths = sorted(args.corpus.glob("*.inputs"))
    if not paths:
        print(f"[FAIL] No .inputs scripts found in {args.corpus}", file=sys.stderr)
        return 1

    all_cases = [parse_inputs(p, args.max_frames) for p in paths]
    try:
        batches = partition_batches(all_cases)
    except ValueError as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1

    if args.print_batch_count:
        print(len(batches))
        return 0

    if args.batch is not None:
        if args.batch < 0 or args.batch >= len(batches):
            print(f"[FAIL] Batch index {args.batch} out of range (0..{len(batches) - 1})", file=sys.stderr)
            return 1
        cases = batches[args.batch]
        batch_label = f" [batch {args.batch + 1}/{len(batches)}]"
    else:
        if len(batches) > 1:
            print(
                f"[FAIL] Corpus ({len(all_cases)} cases, {est_batch_flash(all_cases):,d} B) exceeds single-batch Chip 1 limit "
                f"{CHIP1_TRACE_MAX:,d} B; pass --batch 0..{len(batches) - 1} ({len(batches)} batches)",
                file=sys.stderr,
            )
            return 1
        cases = batches[0]
        batch_label = ""

    total_flash = est_batch_flash(cases)

    segs_flat: List[Tuple[int, int, int]] = []
    case_lines: List[str] = []
    for c in cases:
        seg_off = len(segs_flat)
        segs_flat.extend(c["segs"])
        case_lines.append(
            f'    {{ "{c["name"]}", {c["act_id"]}u, {c["char_id"]}u, {c["frames"]}u, '
            f'{c["has_warp_x"]}u, {c["has_warp_y"]}u, '
            f'{c["warp_x"]}, {c["warp_y"]}, '
            f'{c["init_rings"]}u, {c["hurt_frame"]}, '
            f'{seg_off}u, {len(c["segs"])}u }},'
        )

    if not segs_flat:
        segs_flat.append((0, 0, 0))

    lines = [
        "/* Auto-generated by tools/gen_device_trace_script.py - do not commit */",
        "#ifndef GEN_TRACE_CORPUS_H",
        "#define GEN_TRACE_CORPUS_H",
        "",
        f"#define SN_TRACE_CASE_COUNT {len(cases)}u",
        f"#define SN_TRACE_TOTAL_EST_BYTES {total_flash}UL",
        "",
        "typedef struct SnTraceSeg {",
        "    sn_u16 start;",
        "    sn_u16 end;",
        "    sn_u16 mask;",
        "} SnTraceSeg;",
        "",
        "typedef struct SnTraceCase {",
        "    const char *name;",
        "    sn_u8  act_id;",
        "    sn_u8  char_id;",
        "    sn_u16 frames;",
        "    sn_u8  has_warp_x;",
        "    sn_u8  has_warp_y;",
        "    sn_s16 warp_x;",
        "    sn_s16 warp_y;",
        "    sn_u16 init_rings;",
        "    sn_s16 hurt_frame;",
        "    sn_u16 seg_off;",
        "    sn_u16 seg_count;",
        "} SnTraceCase;",
        "",
        f"static const SnTraceSeg g_trace_segs[{len(segs_flat)}] = {{",
    ]
    for a, b, m in segs_flat:
        lines.append(f"    {{ {a}u, {b}u, 0x{m:04X}u }},")
    lines.extend(
        [
            "};",
            "",
            f"static const SnTraceCase g_trace_cases[{len(cases)}] = {{",
            *case_lines,
            "};",
            "",
            "#endif /* GEN_TRACE_CORPUS_H */",
            "",
        ]
    )

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"[gen_device_trace] Wrote {args.out}{batch_label}: {len(cases)} cases, {len(segs_flat)} segs, est flash {total_flash:,d} / {CHIP1_TRACE_MAX:,d} B")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
