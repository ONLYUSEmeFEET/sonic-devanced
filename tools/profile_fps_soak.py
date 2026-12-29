#!/usr/bin/env python3
"""
profile_fps_soak.py - Automated ares-v131 Z1-Z7 real-time VBlank & scanline soak profiler.

Generates build/gen_soak_corpus.h from real traversal & boss corpus scripts across all
7 zones (Z1-Z7), builds build/sonic_devanced_soak.ngc (SN_FPS_SOAK_BUILD=1, Release codegen),
runs it on real ares-v131 while preserving settings.bml SHA-256, extracts the SNFP v1
profiling flash log from Chip 1 (0x930000), and reports per-zone avg/p99/peak scanlines,
subsystem splits, and missed VBlanks (asserting 0 missed VBlanks in --gate mode).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import time
from typing import Dict, List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
ARES_DIR = REPO_ROOT / "reference" / "ngpc" / "emulators" / "ares-v131"
ARES_EXE = ARES_DIR / "ares.exe"
SETTINGS_PATH = ARES_DIR / "settings.bml"
SETTINGS_BAK = REPO_ROOT / "build" / "ares_settings_soak_backup.bml"
SOAK_ROM = REPO_ROOT / "build" / "sonic_devanced_soak.ngc"
SOAK_SAV = REPO_ROOT / "build" / "sonic_devanced_soak.sav"
CORPUS_DIR = REPO_ROOT / "tests" / "corpus"
OUT_HDR = REPO_ROOT / "build" / "gen_soak_corpus.h"
CHIP1_FILE_OFF = 0x330000
EXPECTED_SETTINGS_SHA256 = "072A00E16940396C58639E183D67FEBC86E35B46430AD4A3A6047277647C184F"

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

# (label, corpus_filename, warmup_frames, measure_frames, char_override, init_rings_override)
SOAK_SCENARIOS: List[Tuple[str, str, int, int, int | None, int | None]] = [
    ("z1_a1_run",    "z1_a1.inputs",           0, 240, None, None),
    ("z1_scatter32", "scen_hurt_scatter.inputs", 0, 180, None, 32),
    ("z1_tails_fly", "scen_tails_fly.inputs",  0, 240, 1,    None),
    ("z1_amy_hammr", "scen_amy_combo_swirl.inputs", 0, 240, 3, None),
    ("z1_boss1",     "scen_boss_z1.inputs",  540, 240, None, None),
    ("z1_tails_b1",  "scen_boss_z1.inputs",  540, 240, 1,    None),
    ("z1_knux_b1",   "scen_boss_z1.inputs",  540, 240, 2,    None),
    ("z1_amy_b1",    "scen_boss_z1.inputs",  540, 240, 3,    None),
    ("z2_a2_run",    "z2_a2.inputs",           0, 240, None, None),
    ("z2_boss2",     "scen_boss_z2.inputs",  440, 240, None, None),
    ("z3_a2_dense",  "z3_a2.inputs",           0, 240, None, None),
    ("z3_knux_run",  "z3_a2.inputs",           0, 240, 2,    None),
    ("z3_boss3",     "scen_boss_z3.inputs",  140, 240, None, None),
    ("z4_a2_water",  "z4_a2.inputs",           0, 240, None, None),
    ("z4_boss4",     "scen_boss_z4.inputs",  720, 240, None, None),
    ("z5_a1_run",    "z5_a1.inputs",           0, 240, None, None),
    ("z5_boss5",     "scen_boss_z5.inputs",  500, 240, None, None),
    ("z6_a1_dense",  "z6_a1.inputs",           0, 240, None, None),
    ("z6_a2_dense",  "z6_a2.inputs",           0, 240, None, None),
    ("z6_boss6",     "scen_boss_z6.inputs",  280, 240, None, None),
    ("z7_bossx1",    "scen_boss_x1.inputs",  280, 240, None, None),
    ("z7_bossx2",    "scen_boss_x2.inputs",  180, 240, None, None),
    ("z7_bossx3",    "scen_boss_x3.inputs",  570, 240, None, None),
    ("z7_moon_xtra", "scen_boss_xtra.inputs",420, 240, None, None),
]


def sha256_upper(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def parse_btns(tok: str) -> int:
    m = 0
    for part in tok.split("+"):
        p = part.strip().upper()
        if p in BTN_MAP:
            m |= BTN_MAP[p]
    return m


def parse_inputs(path: pathlib.Path) -> dict:
    cfg = {
        "act_id": 0,
        "char_id": 0,
        "frames": 300,
        "has_warp_x": 0,
        "has_warp_y": 0,
        "warp_x": 0,
        "warp_y": 0,
        "init_rings": 0,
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
                cfg["segs"].append((int(m2.group(1)), int(m2.group(2)), parse_btns(m2.group(3))))
                continue
            m1 = re.match(r"^(\d+):([A-Za-z+]+)$", t)
            if m1:
                a = int(m1.group(1))
                cfg["segs"].append((a, a + 2, parse_btns(m1.group(2))))
    return cfg


def generate_header() -> None:
    segs_flat: List[Tuple[int, int, int]] = []
    case_lines: List[str] = []
    for label, fname, warmup, measure, char_ov, rings_ov in SOAK_SCENARIOS:
        cfg = parse_inputs(CORPUS_DIR / fname)
        char_id = cfg["char_id"] if char_ov is None else char_ov
        init_rings = cfg["init_rings"] if rings_ov is None else rings_ov
        seg_off = len(segs_flat)
        end_frame = warmup + measure
        kept = [(a, b, m) for (a, b, m) in cfg["segs"] if a <= end_frame]
        segs_flat.extend(kept)
        case_lines.append(
            f'    {{ "{label[:15]}", {cfg["act_id"]}u, {char_id}u, {warmup}u, {measure}u, '
            f'{cfg["has_warp_x"]}u, {cfg["has_warp_y"]}u, '
            f'{cfg["warp_x"]}, {cfg["warp_y"]}, {init_rings}u, '
            f'{seg_off}u, {len(kept)}u }},'
        )
    if not segs_flat:
        segs_flat.append((0, 0, 0))

    lines = [
        "/* Auto-generated by tools/profile_fps_soak.py - do not commit */",
        "#ifndef GEN_SOAK_CORPUS_H",
        "#define GEN_SOAK_CORPUS_H",
        "",
        f"#define SN_SOAK_CASE_COUNT {len(SOAK_SCENARIOS)}u",
        "",
        "typedef struct SnSoakSeg {",
        "    sn_u16 start;",
        "    sn_u16 end;",
        "    sn_u16 mask;",
        "} SnSoakSeg;",
        "",
        "typedef struct SnSoakCase {",
        "    const char *name;",
        "    sn_u8  act_id;",
        "    sn_u8  char_id;",
        "    sn_u16 warmup_frames;",
        "    sn_u16 measure_frames;",
        "    sn_u8  has_warp_x;",
        "    sn_u8  has_warp_y;",
        "    sn_s16 warp_x;",
        "    sn_s16 warp_y;",
        "    sn_u16 init_rings;",
        "    sn_u16 seg_off;",
        "    sn_u16 seg_count;",
        "} SnSoakCase;",
        "",
        f"static const SnSoakSeg g_soak_segs[{len(segs_flat)}] = {{",
    ]
    for a, b, m in segs_flat:
        lines.append(f"    {{ {a}u, {b}u, 0x{m:04X}u }},")
    lines.extend([
        "};",
        "",
        f"static const SnSoakCase g_soak_cases[{len(SOAK_SCENARIOS)}] = {{",
        *case_lines,
        "};",
        "",
        "#endif /* GEN_SOAK_CORPUS_H */",
        "",
    ])
    OUT_HDR.parent.mkdir(parents=True, exist_ok=True)
    OUT_HDR.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"[soak] Generated {OUT_HDR} ({len(SOAK_SCENARIOS)} scenarios, {len(segs_flat)} input segs)")


def run_ares_soak(timeout_sec: int) -> str:
    ps_script = rf"""
$ErrorActionPreference = "Stop"
$AresDir = "{ARES_DIR}"
$AresExe = "{ARES_EXE}"
$SoakRom = "{SOAK_ROM}"
$SoakSav = "{SOAK_SAV}"
$TimeoutSec = {timeout_sec}

Add-Type -AssemblyName System.Drawing
$ProbeSrc = @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

public class AresSoakProbe {{
    delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr hWnd, StringBuilder lpString, int nMaxCount);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hWnd, out RECT lpRect);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [StructLayout(LayoutKind.Sequential)] public struct RECT {{ public int Left, Top, Right, Bottom; }}

    public class ProbeResult {{
        public bool Found;
        public int R, G, B;
    }}

    public static ProbeResult Sample(uint targetPid) {{
        ProbeResult best = new ProbeResult();
        EnumWindows((hWnd, lParam) => {{
            uint pid;
            GetWindowThreadProcessId(hWnd, out pid);
            if (pid != targetPid || !IsWindowVisible(hWnd)) return true;
            StringBuilder sb = new StringBuilder(256);
            GetWindowText(hWnd, sb, sb.Capacity);
            string title = sb.ToString();
            if (string.IsNullOrEmpty(title) || title == "Configuration") return true;
            RECT rc;
            if (!GetClientRect(hWnd, out rc)) return true;
            int w = rc.Right - rc.Left;
            int h = rc.Bottom - rc.Top;
            if (w <= 50 || h <= 50) return true;
            best.Found = true;
            try {{
                using (Bitmap bmp = new Bitmap(w, h, PixelFormat.Format32bppArgb)) {{
                    using (Graphics g = Graphics.FromImage(bmp)) {{
                        IntPtr hdc = g.GetHdc();
                        bool ok = PrintWindow(hWnd, hdc, 2);
                        g.ReleaseHdc(hdc);
                        if (ok) {{
                            Color c = bmp.GetPixel(w / 2, h / 2);
                            Color b = bmp.GetPixel(w / 2, h - 12);
                            best.R = (byte)Math.Min(c.R, b.R);
                            best.G = (byte)Math.Min(c.G, b.G);
                            best.B = (byte)Math.Min(c.B, b.B);
                            return false;
                        }}
                    }}
                }}
            }} catch {{}}
            return false;
        }}, IntPtr.Zero);
        return best;
    }}
}}
'@
Add-Type -TypeDefinition $ProbeSrc -ReferencedAssemblies System.Drawing

if (Test-Path $SoakSav) {{ Remove-Item -Path $SoakSav -Force }}
Get-Process -Name "ares" -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500

$proc = Start-Process -FilePath $AresExe -ArgumentList @("--system", "`"Neo Geo Pocket Color`"", "`"$SoakRom`"") -WorkingDirectory $AresDir -PassThru
$status = "TIMEOUT"
$greenStreak = 0
$redStreak = 0
for ($t = 1; $t -le $TimeoutSec; $t++) {{
    Start-Sleep -Seconds 1
    if ($proc.HasExited) {{ $status = "EXITED"; break }}
    $pr = [AresSoakProbe]::Sample([uint32]$proc.Id)
    if ($pr.Found) {{
        $r = $pr.R; $g = $pr.G; $b = $pr.B
        if (($t % 10) -eq 0) {{
            Write-Host "[soak] t=${{t}}s RGB=($r,$g,$b)"
        }}
        if ($g -gt 140 -and $g -gt ($r + 60) -and $g -gt ($b + 60)) {{
            $greenStreak++
            if ($greenStreak -ge 2) {{ $status = "DONE"; break }}
        }} else {{
            $greenStreak = 0
        }}
        if ($r -gt 140 -and $r -gt ($g + 60) -and $r -gt ($b + 60)) {{
            $redStreak++
            if ($redStreak -ge 3) {{ $status = "RED_FAIL"; break }}
        }} else {{
            $redStreak = 0
        }}
    }}
}}
if (-not $proc.HasExited) {{
    [void]$proc.CloseMainWindow()
    if (-not $proc.WaitForExit(8000)) {{
        $proc | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 500
    }}
}}
Start-Sleep -Milliseconds 500
Write-Host "SOAK_STATUS=$status"
"""
    res = subprocess.run(
        ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", ps_script],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
    )
    sys.stdout.write(res.stdout)
    if res.stderr:
        sys.stderr.write(res.stderr)
    m = re.search(r"SOAK_STATUS=(\w+)", res.stdout)
    return m.group(1) if m else "ERROR"


def parse_soak_sav(sav_path: pathlib.Path) -> List[Dict[str, object]]:
    data = sav_path.read_bytes()
    if len(data) < CHIP1_FILE_OFF + 4096:
        raise RuntimeError(f"Save file too small: {len(data)} B")
    c1 = data[CHIP1_FILE_OFF:]
    if c1[0:4] != b"SNFP" or c1[12:16] != b"DONE":
        raise RuntimeError(f"Missing SNFP/DONE header at 0x{CHIP1_FILE_OFF:X}: {c1[0:16]!r}")
    ver, count, total_bytes = struct.unpack_from("<HHI", c1, 4)
    if ver != 1:
        raise RuntimeError(f"Unsupported SNFP version {ver}")

    rows: List[Dict[str, object]] = []
    for i in range(count):
        off = 16 + i * 64
        rec = c1[off : off + 64]
        name = rec[0:16].split(b"\x00", 1)[0].decode("ascii", errors="replace")
        act_id = rec[16]
        m_idx, norm_f, miss_norm, miss_all, pk_norm, pk_all = struct.unpack_from("<HHHHHH", rec, 18)
        sum_norm, sample_off = struct.unpack_from("<II", rec, 30)
        avg_vbl, avg_pr, avg_boss, avg_ent, avg_spr = struct.unpack_from("<HHHHH", rec, 38)
        pk_vbl, pk_pr, pk_boss, pk_ent, pk_spr = struct.unpack_from("<HHHHH", rec, 48)

        samples_norm: List[int] = []
        samples_scat: List[int] = []
        samples_all: List[int] = []
        for si in range(m_idx):
            raw = struct.unpack_from("<H", c1, sample_off + si * 2)[0]
            ras = raw & 0x7FFF
            is_scat = bool(raw & 0x8000)
            samples_all.append(ras)
            if is_scat:
                samples_scat.append(ras)
            else:
                samples_norm.append(ras)
        samples_norm.sort()
        p99 = samples_norm[int(0.99 * (len(samples_norm) - 1))] if samples_norm else 0
        avg = (sum_norm / norm_f) if norm_f > 0 else 0.0
        scat_avg = (sum(samples_scat) / len(samples_scat)) if samples_scat else 0.0
        scat_miss = sum(1 for x in samples_scat if x >= 199)
        rows.append({
            "name": name,
            "act_id": act_id,
            "frames": m_idx,
            "norm_frames": norm_f,
            "scatter_frames": m_idx - norm_f,
            "avg_ras": round(avg, 1),
            "p99_ras": p99,
            "peak_norm": pk_norm,
            "peak_all": pk_all,
            "missed_norm": miss_norm,
            "missed_all": miss_all,
            "scat_avg": round(scat_avg, 1),
            "scat_miss": scat_miss,
            "avg_vbl": avg_vbl,
            "avg_pr": avg_pr,
            "avg_boss": avg_boss,
            "avg_ent": avg_ent,
            "avg_spr": avg_spr,
            "pk_vbl": pk_vbl,
            "pk_pr": pk_pr,
            "pk_boss": pk_boss,
            "pk_ent": pk_ent,
            "pk_spr": pk_spr,
        })
    return rows


def main() -> int:
    ap = argparse.ArgumentParser(description="Run real ares-v131 Z1-Z7 60 fps soak profiler.")
    ap.add_argument("--gate", action="store_true", help="Exit 1 if any normal (non-scatter) frame misses VBlank (>=199 scanlines)")
    ap.add_argument("--timeout", type=int, default=180, help="ares-v131 timeout in seconds")
    ap.add_argument("--save-json", type=pathlib.Path, default=None, help="Optional JSON output path")
    ap.add_argument("--skip-build", action="store_true", help="Reuse existing build/sonic_devanced_soak.ngc")
    args = ap.parse_args()

    if not ARES_EXE.is_file():
        print(f"[FAIL] ares.exe not found at {ARES_EXE}", file=sys.stderr)
        return 1
    pre_sha = sha256_upper(SETTINGS_PATH)
    if pre_sha != EXPECTED_SETTINGS_SHA256:
        print(f"[WARN] settings.bml pre-run SHA-256={pre_sha} (expected {EXPECTED_SETTINGS_SHA256})")

    generate_header()

    if not args.skip_build:
        cmd = [
            "powershell", "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-File", str(REPO_ROOT / "tools" / "build.ps1"),
            "-Size", "4M", "-FpsSoak",
        ]
        rc = subprocess.run(cmd, cwd=str(REPO_ROOT)).returncode
        if rc != 0:
            print(f"[FAIL] FpsSoak build failed (rc={rc})", file=sys.stderr)
            return rc

    shutil.copyfile(SETTINGS_PATH, SETTINGS_BAK)
    try:
        txt = SETTINGS_PATH.read_text(encoding="ascii", errors="replace")
        txt = re.sub(r"(?m)^  Fast: .*$", "  Fast: true", txt)
        txt = re.sub(r"(?m)^  Mute: .*$", "  Mute: true", txt)
        txt = re.sub(r"(?m)^  Blocking: .*$", "  Blocking: false", txt)
        txt = re.sub(r"(?m)^  Defocus: .*$", "  Defocus: Allow", txt)
        txt = re.sub(r"(?m)^  AutoSaveMemory: .*$", "  AutoSaveMemory: true", txt)
        SETTINGS_PATH.write_text(txt, encoding="ascii")

        t0 = time.time()
        status = run_ares_soak(args.timeout)
        elapsed = time.time() - t0
        print(f"[soak] ares-v131 finished: status={status} elapsed={elapsed:.1f}s")
    finally:
        if SETTINGS_BAK.is_file():
            shutil.copyfile(SETTINGS_BAK, SETTINGS_PATH)
            SETTINGS_BAK.unlink()

    post_sha = sha256_upper(SETTINGS_PATH)
    if post_sha != pre_sha:
        print(f"[FAIL] settings.bml SHA-256 changed! before={pre_sha} after={post_sha}", file=sys.stderr)
        return 1
    print(f"[soak] settings.bml SHA-256 verified unchanged: {post_sha}")

    if status != "DONE" or not SOAK_SAV.is_file():
        print(f"[FAIL] Soak ROM did not complete cleanly (status={status}, sav_exists={SOAK_SAV.is_file()})", file=sys.stderr)
        return 1

    rows = parse_soak_sav(SOAK_SAV)

    print("")
    print("=== ares-v131 Real-Time 60 fps Soak Profile (Budget: < 199 scanlines/frame) ===")
    hdr = (
        f"{'Scenario':<14} {'Act':>3} {'NormF':>5} {'ScatF':>5} {'Avg':>5} {'P99':>4} {'PkN':>4} {'PkA':>4} {'ScAvg':>5} {'MissA':>5} | "
        f"{'VBl':>3} {'Plr':>3} {'Bos':>3} {'Ent':>3} {'Spr':>3} (avg) | "
        f"{'VBl':>3} {'Plr':>3} {'Bos':>3} {'Ent':>3} {'Spr':>3} (pk)"
    )
    print(hdr)
    print("-" * len(hdr))
    total_missed_norm = 0
    total_missed_all = 0
    total_scatter_frames = 0
    worst_peak = 0
    worst_peak_all = 0
    for r in rows:
        total_missed_norm += int(r["missed_norm"])
        total_missed_all += int(r["missed_all"])
        total_scatter_frames += int(r["scatter_frames"])
        if int(r["peak_norm"]) > worst_peak:
            worst_peak = int(r["peak_norm"])
        if int(r["peak_all"]) > worst_peak_all:
            worst_peak_all = int(r["peak_all"])
        print(
            f"{r['name']:<14} {r['act_id']:>3} {r['norm_frames']:>5} {r['scatter_frames']:>5} {r['avg_ras']:>5.1f} {r['p99_ras']:>4} {r['peak_norm']:>4} {r['peak_all']:>4} {r['scat_avg']:>5.1f} {r['missed_all']:>5} | "
            f"{r['avg_vbl']:>3} {r['avg_pr']:>3} {r['avg_boss']:>3} {r['avg_ent']:>3} {r['avg_spr']:>3}       | "
            f"{r['pk_vbl']:>3} {r['pk_pr']:>3} {r['pk_boss']:>3} {r['pk_ent']:>3} {r['pk_spr']:>3}"
        )
    print("-" * len(hdr))
    print(
        f"Summary: {len(rows)} scenarios, scatter_frames = {total_scatter_frames}, "
        f"worst peak_norm = {worst_peak}, worst peak_all = {worst_peak_all} scanlines, "
        f"missed_norm = {total_missed_norm}, missed_all = {total_missed_all}"
    )

    if args.save_json:
        args.save_json.parent.mkdir(parents=True, exist_ok=True)
        args.save_json.write_text(json.dumps(rows, indent=2), encoding="utf-8")
        print(f"[soak] Saved JSON report to {args.save_json}")

    if args.gate and total_scatter_frames <= 0:
        print("[FAIL] 60 fps soak gate failed: scatter_frames == 0 (32-ring scatter not exercised).", file=sys.stderr)
        return 1
    if args.gate and total_missed_norm > 0:
        print(
            f"[FAIL] 60 fps soak gate failed: missed_norm={total_missed_norm}, worst peak_norm={worst_peak} (budget < 199 scanlines).",
            file=sys.stderr,
        )
        return 1
    if args.gate:
        if worst_peak > 190:
            print(f"[WARN] Tight scanline headroom: worst peak_norm={worst_peak} / 199 (0 missed normal VBlanks).")
        print(f"[PASS] 60 fps soak gate passed: 0 missed normal VBlanks (worst peak_norm={worst_peak} < 199, scatter_frames={total_scatter_frames})!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
