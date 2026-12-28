#!/usr/bin/env python3
"""
extract_sa1_audio.py - Extract GBA Sonic Advance (Europe ASOP) m4a BGM tracks and
SFX directly from the hash-verified ROM into NGPC True-Stereo Z80 T6W28 banks:
  - build/gen_assets/zone1_audio_bank.{h,c} (13 tracks + 18 resident Z80 SFX)
  - build/gen_assets/imz_audio_bank.{h,c}   (2 IMZ tracks)
  - build/gen_assets/aiz_audio_bank.{h,c}   (3 AIZ/Boss 5 tracks in Chip 1 f_const2)
  - build/gen_assets/z6_audio_bank.{h,c}    (3 Z6 ERZ/CAZ/Boss 6 tracks in Chip 1 f_const2)
  - build/gen_assets/z7_audio_bank.{h,c}    (7 Z7 X-Zone/Boss 7/Moon/Clear/Retro Boss tracks in Chip 1 f_const2)

Arrangement rules (including any authored layers flagged `"authored": true`) live in
tools/sa1_bgm_mix.json and are documented under DV-006 in docs/divergences.md.
"""

from __future__ import annotations

import json
import math
import pathlib
import struct
import sys
from typing import Any, Dict, List, Optional, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_sonicn_audio as ea
import provenance

SA1_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
MIX_CONFIG_PATH = REPO_ROOT / "tools" / "sa1_bgm_mix.json"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"

# Standard GBA M4A (MusicPlayer2000) wait and note-duration tables (PPQN = 24)
M4A_WAIT_TBL = (
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 18, 19, 20, 21, 22, 23, 24, 28, 30, 32, 36, 40, 42, 44,
    48, 52, 54, 56, 60, 64, 66, 68, 72, 76, 78, 80, 84, 88, 90, 92, 96,
)
M4A_NOTE_DUR_TBL = M4A_WAIT_TBL[1:]  # 0xD0..0xFF -> 1..96 ticks


class Sa1M4aRom:
    """Parser for GBA MusicPlayer2000 (m4a) songs and voicegroups in SA1 Europe ROM."""

    def __init__(self, rom: bytes, song_table_off: int) -> None:
        self.rom = rom
        self.song_table_off = song_table_off

    def voice_info(self, vg_ptr: int, prog: int) -> Tuple[int, int, int]:
        """Return (voice_type, base_key, data_ptr) for a voicegroup entry."""
        if not (0x08000000 <= vg_ptr < 0x08800000):
            return (0, 60, 0)
        off = (vg_ptr - 0x08000000) + prog * 12
        if not (0 <= off <= len(self.rom) - 12):
            return (0, 60, 0)
        vtype, key, _len, _ps, ptr, _a, _d, _s, _r = struct.unpack_from("<BBBBIBBBB", self.rom, off)
        return (vtype, key, ptr)

    def parse_song(self, song_id: int) -> Dict[str, Any]:
        """
        Decode an m4a song from gSongTable into frame-timed (60 Hz) note and pitch-bend
        events using GBA m4a's timing law (PPQN = 24, tempo_bpm = byte * 2).
        """
        ptr, _ms, _me = struct.unpack_from("<IHH", self.rom, self.song_table_off + song_id * 8)
        poff = ptr - 0x08000000
        tc, _bc, _pri, _rev, vg_ptr = struct.unpack_from("<BBBBI", self.rom, poff)
        tptrs = [struct.unpack_from("<I", self.rom, poff + 8 + i * 4)[0] - 0x08000000 for i in range(tc)]

        # First pass across tracks to collect tempo map and raw tick events
        tempo_changes: List[Tuple[int, float]] = [(0, 120.0)]
        raw_notes: List[Dict[str, Any]] = []
        raw_bends: List[Tuple[int, int, float]] = []
        track_ends: List[int] = []
        loop_ticks: List[int] = []

        for ti, tp in enumerate(tptrs):
            p = tp
            tick = 0
            running = 0
            last_key = 60
            last_vel = 100
            keysh = 0
            vol = 100
            pan = 64
            voice = 0
            bend = 0.0
            bendr = 2.0
            stack: List[int] = []
            rept_cnt = 0
            visited: Dict[int, int] = {}
            tied_notes: Dict[int, Dict[str, Any]] = {}
            steps = 0

            while steps < 250000 and 0 <= p < len(self.rom):
                steps += 1
                if not stack and p not in visited:
                    visited[p] = tick
                b = self.rom[p]
                if b < 0x80:
                    cmd = running
                else:
                    p += 1
                    cmd = b
                    if cmd >= 0xBD:
                        running = cmd

                if 0x80 <= cmd <= 0xB0:
                    tick += M4A_WAIT_TBL[cmd - 0x80]
                elif cmd == 0xB1:
                    break
                elif cmd == 0xB2:
                    tgt = struct.unpack_from("<I", self.rom, p)[0] - 0x08000000
                    p += 4
                    if tgt in visited:
                        loop_ticks.append(visited[tgt])
                        break
                    p = tgt
                elif cmd == 0xB3:
                    tgt = struct.unpack_from("<I", self.rom, p)[0] - 0x08000000
                    p += 4
                    stack.append(p)
                    p = tgt
                elif cmd == 0xB4:
                    if stack:
                        p = stack.pop()
                elif cmd == 0xB5:
                    cnt = self.rom[p]
                    tgt = struct.unpack_from("<I", self.rom, p + 1)[0] - 0x08000000
                    p += 5
                    if cnt == 0:
                        if tgt in visited:
                            loop_ticks.append(visited[tgt])
                            break
                        p = tgt
                    else:
                        rept_cnt += 1
                        if rept_cnt < cnt:
                            p = tgt
                        else:
                            rept_cnt = 0
                elif cmd == 0xB9:
                    p += 3
                elif cmd == 0xBA:
                    p += 1
                elif cmd == 0xBB:
                    bpm = float(self.rom[p] * 2)
                    if bpm > 0.0:
                        tempo_changes.append((tick, bpm))
                    p += 1
                elif cmd == 0xBC:
                    keysh = struct.unpack_from("<b", self.rom, p)[0]
                    p += 1
                elif cmd == 0xBD:
                    voice = self.rom[p]
                    p += 1
                elif cmd == 0xBE:
                    vol = self.rom[p]
                    p += 1
                elif cmd == 0xBF:
                    pan = self.rom[p]
                    p += 1
                elif cmd == 0xC0:
                    raw_b = self.rom[p] - 64
                    bend = (raw_b / 64.0) * bendr
                    raw_bends.append((tick, ti, bend))
                    p += 1
                elif cmd == 0xC1:
                    bendr = float(self.rom[p]) if self.rom[p] > 0 else 2.0
                    p += 1
                elif cmd in (0xC2, 0xC3, 0xC4, 0xC5, 0xC8):
                    p += 1
                elif cmd == 0xCD:
                    p += 2
                elif cmd == 0xCE:
                    ek = last_key
                    if p < len(self.rom) and self.rom[p] < 0x80:
                        ek = self.rom[p]
                        p += 1
                    note_k = ek + keysh
                    tn = tied_notes.pop(note_k, None)
                    if tn is not None:
                        tn["end_tick"] = max(tn["start_tick"] + 1, tick)
                        raw_notes.append(tn)
                    elif tied_notes:
                        _k, tn = tied_notes.popitem()
                        tn["end_tick"] = max(tn["start_tick"] + 1, tick)
                        raw_notes.append(tn)
                elif cmd == 0xCF or (0xD0 <= cmd <= 0xFF):
                    extra = 0
                    if p < len(self.rom) and self.rom[p] < 0x80:
                        last_key = self.rom[p]
                        p += 1
                        if p < len(self.rom) and self.rom[p] < 0x80:
                            last_vel = self.rom[p]
                            p += 1
                            if cmd >= 0xD0 and p < len(self.rom) and self.rom[p] < 0x80:
                                extra = self.rom[p]
                                p += 1
                    vtype, _vkey, _vptr = self.voice_info(vg_ptr, voice)
                    note_k = last_key + keysh
                    ev = {
                        "ch": ti,
                        "note": note_k,
                        "vel": last_vel,
                        "vol": vol,
                        "pan": pan,
                        "prog": voice,
                        "vtype": vtype,
                        "start_tick": tick,
                        "end_tick": tick + 1,
                        "pb_start": bend,
                    }
                    if cmd == 0xCF:
                        prev = tied_notes.pop(note_k, None)
                        if prev is not None:
                            prev["end_tick"] = max(prev["start_tick"] + 1, tick)
                            raw_notes.append(prev)
                        tied_notes[note_k] = ev
                    else:
                        dur_ticks = M4A_NOTE_DUR_TBL[cmd - 0xD0] + extra
                        ev["end_tick"] = tick + max(1, dur_ticks)
                        raw_notes.append(ev)
                else:
                    break

            for tn in tied_notes.values():
                tn["end_tick"] = max(tn["start_tick"] + 1, tick)
                raw_notes.append(tn)
            track_ends.append(tick)

        # Build monotonic tick -> seconds converter from tempo_changes (PPQN = 24)
        tempo_changes.sort(key=lambda x: x[0])
        merged_tempo: List[Tuple[int, float]] = []
        for tk, bpm in tempo_changes:
            if merged_tempo and merged_tempo[-1][0] == tk:
                merged_tempo[-1] = (tk, bpm)
            else:
                merged_tempo.append((tk, bpm))

        # Precompute cumulative seconds at each tempo segment start
        seg_sec: List[Tuple[int, float, float]] = []  # (start_tick, start_sec, bpm)
        acc_sec = 0.0
        prev_tk = 0
        prev_bpm = merged_tempo[0][1]
        for tk, bpm in merged_tempo:
            if tk > prev_tk:
                acc_sec += (tk - prev_tk) / (prev_bpm * 0.4)
            seg_sec.append((tk, acc_sec, bpm))
            prev_tk = tk
            prev_bpm = bpm

        def tick_to_sec(tk: int) -> float:
            idx = 0
            for i in range(len(seg_sec)):
                if seg_sec[i][0] <= tk:
                    idx = i
                else:
                    break
            s_tk, s_sec, bpm = seg_sec[idx]
            return s_sec + (tk - s_tk) / (bpm * 0.4)

        total_ticks = max(track_ends) if track_ends else 1
        loop_tick = min(loop_ticks) if loop_ticks else None

        notes_out: List[Dict[str, Any]] = []
        for ev in raw_notes:
            s_sec = tick_to_sec(ev["start_tick"])
            e_sec = tick_to_sec(ev["end_tick"])
            ev_out = dict(ev)
            ev_out["start_sec"] = s_sec
            ev_out["end_sec"] = max(s_sec + 1.0 / 60.0, e_sec)
            notes_out.append(ev_out)
        notes_out.sort(key=lambda e: (e["start_sec"], e["ch"], -e["note"]))

        pb_out = [(tick_to_sec(tk), ti, pb) for tk, ti, pb in raw_bends]

        return {
            "song_id": song_id,
            "vg_ptr": vg_ptr,
            "track_count": tc,
            "duration_sec": tick_to_sec(total_ticks),
            "loop_start_sec": tick_to_sec(loop_tick) if loop_tick is not None else None,
            "loop_end_sec": tick_to_sec(total_ticks) if loop_tick is not None else None,
            "notes": notes_out,
            "pb_events": pb_out,
        }

    def read_pcm_wave(self, song_id: int) -> Tuple[float, Tuple[int, ...]]:
        """Read the DirectSound 8-bit signed PCM WaveData referenced by a single-track PCM SFX."""
        seq = self.parse_song(song_id)
        if not seq["notes"]:
            raise RuntimeError(f"Song {song_id} has no notes to locate WaveData")
        prog = seq["notes"][0]["prog"]
        vtype, _key, wptr = self.voice_info(seq["vg_ptr"], prog)
        if vtype not in (0, 8) or not (0x08000000 <= wptr < 0x08800000):
            raise RuntimeError(f"Song {song_id} prog {prog} is not DirectSound PCM (vtype={vtype})")
        woff = wptr - 0x08000000
        _wt, _ws, wfreq, _wloop, wsize = struct.unpack_from("<HHIII", self.rom, woff)
        sr = wfreq / 1024.0
        n = min(wsize, len(self.rom) - (woff + 16))
        samples = struct.unpack_from(f"<{n}b", self.rom, woff + 16)
        return sr, samples


def compile_sa1_bgm_track(
    m4a: Sa1M4aRom,
    track_name: str,
    cfg: Dict[str, Any],
    layers_cfg: Dict[str, Any],
) -> Dict[str, Any]:
    """Compile one SA1 Europe m4a BGM song into 4 flat NGPC T6W28 channel streams."""
    seq = m4a.parse_song(cfg["song_id"])
    dur_sec = seq["loop_end_sec"] if seq["loop_end_sec"] is not None else seq["duration_sec"]
    total_frames = max(1, ea.quantize_to_frames(dur_sec))
    loop_frame = ea.quantize_to_frames(seq["loop_start_sec"]) if seq["loop_start_sec"] is not None else None

    allow_arp = bool(layers_cfg.get("harmony_chord_arpeggio", {}).get("enabled", True))
    allow_kick_thump = bool(layers_cfg.get("bass_kick_thump_injection", {}).get("enabled", True))

    lead_chs: List[int] = cfg["lead_tracks"]
    harm_chs: List[int] = cfg["harmony_tracks"]
    bass_chs: List[int] = cfg["bass_tracks"]
    drum_chs: List[int] = cfg["drum_tracks"]
    ch_tr: Dict[int, int] = {int(k): int(v) for k, v in cfg.get("track_transpose", {}).items()}
    lead_min = int(cfg.get("lead_min_midi", ea.PSG_LEAD_MIN_MIDI))
    lead_max = int(cfg.get("lead_max_midi", ea.PSG_LEAD_MAX_MIDI))
    harm_min = int(cfg.get("harm_min_midi", ea.PSG_HARM_MIN_MIDI))
    harm_max = int(cfg.get("harm_max_midi", ea.PSG_HARM_MAX_MIDI))

    ch_events: Dict[int, List[Tuple[int, int, int, int, int]]] = {}
    for ev in seq["notes"]:
        sf = ea.quantize_to_frames(ev["start_sec"])
        ef = max(sf + 1, ea.quantize_to_frames(ev["end_sec"]))
        if sf >= total_frames:
            continue
        ef = min(total_frames, ef)
        ch = ev["ch"]
        tr = ch_tr.get(ch, 0)
        note = ev["note"] + tr
        attn = ea.vol_to_attn(ev["vel"], ev["vol"], boost=1) & 0x0E
        pan = ea.pan_to_code(ev["pan"])
        ch_events.setdefault(ch, []).append((sf, ef, note, attn, pan))

    drum_set = set(drum_chs)
    bass_set = set(bass_chs)
    lead_set = set(lead_chs)
    for ch in list(ch_events.keys()):
        if ch in drum_set:
            continue
        if ch in bass_set and ch not in lead_set:
            ch_events[ch] = ea.normalize_channel_phrases(ch_events[ch], 64, ea.T6W28_MIN_MIDI)
        elif ch in lead_set:
            ch_events[ch] = ea.normalize_channel_phrases(ch_events[ch], lead_max, lead_min)
        else:
            ch_events[ch] = ea.normalize_channel_phrases(ch_events[ch], harm_max, harm_min)

    active_at: List[Dict[int, List[Tuple[int, int, int, int]]]] = [{} for _ in range(total_frames)]
    for ch, evs in ch_events.items():
        for sf, ef, note, attn, pan in evs:
            for f in range(sf, ef):
                active_at[f].setdefault(ch, []).append((note, attn, pan, sf))

    tl_lead: List[Optional[Tuple[Tuple[int, ...], int, int]]] = [None] * total_frames
    tl_harm: List[Optional[Tuple[Tuple[int, ...], int, int]]] = [None] * total_frames
    tl_bass: List[Optional[Tuple[Tuple[int, ...], int, int]]] = [None] * total_frames
    drum_hits: Dict[int, Tuple[int, int, int]] = {}

    for f in range(total_frames):
        af = active_at[f]

        used_lead_note: Optional[Tuple[int, int]] = None
        for lc in lead_chs:
            if lc in af:
                best = max(af[lc], key=lambda t: (t[0], t[3]))
                n_clamped = ea.clamp_midi(best[0], lead_min, lead_max)
                tl_lead[f] = ((n_clamped,), max(0, best[1] - 1), 0)
                used_lead_note = (lc, best[0])
                break

        harm_cands: List[Tuple[int, int, int]] = []
        for hc in harm_chs:
            if hc not in af:
                continue
            for note, attn, _pan, _sf in sorted(af[hc], key=lambda t: -t[0]):
                if used_lead_note is not None and used_lead_note == (hc, note):
                    continue
                n_clamped = ea.clamp_midi(note, harm_min, harm_max)
                if all(abs(n_clamped - x[0]) >= 2 for x in harm_cands):
                    harm_cands.append((n_clamped, min(13, attn + 2), 1 if allow_arp else 0))

        if harm_cands:
            if allow_arp and len(harm_cands) >= 2:
                picked = tuple(x[0] for x in harm_cands[:3])
                tl_harm[f] = (picked, harm_cands[0][1], 2)
            else:
                tl_harm[f] = ((harm_cands[0][0],), harm_cands[0][1], 2)

        for bc in bass_chs:
            if bc in af:
                best = min(af[bc], key=lambda t: t[0])
                n_clamped = ea.clamp_midi(best[0], ea.T6W28_MIN_MIDI, 64)
                tl_bass[f] = ((n_clamped,), max(0, best[1]), 1)
                break

    for dc in drum_chs:
        for sf, _ef, note, attn, _pan in ch_events.get(dc, []):
            if sf >= total_frames:
                continue
            if note in (35, 36, 39):
                hit = (0x02, min(12, attn + 2), 1)
                if allow_kick_thump and tl_bass[sf] is None:
                    tl_bass[sf] = ((46,), min(12, attn + 2), 0)
                    if sf + 1 < total_frames and tl_bass[sf + 1] is None:
                        tl_bass[sf + 1] = ((43,), min(13, attn + 4), 0)
            elif note in (38, 40, 43):
                hit = (0x05, max(1, attn + 1), 2)
            elif note in (49, 51, 52, 55, 57):
                hit = (0x04, min(12, attn + 3), 4)
            else:
                hit = (0x04, min(13, attn + 4), 1)
            prev = drum_hits.get(sf)
            if prev is None or hit[1] < prev[1]:
                drum_hits[sf] = hit

    noise_ops: List[bytes] = [bytes([ea.OP_SET_PAN, 0])]
    noise_loop_idx: Optional[int] = None
    f = 0
    while f < total_frames:
        if loop_frame is not None and noise_loop_idx is None and f >= loop_frame:
            noise_loop_idx = len(noise_ops)
        if f in drum_hits:
            ncfg, nattn, ndec = drum_hits[f]
            nxt = f + 1
            while nxt < total_frames and nxt - f < 240:
                if loop_frame is not None and f < loop_frame and nxt == loop_frame:
                    break
                if nxt in drum_hits:
                    break
                nxt += 1
            noise_ops.append(bytes([ea.OP_NOISE, ncfg, nattn, ndec, nxt - f]))
            f = nxt
        else:
            nxt = f + 1
            while nxt < total_frames and nxt - f < 240:
                if loop_frame is not None and f < loop_frame and nxt == loop_frame:
                    break
                if nxt in drum_hits:
                    break
                nxt += 1
            noise_ops.append(bytes([ea.OP_REST, nxt - f]))
            f = nxt

    lead_ops, lead_li = ea.build_tone_ops_from_timeline(
        tl_lead, loop_frame, ea.ENV_PRESETS[cfg["lead_env"]], 0, allow_arp=False
    )
    harm_ops, harm_li = ea.build_tone_ops_from_timeline(
        tl_harm, loop_frame, ea.ENV_PRESETS[cfg["harmony_env"]], 2, allow_arp=allow_arp
    )
    bass_ops, bass_li = ea.build_tone_ops_from_timeline(
        tl_bass, loop_frame, ea.ENV_PRESETS[cfg["bass_env"]], 1, allow_arp=False
    )

    def flatten_ops(ops_list: List[bytes], loop_idx: Optional[int]) -> Tuple[bytes, int]:
        out = bytearray()
        loop_off = 0xFFFF
        for idx_o, chunk in enumerate(ops_list):
            if loop_idx is not None and idx_o == loop_idx:
                loop_off = len(out)
            out.extend(chunk)
        if loop_idx is not None and loop_off == 0xFFFF:
            loop_off = 0
        out.append(ea.OP_END)
        return bytes(out), loop_off

    f0, l0 = flatten_ops(lead_ops, lead_li)
    f1, l1 = flatten_ops(harm_ops, harm_li)
    f2, l2 = flatten_ops(bass_ops, bass_li)
    f3, l3 = flatten_ops(noise_ops, noise_loop_idx)

    return {
        "name": track_name,
        "enum": cfg["enum"],
        "bank": cfg["bank"],
        "song_id": cfg["song_id"],
        "total_frames": total_frames,
        "loop_frame": loop_frame,
        "flat_bytes": len(f0) + len(f1) + len(f2) + len(f3),
        "flat_channels": [(f0, l0), (f1, l1), (f2, l2), (f3, l3)],
    }


def _dominant_midi_in_pcm(
    samples: Tuple[int, ...],
    sr: float,
    lo_m: int = 48,
    hi_m: int = 98,
    window: str = "rect",
) -> int:
    """
    Alias-free full-rate Goertzel DFT pitch detector over contiguous PCM samples.
    Removes DC mean before evaluating candidate MIDI bins at the true sample rate `sr`.
    Supports `window="rect"` (default rectangular window) or `window="hann"`.
    """
    n = len(samples)
    if n < 2:
        return 72
    mean = sum(samples) / n
    if window == "hann":
        inv = 2.0 * math.pi / (n - 1)
        data = [(samples[i] - mean) * (0.5 - 0.5 * math.cos(inv * i)) for i in range(n)]
    else:
        data = [samples[i] - mean for i in range(n)]

    best_m = 72
    best_p = -1.0
    for m in range(lo_m, hi_m + 1):
        hz = 440.0 * (2.0 ** ((m - 69.0) / 12.0))
        if hz > sr * 0.45:
            continue
        w = 2.0 * math.pi * hz / sr
        cw = math.cos(w)
        sw = math.sin(w)
        coeff = 2.0 * cw
        s1 = 0.0
        s2 = 0.0
        for x in data:
            s0 = x + coeff * s1 - s2
            s2 = s1
            s1 = s0
        re = s1 - s2 * cw
        im = s2 * sw
        p = re * re + im * im
        if p > best_p:
            best_p = p
            best_m = m
    return ea.clamp_midi(best_m, ea.T6W28_MIN_MIDI, ea.T6W28_MAX_MIDI)


def compile_sa1_sfx(m4a: Sa1M4aRom, spec: Dict[str, Any]) -> Tuple[int, bytes]:
    """
    Compile one SA1 Europe ROM SFX into compact Z80 T6W28 bytecode (<= ~24 bytes per SFX
    so all 18 SFX fit in Z80 RAM 0x0800..0x09FF, 512 bytes total).
    Returns (channel_slot, bytecode_bytes).
    """
    ch_slot = int(spec["channel"])
    sid = int(spec["song_id"])
    method = spec["method"]

    if method == "m4a_pcm_to_psg":
        sr, pcm = m4a.read_pcm_wave(sid)
        # Trim trailing silence (< 5% peak)
        peak = max((abs(x) for x in pcm), default=1)
        thresh = max(3, peak // 16)
        end_i = len(pcm)
        while end_i > 64 and abs(pcm[end_i - 1]) < thresh:
            end_i -= 1
        active = pcm[:end_i]
        slices = int(spec.get("slices", 2))
        total_f = int(spec.get("frame_len", 16))
        env_id = ea.ENV_PRESETS[spec.get("env", "sfx_decay")]
        seg_len = max(32, len(active) // slices)
        win_mode = str(spec.get("window", "rect"))
        pitches: List[int] = []
        for s in range(slices):
            seg = active[s * seg_len : min(len(active), (s + 1) * seg_len)]
            pitches.append(_dominant_midi_in_pcm(seg, sr, window=win_mode))
        ops = bytearray([ea.OP_SET_ENV, env_id, ea.OP_SET_PAN, 0, ea.OP_SET_VOL, 0])
        if spec.get("slide", False) and len(pitches) >= 2:
            ops.extend((ea.OP_PITCH_SLIDE, pitches[0], pitches[-1], max(4, min(30, total_f))))
        else:
            per_f = max(2, total_f // len(pitches))
            durs: List[int] = [
                per_f if idx_p + 1 < len(pitches) else max(per_f, total_f - per_f * (len(pitches) - 1))
                for idx_p in range(len(pitches))
            ]
            if spec.get("merge_notes", False):
                merged: List[Tuple[int, int]] = []
                for m, dur in zip(pitches, durs):
                    if merged and merged[-1][0] == m and merged[-1][1] + dur <= 30:
                        merged[-1] = (m, merged[-1][1] + dur)
                    else:
                        merged.append((m, min(30, dur)))
                for m, dur in merged:
                    ops.extend((ea.OP_NOTE, m, dur))
            else:
                for m, dur in zip(pitches, durs):
                    ops.extend((ea.OP_NOTE, m, min(30, dur)))
        ops.append(ea.OP_END)
        return ch_slot, bytes(ops)

    # Direct m4a note / pitch-bend / noise sequence extraction
    seq = m4a.parse_song(sid)
    notes = seq["notes"]
    if "track" in spec:
        trk = int(spec["track"])
        notes = [n for n in notes if n["ch"] == trk]
    max_notes = int(spec.get("max_notes", 6))
    notes = notes[:max_notes]

    pb_list = seq["pb_events"]
    is_noise = (ch_slot == 3) or any(n["vtype"] in (4, 12) for n in notes)
    ops = bytearray()

    if is_noise:
        ops.extend((ea.OP_SET_PAN, 0))
        if pb_list and notes:
            # Read GBA CGB noise voice LFSR mode (wav: 0=white 15-bit, 1=metallic 7-bit)
            # and envelope release directly from SA1 Europe ROM voicegroup.
            cur_f = 0
            vg_ptr = seq["vg_ptr"]
            for ni, ev in enumerate(notes):
                sf = ea.quantize_to_frames(ev["start_sec"])
                if ni > 0 and sf > cur_f:
                    ops.extend((ea.OP_REST, min(30, sf - cur_f)))
                    cur_f = sf
                elif ni > 0 and sf < cur_f:
                    sf = cur_f
                ch_pbs = [(t, pb) for (t, c, pb) in pb_list if c == ev["ch"]]
                is_last = (ni + 1 == len(notes))
                if is_last:
                    last_pb_sec = max((t for (t, _pb) in ch_pbs), default=ev["end_sec"])
                    end_sec_eff = max(ev["end_sec"], last_pb_sec)
                else:
                    nxt_start = notes[ni + 1]["start_sec"]
                    end_sec_eff = min(ev["end_sec"], nxt_start)
                noise_wav = 0
                noise_rel = 2
                if 0x08000000 <= vg_ptr < 0x08800000:
                    voff = (vg_ptr - 0x08000000) + ev["prog"] * 12
                    if 0 <= voff <= len(m4a.rom) - 12:
                        noise_wav = struct.unpack_from("<I", m4a.rom, voff + 4)[0]
                        noise_rel = m4a.rom[voff + 11]
                max_dur = 24 if noise_rel == 0 else 32
                min_dur = 12 if len(notes) == 1 else 2
                dur = max(min_dur, min(max_dur, ea.quantize_to_frames(end_sec_eff) - sf))
                attn = ea.vol_to_attn(ev["vel"], ev["vol"], boost=2) & 0x0F
                if noise_wav == 1:
                    # Bit 4 selects T6W28 periodic/metallic noise (0xE3) in OP_NOISE_SLIDE.
                    attn |= 0x10
                note_pbs = [
                    pb for (t, pb) in ch_pbs
                    if ev["start_sec"] - 0.02 <= t <= end_sec_eff + 0.02
                ]
                n_start = ea.clamp_midi(ev["note"] + int(round(ev["pb_start"])), 48, 96)
                n_end = ea.clamp_midi(ev["note"] + int(round(note_pbs[-1] if note_pbs else ev["pb_start"])), 48, 96)
                if n_end == n_start:
                    n_end = ea.clamp_midi(n_start - 12 if noise_wav == 1 else n_start + 12, 48, 96)
                ops.extend((ea.OP_NOISE_SLIDE, n_start, n_end, attn, dur))
                cur_f = sf + dur
        else:
            dur_f = max(10, min(32, ea.quantize_to_frames(seq["duration_sec"])))
            attn = ea.vol_to_attn(notes[0]["vel"], notes[0]["vol"], boost=2) if notes else 1
            decay = 5 if sid == 146 else 3
            ops.extend((ea.OP_NOISE, 0x06, attn, decay, dur_f))
        ops.append(ea.OP_END)
        return 3, bytes(ops)

    # Melodic / pitched square SFX
    ops.extend((ea.OP_SET_ENV, ea.ENV_PRESETS["sfx_flat"], ea.OP_SET_PAN, 0))
    cur_f = 0
    cur_attn = -1
    for ev in notes:
        sf = ea.quantize_to_frames(ev["start_sec"])
        ef = max(sf + 1, ea.quantize_to_frames(ev["end_sec"]))
        if sf > cur_f:
            ops.extend((ea.OP_REST, min(30, sf - cur_f)))
        dur = max(1, min(30, ef - sf))
        attn = ea.vol_to_attn(ev["vel"], ev["vol"], boost=2)
        if attn != cur_attn:
            ops.extend((ea.OP_SET_VOL, attn))
            cur_attn = attn
        note_pbs = [pb for (t, c, pb) in pb_list if c == ev["ch"] and ev["start_sec"] - 0.01 <= t <= ev["end_sec"] + 0.02]
        n_start = ea.clamp_midi(ev["note"] + int(round(ev["pb_start"])), ea.T6W28_MIN_MIDI, ea.T6W28_MAX_MIDI)
        if note_pbs:
            n_end = ea.clamp_midi(ev["note"] + int(round(note_pbs[-1])), ea.T6W28_MIN_MIDI, ea.T6W28_MAX_MIDI)
            if n_end != n_start:
                ops.extend((ea.OP_PITCH_SLIDE, n_start, n_end, dur))
            else:
                ops.extend((ea.OP_NOTE, n_start, dur))
        else:
            ops.extend((ea.OP_NOTE, n_start, dur))
        cur_f = sf + dur
    ops.append(ea.OP_END)
    return ch_slot, bytes(ops)


def _fmt_u8_array(name: str, len_macro: str, data: bytes) -> str:
    rows = []
    for i in range(0, len(data), 16):
        rows.append("    " + ", ".join(f"0x{b:02X}u" for b in data[i : i + 16]))
    return f"const sn_u8 {name}[{len_macro}] = {{\n" + ",\n".join(rows) + "\n};"


def main() -> int:
    rom, rom_sha = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    mix_cfg = json.loads(MIX_CONFIG_PATH.read_text(encoding="utf-8"))
    song_table_off = int(mix_cfg["rom_song_table_offset"], 0)
    layers_cfg = mix_cfg.get("arrangement_layers", {})

    m4a = Sa1M4aRom(rom, song_table_off)
    sources = [
        (SA1_EU_ROM, rom_sha),
        MIX_CONFIG_PATH,
    ]
    authored_layers = [k for k, v in layers_cfg.items() if v.get("authored")]
    prov_notes = [
        f"m4a_song_table=0x{song_table_off:06X}",
        f"authored_arrangement_layers={','.join(authored_layers) if authored_layers else 'none'}",
    ]

    z1_tracks: List[Dict[str, Any]] = []
    imz_tracks: List[Dict[str, Any]] = []
    aiz_tracks: List[Dict[str, Any]] = []
    z6_tracks: List[Dict[str, Any]] = []
    z7_tracks: List[Dict[str, Any]] = []
    print("=== Extracting SA1 Europe m4a BGM -> NGPC T6W28 Bytecode ===")
    for tname, tcfg in mix_cfg["tracks"].items():
        tr = compile_sa1_bgm_track(m4a, tname, tcfg, layers_cfg)
        print(
            f"  {tname:<20s} song={tr['song_id']:2d} bank={tr['bank']:<5s} "
            f"frames={tr['total_frames']:4d} loop={str(tr['loop_frame']):<4s} flat={tr['flat_bytes']:5d} B"
        )
        if tr["bank"] == "zone1":
            z1_tracks.append(tr)
        elif tr["bank"] == "imz":
            imz_tracks.append(tr)
        elif tr["bank"] == "aiz":
            aiz_tracks.append(tr)
        elif tr["bank"] == "z6":
            z6_tracks.append(tr)
        elif tr["bank"] == "z7":
            z7_tracks.append(tr)
        else:
            raise ValueError(f"Unknown audio bank {tr['bank']!r} for track {tname!r}")

    # Compile all 18 resident Z80 PSG SFX from SA1 Europe ROM
    print("\n=== Extracting SA1 Europe m4a SFX -> Z80 Resident Bank ===")
    sfx_defs: List[Tuple[int, bytes]] = []
    pcm_conv_count = 0
    seq_conv_count = 0
    for spec in mix_cfg["sfx"]:
        ch_slot, raw_ops = compile_sa1_sfx(m4a, spec)
        sfx_defs.append((ch_slot, raw_ops))
        if spec["method"] == "m4a_pcm_to_psg":
            pcm_conv_count += 1
        else:
            seq_conv_count += 1
        print(
            f"  {spec['id']:2d}: {spec['enum']:<20s} song={spec['song_id']:3d} "
            f"[{spec['method']:<14s}] ch={ch_slot} bytes={len(raw_ops):2d}"
        )

    Z80_SFX_BASE = 0x0800
    sfx_hdr_size = (len(sfx_defs) + 1) * 2
    sfx_blob = bytearray(sfx_hdr_size)
    for idx, (ch_slot, raw_ops) in enumerate(sfx_defs, start=1):
        addr = Z80_SFX_BASE + len(sfx_blob)
        struct.pack_into("<H", sfx_blob, idx * 2, addr)
        sfx_blob.append(ch_slot & 3)
        sfx_blob.extend(raw_ops)

    assert len(sfx_blob) <= 512, f"Z80 SFX blob {len(sfx_blob)} exceeds 512 B window (0x0800..0x09FF)!"

    # Pack zone1_audio_bank blob
    z1_blob = bytearray()
    z1_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []
    for tr in z1_tracks:
        ch_meta = []
        for raw, loff in tr["flat_channels"]:
            off = len(z1_blob)
            z1_blob.extend(raw)
            ch_meta.append((off, len(raw), loff))
        z1_descs.append((tr["enum"], ch_meta))
    assert len(z1_blob) < 65536, f"zone1_audio_bank blob {len(z1_blob)} >= 65536!"

    # Pack imz_audio_bank blob
    imz_blob = bytearray()
    imz_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []
    for tr in imz_tracks:
        ch_meta = []
        for raw, loff in tr["flat_channels"]:
            off = len(imz_blob)
            imz_blob.extend(raw)
            ch_meta.append((off, len(raw), loff))
        imz_descs.append((tr["enum"], ch_meta))
    assert len(imz_blob) < 65536, f"imz_audio_bank blob {len(imz_blob)} >= 65536!"

    # Pack aiz_audio_bank blob (Chip 1 f_const2)
    aiz_blob = bytearray()
    aiz_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []
    for tr in aiz_tracks:
        ch_meta = []
        for raw, loff in tr["flat_channels"]:
            off = len(aiz_blob)
            aiz_blob.extend(raw)
            ch_meta.append((off, len(raw), loff))
        aiz_descs.append((tr["enum"], ch_meta))
    assert len(aiz_blob) < 65536, f"aiz_audio_bank blob {len(aiz_blob)} >= 65536!"

    # Pack z6_audio_bank blob (Chip 1 f_const2)
    z6_blob = bytearray()
    z6_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []
    for tr in z6_tracks:
        ch_meta = []
        for raw, loff in tr["flat_channels"]:
            off = len(z6_blob)
            z6_blob.extend(raw)
            ch_meta.append((off, len(raw), loff))
        z6_descs.append((tr["enum"], ch_meta))
    assert len(z6_blob) < 65536, f"z6_audio_bank blob {len(z6_blob)} >= 65536!"

    # Pack z7_audio_bank blob (Chip 1 f_const2)
    z7_blob = bytearray()
    z7_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []
    for tr in z7_tracks:
        ch_meta = []
        for raw, loff in tr["flat_channels"]:
            off = len(z7_blob)
            z7_blob.extend(raw)
            ch_meta.append((off, len(raw), loff))
        z7_descs.append((tr["enum"], ch_meta))
    assert len(z7_blob) < 65536, f"z7_audio_bank blob {len(z7_blob)} >= 65536!"

    GEN_DIR.mkdir(parents=True, exist_ok=True)

    # Emit zone1_audio_bank.{h,c}
    z1_h = GEN_DIR / "zone1_audio_bank.h"
    z1_c = GEN_DIR / "zone1_audio_bank.c"
    h_lines = [
        "#ifndef ZONE1_AUDIO_BANK_H",
        "#define ZONE1_AUDIO_BANK_H",
        "",
        '#include "../../src/core/sn_types.h"',
        "",
        "#ifndef SN_BGM_NONE",
        "#define SN_BGM_NONE       0u",
        "#endif",
    ]
    for i, tr in enumerate(z1_tracks, start=1):
        h_lines.append(f"#ifndef {tr['enum']}")
        h_lines.append(f"#define {tr['enum']:18s}{i}u")
        h_lines.append("#endif")
    h_lines += [
        f"#define SN_BGM_COUNT      {len(z1_tracks)}u",
        f"#define SN_Z80_SFX_LEN    {len(sfx_blob)}u",
        f"#define SN_BGM_BLOB_LEN   {len(z1_blob)}u",
        "",
        "typedef struct SnBgmChanDesc {",
        "    sn_u16 off;",
        "    sn_u16 len;",
        "    sn_u16 loop_off; /* 0xFFFF = one-shot (no loop) */",
        "} SnBgmChanDesc;",
        "",
        "typedef struct SnBgmSongDesc {",
        "    SnBgmChanDesc ch[4];",
        "} SnBgmSongDesc;",
        "",
        "extern const sn_u8 g_z1_sfx_z80_blob[SN_Z80_SFX_LEN];",
        "extern const sn_u8 g_z1_bgm_blob[SN_BGM_BLOB_LEN];",
        "extern const SnBgmSongDesc g_z1_bgm_songs[SN_BGM_COUNT];",
        "",
        "#endif /* ZONE1_AUDIO_BANK_H */",
        "",
    ]
    z1_h.write_text("\n".join(h_lines), encoding="utf-8", newline="\n")
    provenance.stamp(z1_h, sources, generator="tools/extract_sa1_audio.py", notes=prov_notes)

    c_lines = [
        '#include "zone1_audio_bank.h"',
        "",
        _fmt_u8_array("g_z1_sfx_z80_blob", "SN_Z80_SFX_LEN", bytes(sfx_blob)),
        "",
        _fmt_u8_array("g_z1_bgm_blob", "SN_BGM_BLOB_LEN", bytes(z1_blob)),
        "",
        "const SnBgmSongDesc g_z1_bgm_songs[SN_BGM_COUNT] = {",
    ]
    for ename, ch_meta in z1_descs:
        c_lines.append(f"    {{ /* {ename} */ {{")
        for off, ln, loff in ch_meta:
            c_lines.append(f"        {{ {off}u, {ln}u, 0x{loff:04X}u }},")
        c_lines.append("    } },")
    c_lines += ["};", ""]
    z1_c.write_text("\n".join(c_lines), encoding="utf-8", newline="\n")
    provenance.stamp(z1_c, sources, generator="tools/extract_sa1_audio.py", notes=prov_notes)

    # Emit imz_audio_bank.{h,c}
    imz_h = GEN_DIR / "imz_audio_bank.h"
    imz_c = GEN_DIR / "imz_audio_bank.c"
    imz_h.write_text(
        f"""#ifndef IMZ_AUDIO_BANK_H
#define IMZ_AUDIO_BANK_H

#include "zone1_audio_bank.h"

#ifndef SN_BGM_IMZ_1
#define SN_BGM_IMZ_1        (SN_BGM_COUNT + 1u)
#endif
#ifndef SN_BGM_IMZ_2
#define SN_BGM_IMZ_2        (SN_BGM_COUNT + 2u)
#endif
#define SN_IMZ_BGM_COUNT    {len(imz_tracks)}u
#define SN_IMZ_BGM_BLOB_LEN {len(imz_blob)}u

extern const sn_u8 g_imz_bgm_blob[SN_IMZ_BGM_BLOB_LEN];
extern const SnBgmSongDesc g_imz_bgm_songs[SN_IMZ_BGM_COUNT];

#endif /* IMZ_AUDIO_BANK_H */
""",
        encoding="utf-8",
        newline="\n",
    )
    provenance.stamp(imz_h, sources, generator="tools/extract_sa1_audio.py", notes=prov_notes)

    imz_c_lines = [
        '#include "imz_audio_bank.h"',
        "",
        _fmt_u8_array("g_imz_bgm_blob", "SN_IMZ_BGM_BLOB_LEN", bytes(imz_blob)),
        "",
        "const SnBgmSongDesc g_imz_bgm_songs[SN_IMZ_BGM_COUNT] = {",
    ]
    for ename, ch_meta in imz_descs:
        imz_c_lines.append(f"    {{ /* {ename} */ {{")
        for off, ln, loff in ch_meta:
            imz_c_lines.append(f"        {{ {off}u, {ln}u, 0x{loff:04X}u }},")
        imz_c_lines.append("    } },")
    imz_c_lines += ["};", ""]
    imz_c.write_text("\n".join(imz_c_lines), encoding="utf-8", newline="\n")
    provenance.stamp(imz_c, sources, generator="tools/extract_sa1_audio.py", notes=prov_notes)

    # Emit aiz_audio_bank.{h,c} (placed in Chip 1 f_const2)
    aiz_h = GEN_DIR / "aiz_audio_bank.h"
    aiz_c = GEN_DIR / "aiz_audio_bank.c"
    aiz_notes = prov_notes + ["rom_placement=chip1:f_const2"]
    aiz_h_lines = [
        "#ifndef AIZ_AUDIO_BANK_H",
        "#define AIZ_AUDIO_BANK_H",
        "",
        '#include "imz_audio_bank.h"',
        "",
    ]
    for i, tr in enumerate(aiz_tracks, start=1):
        aiz_h_lines.append(f"#ifndef {tr['enum']}")
        aiz_h_lines.append(f"#define {tr['enum']:19s}(SN_BGM_COUNT + SN_IMZ_BGM_COUNT + {i}u)")
        aiz_h_lines.append("#endif")
    aiz_h_lines += [
        f"#define SN_AIZ_BGM_COUNT   {len(aiz_tracks)}u",
        f"#define SN_AIZ_BGM_BLOB_LEN {len(aiz_blob)}u",
        "",
        "extern const sn_u8 g_aiz_bgm_blob[SN_AIZ_BGM_BLOB_LEN];",
        "extern const SnBgmSongDesc g_aiz_bgm_songs[SN_AIZ_BGM_COUNT];",
        "",
        "#endif /* AIZ_AUDIO_BANK_H */",
        "",
    ]
    aiz_h.write_text("\n".join(aiz_h_lines), encoding="utf-8", newline="\n")
    provenance.stamp(aiz_h, sources, generator="tools/extract_sa1_audio.py", notes=aiz_notes)

    aiz_c_lines = [
        '#include "aiz_audio_bank.h"',
        "",
        "#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)",
        "#pragma section const f_const2",
        "#endif",
        "",
        _fmt_u8_array("g_aiz_bgm_blob", "SN_AIZ_BGM_BLOB_LEN", bytes(aiz_blob)),
        "",
        "const SnBgmSongDesc g_aiz_bgm_songs[SN_AIZ_BGM_COUNT] = {",
    ]
    for ename, ch_meta in aiz_descs:
        aiz_c_lines.append(f"    {{ /* {ename} */ {{")
        for off, ln, loff in ch_meta:
            aiz_c_lines.append(f"        {{ {off}u, {ln}u, 0x{loff:04X}u }},")
        aiz_c_lines.append("    } },")
    aiz_c_lines += [
        "};",
        "",
        "#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)",
        "#pragma section const f_const",
        "#endif",
        "",
    ]
    aiz_c.write_text("\n".join(aiz_c_lines), encoding="utf-8", newline="\n")
    provenance.stamp(aiz_c, sources, generator="tools/extract_sa1_audio.py", notes=aiz_notes)

    # Emit z6_audio_bank.{h,c} (placed in Chip 1 f_const2)
    z6_h = GEN_DIR / "z6_audio_bank.h"
    z6_c = GEN_DIR / "z6_audio_bank.c"
    z6_notes = prov_notes + ["rom_placement=chip1:f_const2"]
    z6_h_lines = [
        "#ifndef Z6_AUDIO_BANK_H",
        "#define Z6_AUDIO_BANK_H",
        "",
        '#include "aiz_audio_bank.h"',
        "",
    ]
    for i, tr in enumerate(z6_tracks, start=1):
        z6_h_lines.append(f"#ifndef {tr['enum']}")
        z6_h_lines.append(
            f"#define {tr['enum']:19s}(SN_BGM_COUNT + SN_IMZ_BGM_COUNT + SN_AIZ_BGM_COUNT + {i}u)"
        )
        z6_h_lines.append("#endif")
    z6_h_lines += [
        f"#define SN_Z6_BGM_COUNT    {len(z6_tracks)}u",
        f"#define SN_Z6_BGM_BLOB_LEN {len(z6_blob)}u",
        "",
        "extern const sn_u8 g_z6_bgm_blob[SN_Z6_BGM_BLOB_LEN];",
        "extern const SnBgmSongDesc g_z6_bgm_songs[SN_Z6_BGM_COUNT];",
        "",
        "#endif /* Z6_AUDIO_BANK_H */",
        "",
    ]
    z6_h.write_text("\n".join(z6_h_lines), encoding="utf-8", newline="\n")
    provenance.stamp(z6_h, sources, generator="tools/extract_sa1_audio.py", notes=z6_notes)

    z6_c_lines = [
        '#include "z6_audio_bank.h"',
        "",
        "#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)",
        "#pragma section const f_const2",
        "#endif",
        "",
        _fmt_u8_array("g_z6_bgm_blob", "SN_Z6_BGM_BLOB_LEN", bytes(z6_blob)),
        "",
        "const SnBgmSongDesc g_z6_bgm_songs[SN_Z6_BGM_COUNT] = {",
    ]
    for ename, ch_meta in z6_descs:
        z6_c_lines.append(f"    {{ /* {ename} */ {{")
        for off, ln, loff in ch_meta:
            z6_c_lines.append(f"        {{ {off}u, {ln}u, 0x{loff:04X}u }},")
        z6_c_lines.append("    } },")
    z6_c_lines += [
        "};",
        "",
        "#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)",
        "#pragma section const f_const",
        "#endif",
        "",
    ]
    z6_c.write_text("\n".join(z6_c_lines), encoding="utf-8", newline="\n")
    provenance.stamp(z6_c, sources, generator="tools/extract_sa1_audio.py", notes=z6_notes)

    # Emit z7_audio_bank.{h,c} (placed in Chip 1 f_const2)
    z7_h = GEN_DIR / "z7_audio_bank.h"
    z7_c = GEN_DIR / "z7_audio_bank.c"
    z7_notes = prov_notes + ["rom_placement=chip1:f_const2"]
    z7_h_lines = [
        "#ifndef Z7_AUDIO_BANK_H",
        "#define Z7_AUDIO_BANK_H",
        "",
        '#include "z6_audio_bank.h"',
        "",
    ]
    for i, tr in enumerate(z7_tracks, start=1):
        z7_h_lines.append(f"#ifndef {tr['enum']}")
        z7_h_lines.append(
            f"#define {tr['enum']:22s}(SN_BGM_COUNT + SN_IMZ_BGM_COUNT + SN_AIZ_BGM_COUNT + SN_Z6_BGM_COUNT + {i}u)"
        )
        z7_h_lines.append("#endif")
    z7_h_lines += [
        f"#define SN_Z7_BGM_COUNT       {len(z7_tracks)}u",
        f"#define SN_Z7_BGM_BLOB_LEN    {len(z7_blob)}u",
        "",
        "extern const sn_u8 g_z7_bgm_blob[SN_Z7_BGM_BLOB_LEN];",
        "extern const SnBgmSongDesc g_z7_bgm_songs[SN_Z7_BGM_COUNT];",
        "",
        "#endif /* Z7_AUDIO_BANK_H */",
        "",
    ]
    z7_h.write_text("\n".join(z7_h_lines), encoding="utf-8", newline="\n")
    provenance.stamp(z7_h, sources, generator="tools/extract_sa1_audio.py", notes=z7_notes)

    z7_c_lines = [
        '#include "z7_audio_bank.h"',
        "",
        "#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)",
        "#pragma section const f_const2",
        "#endif",
        "",
        _fmt_u8_array("g_z7_bgm_blob", "SN_Z7_BGM_BLOB_LEN", bytes(z7_blob)),
        "",
        "const SnBgmSongDesc g_z7_bgm_songs[SN_Z7_BGM_COUNT] = {",
    ]
    for ename, ch_meta in z7_descs:
        z7_c_lines.append(f"    {{ /* {ename} */ {{")
        for off, ln, loff in ch_meta:
            z7_c_lines.append(f"        {{ {off}u, {ln}u, 0x{loff:04X}u }},")
        z7_c_lines.append("    } },")
    z7_c_lines += [
        "};",
        "",
        "#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)",
        "#pragma section const f_const",
        "#endif",
        "",
    ]
    z7_c.write_text("\n".join(z7_c_lines), encoding="utf-8", newline="\n")
    provenance.stamp(z7_c, sources, generator="tools/extract_sa1_audio.py", notes=z7_notes)

    print(
        f"\n[sa1_audio] Exported zone1_audio_bank ({len(z1_blob)} B, {len(z1_tracks)} songs), "
        f"imz_audio_bank ({len(imz_blob)} B, {len(imz_tracks)} songs), "
        f"aiz_audio_bank ({len(aiz_blob)} B, {len(aiz_tracks)} songs, chip1:f_const2), "
        f"z6_audio_bank ({len(z6_blob)} B, {len(z6_tracks)} songs, chip1:f_const2), "
        f"z7_audio_bank ({len(z7_blob)} B, {len(z7_tracks)} songs, chip1:f_const2), "
        f"Z80 SFX ({len(sfx_blob)}/512 B: {seq_conv_count} m4a_seq + {pcm_conv_count} m4a_pcm_to_psg, 0 hand-written)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
