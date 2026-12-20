#!/usr/bin/env python3
"""
trace_diff.py - Compare SNTR v1 binary traces (.gbatrace / .pctrace / .devtrace).

Usage:
  python tools/trace_diff.py a.pctrace b.gbatrace
  python tools/trace_diff.py --corpus-a build/traces/pc --corpus-b build/traces/gba

Exit codes:
  0: all compared traces match (0 field diffs, all FNV-1a hashes valid)
  1: mismatch, missing peer trace, or corrupted state_hash
"""

from __future__ import annotations

import argparse
import pathlib
import sys
from typing import List, Tuple

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR / "gba_oracle"))
import trace_format as tf  # noqa: E402

SCALAR_FIELDS = (
    "frame",
    "input_mask",
    "player_x",
    "player_y",
    "player_vx",
    "player_vy",
    "ground_speed",
    "layer",
    "rotation",
    "move_state",
    "cam_x",
    "cam_y",
    "rings",
    "timer",
    "active_obj_count",
    "boss_hp",
    "boss_state",
    "boss_x",
    "boss_y",
    "state_hash",
)


def diff_frame(fa: tf.TraceFrame, fb: tf.TraceFrame) -> List[Tuple[str, object, object]]:
    diffs: List[Tuple[str, object, object]] = []
    for name in SCALAR_FIELDS:
        va = getattr(fa, name)
        vb = getattr(fb, name)
        if va != vb:
            diffs.append((name, va, vb))
    for i in range(tf.SNTR_MAX_OBJ_SLOTS):
        sa = fa.obj_slots[i]
        sb = fb.obj_slots[i]
        if sa != sb:
            diffs.append((f"obj_slots[{i}]", sa, sb))
    return diffs


def fmt_val(v: object) -> str:
    if isinstance(v, int) and v > 0xFFFF:
        return f"0x{v:X} ({v})"
    return repr(v)


def compare_pair(path_a: pathlib.Path, path_b: pathlib.Path, label: str = "") -> bool:
    prefix = f"[{label}] " if label else ""
    try:
        ta, bad_a = tf.read_trace(path_a)
        tb, bad_b = tf.read_trace(path_b)
    except Exception as exc:
        print(f"{prefix}[FAIL] {exc}")
        return False

    if bad_a:
        print(f"{prefix}[FAIL] {path_a}: bad FNV-1a hash on frame(s) {bad_a[:5]}")
        return False
    if bad_b:
        print(f"{prefix}[FAIL] {path_b}: bad FNV-1a hash on frame(s) {bad_b[:5]}")
        return False

    if ta.act_id != tb.act_id:
        print(f"{prefix}[FAIL] act_id mismatch: {ta.source_name}={ta.act_id} vs {tb.source_name}={tb.act_id}")
        return False

    n = min(len(ta.frames), len(tb.frames))
    for i in range(n):
        diffs = diff_frame(ta.frames[i], tb.frames[i])
        if diffs:
            print(
                f"{prefix}[FAIL] First divergence at frame {i} "
                f"({ta.source_name} vs {tb.source_name}, act={ta.act_id}):"
            )
            for fname, va, vb in diffs:
                print(f"    field {fname}: A={fmt_val(va)}  B={fmt_val(vb)}")
            lo = max(0, i - 2)
            hi = min(n, i + 3)
            print(f"  Context frames [{lo}..{hi - 1}]:")
            for k in range(lo, hi):
                mark = ">>" if k == i else "  "
                a = ta.frames[k]
                b = tb.frames[k]
                print(
                    f"  {mark} f={k:4d} "
                    f"A(x={a.player_x},y={a.player_y},vx={a.player_vx},vy={a.player_vy},r={a.rings},h=0x{a.state_hash:016X}) "
                    f"B(x={b.player_x},y={b.player_y},vx={b.player_vx},vy={b.player_vy},r={b.rings},h=0x{b.state_hash:016X})"
                )
            return False

    if len(ta.frames) != len(tb.frames):
        print(f"{prefix}[FAIL] frame_count mismatch: {ta.source_name}={len(ta.frames)} vs {tb.source_name}={len(tb.frames)}")
        return False

    print(f"{prefix}[PASS] {path_a.name} == {path_b.name} ({n} frames, act={ta.act_id})")
    return True


def compare_corpora(dir_a: pathlib.Path, dir_b: pathlib.Path, exclude: set[str] | None = None) -> int:
    excl = exclude or set()
    if not dir_a.is_dir():
        print(f"[FAIL] Corpus A directory missing: {dir_a}")
        return 1
    if not dir_b.is_dir():
        print(f"[FAIL] Corpus B directory missing: {dir_b}")
        return 1

    files_a = {p.stem: p for p in sorted(dir_a.iterdir()) if p.is_file() and p.suffix in (".pctrace", ".gbatrace", ".devtrace", ".sntr")}
    files_b = {p.stem: p for p in sorted(dir_b.iterdir()) if p.is_file() and p.suffix in (".pctrace", ".gbatrace", ".devtrace", ".sntr")}

    if not files_a:
        print(f"[FAIL] No trace files found in {dir_a}")
        return 1
    if not files_b:
        print(f"[FAIL] No trace files found in {dir_b}")
        return 1

    all_stems = sorted(set(files_a.keys()) | set(files_b.keys()))
    passed = 0
    failed = 0
    for stem in all_stems:
        if stem in excl:
            print(f"[{stem}] [SKIP] Excluded via --exclude")
            continue
        if stem not in files_a:
            print(f"[{stem}] [FAIL] Missing in corpus A ({dir_a})")
            failed += 1
            continue
        if stem not in files_b:
            print(f"[{stem}] [FAIL] Missing in corpus B ({dir_b})")
            failed += 1
            continue
        if compare_pair(files_a[stem], files_b[stem], label=stem):
            passed += 1
        else:
            failed += 1

    print(f"\n[trace_diff] Summary: {passed} passed, {failed} failed (out of {passed + failed})")
    return 0 if failed == 0 else 1


def main() -> int:
    ap = argparse.ArgumentParser(description="Diff two SNTR v1 trace files or two trace directories.")
    ap.add_argument("trace_a", nargs="?", help="First trace file")
    ap.add_argument("trace_b", nargs="?", help="Second trace file")
    ap.add_argument("--corpus-a", default=None, help="First trace directory")
    ap.add_argument("--corpus-b", default=None, help="Second trace directory")
    ap.add_argument("--exclude", default="", help="Comma-separated trace basenames to skip")
    args = ap.parse_args()

    if args.corpus_a or args.corpus_b:
        if not (args.corpus_a and args.corpus_b):
            ap.error("Both --corpus-a and --corpus-b must be provided.")
        excl = {s.strip() for s in args.exclude.split(",") if s.strip()}
        return compare_corpora(pathlib.Path(args.corpus_a), pathlib.Path(args.corpus_b), exclude=excl)

    if not (args.trace_a and args.trace_b):
        ap.error("Specify either two trace files or --corpus-a DIR --corpus-b DIR.")
    return 0 if compare_pair(pathlib.Path(args.trace_a), pathlib.Path(args.trace_b)) else 1


if __name__ == "__main__":
    sys.exit(main())
