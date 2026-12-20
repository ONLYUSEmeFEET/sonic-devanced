#!/usr/bin/env python3
"""
extract_tcg_audio.py - Port authentic GBA Tiny Chao Garden MIDI tracks from
sa2-main.zip into Sonic Devanced's 4-channel True-Stereo Z80 T6W28 bytecode.

Outputs:
  - build/gen_assets/tcg_audio_bank.h
  - build/gen_assets/tcg_audio_bank.c

Verified source SHA-256 hashes (sa2-main/chao_garden/sound/songs/midi/):
  - mus_garden.mid       : 701f16e778d51b0b1f545d622a6db8bc01f17ef34a5dd240de6aab10008706c8
  - mus_minigame.mid     : 8f9cd240c931486e2c561ebb284bbdebba98dddde10608703b3019227b84e3d3
  - mus_goodbye_chao.mid : 57eb783cb5a0de49de664aa305dd32f273ba9a79a189fb1af378c95eeaa6ad35
"""

from __future__ import annotations

import hashlib
import pathlib
import struct
import sys
import zipfile
from typing import Dict, List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"

# Must match tools/extract_sonicn_audio.py and build/gen_assets/z80_stereo_drv.h
OP_END = 0x00
OP_REST = 0x01
OP_NOTE = 0x02
OP_NOISE = 0x04
OP_SET_VOL = 0x05
OP_SET_PAN = 0x06
OP_SET_ENV = 0x07

T6W28_MIN_MIDI = 43
T6W28_MAX_MIDI = 100

TRACK_SPECS = [
    (
        "tcg_garden",
        "sa2-main/chao_garden/sound/songs/midi/mus_garden.mid",
        "701f16e778d51b0b1f545d622a6db8bc01f17ef34a5dd240de6aab10008706c8",
        True,
    ),
    (
        "tcg_minigame",
        "sa2-main/chao_garden/sound/songs/midi/mus_minigame.mid",
        "8f9cd240c931486e2c561ebb284bbdebba98dddde10608703b3019227b84e3d3",
        True,
    ),
    (
        "tcg_goodbye",
        "sa2-main/chao_garden/sound/songs/midi/mus_goodbye_chao.mid",
        "57eb783cb5a0de49de664aa305dd32f273ba9a79a189fb1af378c95eeaa6ad35",
        False,
    ),
]


def _read_vlq(data: bytes, pos: int) -> Tuple[int, int]:
    val = 0
    while True:
        b = data[pos]
        pos += 1
        val = (val << 7) | (b & 0x7F)
        if not (b & 0x80):
            return val, pos


def parse_smf(data: bytes) -> Tuple[int, List[Tuple[int, int]], Dict[int, List[Tuple[int, int, int, int]]], int]:
    """Parse SMF type 0/1 into (ppqn, tempos[(tick, us_per_q)], ch_notes[trk]->[(start, dur, note, vel)], end_tick)."""
    if data[:4] != b"MThd":
        raise ValueError("Not an SMF MIDI file")
    hdr_len = struct.unpack_from(">I", data, 4)[0]
    _fmt, ntrks, ppqn = struct.unpack_from(">HHH", data, 8)
    pos = 8 + hdr_len

    tempos: List[Tuple[int, int]] = [(0, 500000)]
    tracks: Dict[int, List[Tuple[int, int, int, int]]] = {}
    max_tick = 0

    for t_idx in range(ntrks):
        if data[pos : pos + 4] != b"MTrk":
            raise ValueError(f"Expected MTrk at {pos}")
        trk_len = struct.unpack_from(">I", data, pos + 4)[0]
        pos += 8
        end = pos + trk_len
        tick = 0
        running = 0
        active: Dict[Tuple[int, int], Tuple[int, int]] = {}
        notes: List[Tuple[int, int, int, int]] = []

        while pos < end:
            delta, pos = _read_vlq(data, pos)
            tick += delta
            if tick > max_tick:
                max_tick = tick
            status = data[pos]
            if status & 0x80:
                pos += 1
                if status < 0xF0:
                    running = status
            else:
                status = running

            if status == 0xFF:
                mtype = data[pos]
                pos += 1
                mlen, pos = _read_vlq(data, pos)
                mdata = data[pos : pos + mlen]
                pos += mlen
                if mtype == 0x51 and mlen == 3:
                    us = (mdata[0] << 16) | (mdata[1] << 8) | mdata[2]
                    tempos.append((tick, us))
            elif status in (0xF0, 0xF7):
                slen, pos = _read_vlq(data, pos)
                pos += slen
            else:
                cmd = status & 0xF0
                ch = status & 0x0F
                if cmd in (0xC0, 0xD0):
                    pos += 1
                elif cmd in (0x80, 0x90, 0xA0, 0xB0, 0xE0):
                    d1 = data[pos]
                    d2 = data[pos + 1]
                    pos += 2
                    if cmd == 0x90 and d2 > 0:
                        if (ch, d1) in active:
                            s_tick, s_vel = active.pop((ch, d1))
                            if tick > s_tick:
                                notes.append((s_tick, tick - s_tick, d1, s_vel))
                        active[(ch, d1)] = (tick, d2)
                    elif cmd == 0x80 or (cmd == 0x90 and d2 == 0):
                        if (ch, d1) in active:
                            s_tick, s_vel = active.pop((ch, d1))
                            if tick > s_tick:
                                notes.append((s_tick, tick - s_tick, d1, s_vel))

        for (_ch, note), (s_tick, s_vel) in active.items():
            if tick > s_tick:
                notes.append((s_tick, tick - s_tick, note, s_vel))
        if notes:
            notes.sort(key=lambda x: (x[0], -x[2]))
            tracks[t_idx] = notes
        pos = end

    tempos.sort(key=lambda x: x[0])
    return ppqn, tempos, tracks, max_tick


def ticks_to_frames(tick: int, ppqn: int, tempos: List[Tuple[int, int]]) -> int:
    """Convert MIDI ticks to 60 Hz NGPC frames using the tempo map."""
    sec = 0.0
    prev_t = 0
    prev_us = tempos[0][1]
    for t_chg, us in tempos[1:]:
        if tick <= t_chg:
            break
        sec += ((t_chg - prev_t) / ppqn) * (prev_us / 1_000_000.0)
        prev_t = t_chg
        prev_us = us
    sec += ((tick - prev_t) / ppqn) * (prev_us / 1_000_000.0)
    return int(round(sec * 60.0))


def clamp_midi(note: int, target_lo: int, target_hi: int) -> int:
    while note < target_lo:
        note += 12
    while note > target_hi:
        note -= 12
    return max(T6W28_MIN_MIDI, min(T6W28_MAX_MIDI, note))


def emit_rest(out: bytearray, frames: int) -> None:
    while frames > 0:
        step = min(250, frames)
        out.extend((OP_REST, step))
        frames -= step


def compile_tone_channel(
    events: List[Tuple[int, int, int]],
    total_frames: int,
    vol: int,
    pan: int,
    env: int,
    lo_midi: int,
    hi_midi: int,
) -> bytes:
    """Compile sorted (start_f, dur_f, midi) into T6W28 tone bytecode."""
    out = bytearray()
    out.extend((OP_SET_ENV, env, OP_SET_PAN, pan, OP_SET_VOL, vol))

    # Deduplicate overlapping start frames by keeping highest (or lowest for bass) note
    mono: List[Tuple[int, int, int]] = []
    for st, dur, n in events:
        if dur <= 0:
            continue
        if mono and st == mono[-1][0]:
            continue
        mono.append((st, dur, clamp_midi(n, lo_midi, hi_midi)))

    cur = 0
    for i, (st, dur, n) in enumerate(mono):
        if st < cur:
            continue
        if st > cur:
            emit_rest(out, st - cur)
            cur = st
        nxt_st = mono[i + 1][0] if i + 1 < len(mono) else total_frames
        eff_dur = min(dur, max(1, nxt_st - st))
        rem = eff_dur
        first = True
        while rem > 0:
            step = min(250, rem)
            if first:
                out.extend((OP_NOTE, n, step))
                first = False
            else:
                out.extend((OP_REST, step))
            rem -= step
        cur += eff_dur

    if cur < total_frames:
        emit_rest(out, total_frames - cur)
    out.append(OP_END)
    return bytes(out)


def compile_noise_channel(events: List[Tuple[int, int, int]], total_frames: int) -> bytes:
    out = bytearray()
    out.extend((OP_SET_PAN, 0))
    cur = 0
    for st, _dur, n in events:
        if st < cur:
            continue
        if st > cur:
            emit_rest(out, st - cur)
            cur = st
        # Short soft percussion tick
        cfg = 0x05 if (n % 2 == 0) else 0x04
        out.extend((OP_NOISE, cfg, 6, 2, 3))
        cur += 3
    if cur < total_frames:
        emit_rest(out, total_frames - cur)
    out.append(OP_END)
    return bytes(out)


def compile_midi_to_4ch(data: bytes) -> Tuple[List[bytes], int]:
    ppqn, tempos, tracks, max_tick = parse_smf(data)
    total_frames = max(60, ticks_to_frames(max_tick, ppqn, tempos))

    # Rank non-empty tracks by mean pitch to assign Lead (Ch0), Harmony (Ch1), Bass (Ch2), Noise (Ch3)
    ranked = []
    for tid, notes in tracks.items():
        avg_pitch = sum(n[2] for n in notes) / len(notes)
        f_events = [
            (
                ticks_to_frames(st, ppqn, tempos),
                max(1, ticks_to_frames(st + dur, ppqn, tempos) - ticks_to_frames(st, ppqn, tempos)),
                note,
            )
            for st, dur, note, _vel in notes
        ]
        ranked.append((avg_pitch, tid, f_events))
    ranked.sort(key=lambda x: -x[0])

    lead_ev = ranked[0][2] if len(ranked) >= 1 else []
    harm_ev = ranked[1][2] if len(ranked) >= 2 else []
    bass_ev = ranked[-1][2] if len(ranked) >= 3 else []
    perc_ev = ranked[2][2] if len(ranked) >= 4 else []

    ch0 = compile_tone_channel(lead_ev, total_frames, vol=3, pan=1, env=1, lo_midi=55, hi_midi=81)
    ch1 = compile_tone_channel(harm_ev, total_frames, vol=5, pan=2, env=4, lo_midi=52, hi_midi=76)
    ch2 = compile_tone_channel(bass_ev, total_frames, vol=4, pan=0, env=6, lo_midi=43, hi_midi=64)
    ch3 = compile_noise_channel(perc_ev, total_frames)
    return [ch0, ch1, ch2, ch3], total_frames


def main() -> int:
    if not SA2_ZIP.is_file():
        print(f"[FAIL] Missing {SA2_ZIP}", file=sys.stderr)
        return 1

    blob = bytearray()
    song_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []

    with zipfile.ZipFile(SA2_ZIP) as z:
        for name, inner_path, expected_sha, loops in TRACK_SPECS:
            raw = z.read(inner_path)
            got_sha = hashlib.sha256(raw).hexdigest()
            if got_sha != expected_sha:
                raise RuntimeError(f"SHA-256 mismatch for {inner_path}: got {got_sha}, expected {expected_sha}")
            chans, total_frames = compile_midi_to_4ch(raw)
            ch_meta: List[Tuple[int, int, int]] = []
            for ch_bytes in chans:
                off = len(blob)
                blob.extend(ch_bytes)
                loop_off = 0 if loops else 0xFFFF
                ch_meta.append((off, len(ch_bytes), loop_off))
            song_descs.append((name, ch_meta))
            print(f"[tcg_audio] {name}: {total_frames} frames ({total_frames/60.0:.1f}s), {[c[1] for c in ch_meta]} B")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "tcg_audio_bank.h"
    c_path = GEN_DIR / "tcg_audio_bank.c"

    h_lines = [
        "#ifndef TCG_AUDIO_BANK_H",
        "#define TCG_AUDIO_BANK_H",
        "",
        '#include "zone1_audio_bank.h"',
        "",
        f"#define SN_TCG_BGM_COUNT    {len(song_descs)}u",
        f"#define SN_TCG_BGM_BLOB_LEN {len(blob)}u",
        "",
        "extern const sn_u8 g_tcg_bgm_blob[SN_TCG_BGM_BLOB_LEN];",
        "extern const SnBgmSongDesc g_tcg_bgm_songs[SN_TCG_BGM_COUNT];",
        "",
        "#endif /* TCG_AUDIO_BANK_H */",
        "",
    ]
    h_path.write_text("\n".join(h_lines), encoding="utf-8", newline="\n")

    c_lines = [
        "/* Auto-generated by tools/extract_tcg_audio.py from verified GBA TCG MIDIs in sa2-main.zip */",
        '#include "tcg_audio_bank.h"',
        "",
        f"const sn_u8 g_tcg_bgm_blob[SN_TCG_BGM_BLOB_LEN] = {{",
    ]
    for i in range(0, len(blob), 16):
        chunk = ", ".join(f"0x{b:02X}u" for b in blob[i : i + 16])
        c_lines.append(f"    {chunk},")
    c_lines.append("};")
    c_lines.append("")
    c_lines.append(f"const SnBgmSongDesc g_tcg_bgm_songs[SN_TCG_BGM_COUNT] = {{")
    for name, ch_meta in song_descs:
        entries = ", ".join(f"{{ {off}u, {ln}u, 0x{lp:04X}u }}" for off, ln, lp in ch_meta)
        c_lines.append(f"    {{ {{ {entries} }} }}, /* {name} */")
    c_lines.append("};")
    c_lines.append("")
    c_path.write_text("\n".join(c_lines), encoding="utf-8", newline="\n")

    print(f"[tcg_audio] Wrote {h_path.name} + {c_path.name} ({len(blob)} B total)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
