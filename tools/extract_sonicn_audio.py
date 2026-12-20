#!/usr/bin/env python3
"""
Sonic Devanced - Stage 1 SonicN KCMA Audio Extractor & NGPC T6W28 Compiler.

Reads retail Nokia N-Gage SonicN v1.0.14 KCMA archives (snd000.bin..snd099.bin),
decodes exact MIDI sequences (PPQN=240, default BPM=120, 0xFA => arg+60) and
8-bit/16-bit EVAW PCM samples, and compiles:
  1. 4-channel True-Stereo NGPC T6W28 BGM bytecode (supporting both Smart Hybrid
     and Clean Game Gear / Master System 3-voice mixing modes, with repeating-bar
     CALL/RET pattern compression sized for Z80's 4 KB RAM).
  2. Native Z80 PSG SFX streams (from KCMA Bank 0x0A synth/pitch-bend sequences)
     plus verbatim 4/8 kHz 8-bit unsigned PCM DAC SFX (from KCMA Bank 0x02 EVAW).

Zero modifications are made to the NGPC ROM in Stage 1; outputs go strictly to
build/audio_preview/ for PC .wav audition via tools/preview_t6w28.py.
"""

from __future__ import annotations

import base64
import json
import math
import pathlib
import struct
import sys
from typing import Any, Dict, List, Optional, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))
import provenance

RETAIL_DIR = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14" / "system" / "apps" / "sonicn"
MIX_CONFIG_PATH = pathlib.Path(__file__).resolve().parent / "sonicn_bgm_mix.json"
OUT_DIR = REPO_ROOT / "build" / "audio_preview"

# NGPC T6W28 hardware clock: F = 3,072,000 / (32 * n) = 96,000 / n, n in [1..1023]
# Lowest playable MIDI note on T6W28 is A2 (MIDI 45 = 110.0 Hz -> n = 873; G2 = 98 Hz -> n = 980; F#2 = 92.5 -> 1038 out of range)
T6W28_MIN_MIDI = 43   # G2 (~98 Hz, n = 980)
T6W28_MAX_MIDI = 100  # E7 (~2637 Hz, n = 36)

# Target Z80 bytecode opcodes (shared between compiler, PC previewer, and Stage 2 Z80 driver)
OP_END        = 0x00  # End of channel stream (or jump to loop offset if looping)
OP_REST       = 0x01  # <dur_frames:u8>
OP_NOTE       = 0x02  # <midi_note:u8> <dur_frames:u8>
OP_ARP        = 0x03  # <n0:u8> <n1:u8> <n2:u8> <step_frames:u8> <dur_frames:u8>  (n2=0 for 2-note arp)
OP_NOISE      = 0x04  # <cfg:u8> <attn:u8> <decay_speed:u8> <dur_frames:u8>
OP_SET_VOL    = 0x05  # <attn_0_15:u8>
OP_SET_PAN    = 0x06  # <pan:u8> (0=center, 1=left_bias, 2=right_bias, 3=hard_L, 4=hard_R)
OP_SET_ENV    = 0x07  # <env_id:u8>
OP_LOOP_MARK  = 0x08  # Marks exact loop target offset in stream
OP_CALL       = 0x09  # <pat_id:u8> (invoke 1-level deduplicated phrase subroutine)
OP_RET        = 0x0A  # Return from phrase subroutine
OP_PITCH_SLIDE = 0x0B # <midi_start:u8> <midi_end:u8> <dur_frames:u8> (for pitch-bent SFX / kicks)
OP_NOISE_SLIDE = 0x0C # <midi_start:u8> <midi_end:u8> <attn:u8> <dur_frames:u8> (T6W28 Tone2-tracked swept white noise)

ENV_PRESETS = {
    "clean":       0,
    "lead_bright": 1,
    "brass":       2,
    "steel_pluck": 3,
    "pluck":       4,
    "arp_sharp":   5,
    "bass":        6,
    "bass_punch":  7,
    "sfx_flat":    8,
    "sfx_decay":   9,
}

# Core Zone 1 SFX manifest (verified against SA1/SonicN songs.h and KCMA Bank 0x0A / Bank 0x02)
CORE_SFX_SPECS = [
    ("se_ring",           "snd000.bin", 102, "dac"),
    ("se_jump",           "snd001.bin", 116, "psg"),
    ("se_spin_attack",    "snd001.bin", 109, "dac"),
    ("se_spindash_rel",   "snd001.bin", 110, "psg"),
    ("se_somersault",     "snd001.bin", 112, "psg"),
    ("se_insta_shield",   "snd001.bin", 113, "psg"),
    ("se_brake",          "snd001.bin", 115, "psg"),
    ("se_spring",         "snd001.bin", 170, "psg"),
    ("se_checkpoint",     "snd001.bin", 169, "psg"),
    ("se_rings_lost",     "snd001.bin", 118, "dac"),
    ("se_explosion",      "snd001.bin", 144, "psg"),
    ("se_menu_move",      "snd000.bin", 108, "psg"),
    ("se_menu_select",    "snd000.bin", 106, "psg"),
]


def midi_to_t6w28_div(midi_float: float) -> int:
    hz = 440.0 * (2.0 ** ((midi_float - 69.0) / 12.0))
    n = int(round(96000.0 / max(1.0, hz)))
    return max(1, min(1023, n))


def clamp_midi(note: int, lo: int, hi: int) -> int:
    while note < lo:
        note += 12
    while note > hi:
        note -= 12
    return max(T6W28_MIN_MIDI, min(T6W28_MAX_MIDI, note))


class KcmaBank:
    """Parser for a single retail SonicN KCMA file (snd000.bin .. snd099.bin)."""

    def __init__(self, path: pathlib.Path) -> None:
        self.path = path
        self.data, self.sha256 = provenance.verify_and_read(path, "sonicn")
        if self.data[:4] != b"KCMA":
            raise ValueError(f"{path} is not a valid KCMA archive")
        u = struct.unpack_from("<8I", self.data, 0)
        self.seq_off = u[4] & 0x3FFFFF
        self.seq_cnt = u[4] >> 22
        self.inst_off = u[5] & 0x3FFFFF
        self.inst_cnt = u[5] >> 22
        self.wav_off = u[7] & 0x3FFFFF
        self.wav_cnt = u[7] >> 22

        # Sequence directory: song_id -> (start_off, end_off)
        raw_seqs = []
        for i in range(self.seq_cnt):
            v = struct.unpack_from("<I", self.data, self.seq_off + i * 4)[0]
            raw_seqs.append((v >> 22, v & 0x3FFFFF))
        self.seqs: Dict[int, Tuple[int, int]] = {}
        for i, (sid, off) in enumerate(raw_seqs):
            nxt = raw_seqs[i + 1][1] if i + 1 < len(raw_seqs) else self.inst_off
            self.seqs[sid] = (off, nxt)

        # EVAW sample directory: wav_id -> (sr, loop_start, n_samples, flags, base_note, pcm_bytes_off)
        raw_wavs = []
        for i in range(self.wav_cnt):
            v = struct.unpack_from("<I", self.data, self.wav_off + i * 4)[0]
            raw_wavs.append((v >> 22, v & 0x3FFFFF))
        self.wavs: Dict[int, Dict[str, Any]] = {}
        for wid, woff in raw_wavs:
            if self.data[woff : woff + 4] != b"EVAW":
                continue
            sr, ls, slen = struct.unpack_from("<HHI", self.data, woff + 4)
            flags, base = self.data[woff + 12], self.data[woff + 13]
            self.wavs[wid] = {
                "sr": sr,
                "loop_start": ls,
                "len": slen,
                "flags": flags,
                "base_note": base,
                "pcm_off": woff + 16,
            }

        # Instrument directory: (bank_id, prog_id) -> record
        self.insts: Dict[Tuple[int, int], Dict[str, Any]] = {}
        for i in range(self.inst_cnt):
            rec = self.data[self.inst_off + i * 16 : self.inst_off + (i + 1) * 16]
            key = (rec[2], rec[3])
            self.insts[key] = {
                "param": rec[0],
                "sub": rec[1],
                "bank": rec[2],
                "prog": rec[3],
                "mode": rec[4],  # 0=PCM, 1=DrumPCM, 2=PSG Noise, 3=PSG Square, 4=DrumKit
                "adsr": list(rec[5:9]),
            }

    def decode_wav_u8(self, wav_id: int) -> Tuple[int, bytes]:
        """Decode an EVAW sample to 8-bit unsigned PCM (0..255, center 128) for NGPC DAC."""
        w = self.wavs[wav_id]
        sr = w["sr"]
        slen = w["len"]
        off = w["pcm_off"]
        if w["flags"] & 2:
            # 16-bit signed PCM -> 8-bit unsigned
            n = min(slen, (len(self.data) - off) // 2)
            samples = struct.unpack_from(f"<{n}h", self.data, off)
            out = bytes(max(0, min(255, (s >> 8) + 128)) for s in samples)
        else:
            # 8-bit signed PCM -> 8-bit unsigned
            n = min(slen, len(self.data) - off)
            samples = struct.unpack_from(f"<{n}b", self.data, off)
            out = bytes(max(0, min(255, s + 128)) for s in samples)
        return sr, out

    def parse_sequence(self, song_id: int) -> Dict[str, Any]:
        """
        Parse a KCMA sequence into exact 60 Hz frame-timed MIDI events using
        sonicn.app's verified timing law: PPQN=240, default BPM=120, 0xFA => arg+60.
        """
        start_off, limit = self.seqs[song_id]
        b = self.data
        hdr = list(b[start_off : start_off + 8])
        bank_id = hdr[1]
        master_vol = hdr[2] if hdr[2] > 0 else 120

        p = start_off + 8
        status = 0
        bpm = 120.0
        cur_sec = 0.0
        total_ticks = 0
        loop_start_sec: Optional[float] = None
        loop_end_sec: Optional[float] = None

        ch_vol = {c: 100 for c in range(16)}
        ch_pan = {c: 64 for c in range(16)}
        ch_prog = {c: 0 for c in range(16)}
        ch_pb = {c: 0.0 for c in range(16)}  # semitones
        active_notes: Dict[Tuple[int, int], Dict[str, Any]] = {}
        notes: List[Dict[str, Any]] = []
        pb_events: List[Tuple[float, int, float]] = []

        while p < limit:
            dt = 0
            while p < limit:
                c = b[p]
                p += 1
                dt = (dt << 7) | (c & 0x7F)
                if not (c & 0x80):
                    break
            if dt > 0:
                total_ticks += dt
                # ref: sonicn.app timing: ticks/sec = BPM * (240 / 60) = BPM * 4.0
                cur_sec += dt / (bpm * 4.0)
            if p >= limit:
                break

            cmd = b[p]
            if cmd >= 0xF0:
                p += 1
                if cmd == 0xFB:
                    break
                elif cmd == 0xF8:
                    loop_start_sec = cur_sec
                elif cmd == 0xF9:
                    loop_end_sec = cur_sec
                elif cmd == 0xFA:
                    if p < limit:
                        bpm = float(b[p] + 60)
                        p += 1
                elif cmd == 0xFF:
                    # Standard MIDI meta-event supported by sonicn.app (0x100EA99C)
                    if p + 1 < limit:
                        mtype = b[p]
                        mlen = b[p + 1]
                        if mtype == 0x51 and mlen == 3 and p + 5 <= limit:
                            us = (b[p + 2] << 16) | (b[p + 3] << 8) | b[p + 4]
                            if us > 0:
                                bpm = 60000000.0 / us
                        p += 2 + mlen
                continue

            if cmd & 0x80:
                status = cmd
                p += 1
            hi = status & 0xF0
            ch = status & 0x0F

            if hi == 0x90 or hi == 0x80:
                if p + 2 > limit:
                    break
                n, vel = b[p], b[p + 1]
                p += 2
                if hi == 0x90 and vel > 0:
                    # Close any existing same-pitch note on this channel
                    prev = active_notes.pop((ch, n), None)
                    if prev is not None:
                        prev["end_sec"] = cur_sec
                        notes.append(prev)
                    active_notes[(ch, n)] = {
                        "ch": ch,
                        "note": n,
                        "vel": vel,
                        "vol": ch_vol[ch],
                        "pan": ch_pan[ch],
                        "prog": ch_prog[ch],
                        "start_sec": cur_sec,
                        "end_sec": cur_sec + 0.1,
                        "pb_start": ch_pb[ch],
                    }
                else:
                    prev = active_notes.pop((ch, n), None)
                    if prev is not None:
                        prev["end_sec"] = cur_sec
                        notes.append(prev)
            elif hi == 0xB0:
                if p + 2 > limit:
                    break
                cc, val = b[p], b[p + 1]
                p += 2
                if cc == 7:
                    ch_vol[ch] = val
                elif cc == 10:
                    ch_pan[ch] = val
            elif hi == 0xE0:
                if p + 2 > limit:
                    break
                raw_pb = (b[p + 1] << 7) | b[p]
                p += 2
                # Standard +-2 semitone pitch bend range (or wider for SFX sweeps)
                ch_pb[ch] = ((raw_pb - 8192) / 8192.0) * 12.0 if bank_id == 0x0A else ((raw_pb - 8192) / 8192.0) * 2.0
                pb_events.append((cur_sec, ch, ch_pb[ch]))
            elif hi == 0xC0:
                if p + 1 > limit:
                    break
                ch_prog[ch] = b[p]
                p += 1
            elif hi == 0xA0:
                p += 2
            elif hi == 0xD0:
                p += 1
            else:
                break

        for ev in active_notes.values():
            ev["end_sec"] = max(ev["start_sec"] + 0.05, cur_sec)
            notes.append(ev)
        notes.sort(key=lambda e: (e["start_sec"], e["ch"], -e["note"]))

        return {
            "song_id": song_id,
            "bank_id": bank_id,
            "master_vol": master_vol,
            "duration_sec": cur_sec,
            "loop_start_sec": loop_start_sec,
            "loop_end_sec": loop_end_sec,
            "notes": notes,
            "pb_events": pb_events,
        }


def quantize_to_frames(sec: float) -> int:
    return int(round(sec * 60.0))


def vol_to_attn(vel: int, ch_vol: int, boost: int = 0) -> int:
    """Convert MIDI vel * ch_vol (0..16129) to NGPC T6W28 4-bit attenuation (0=loud, 15=off)."""
    norm = (max(1, vel) / 127.0) * (max(1, ch_vol) / 127.0)
    db = 20.0 * math.log10(max(1e-4, norm))
    # T6W28 is 2 dB per attenuation step
    attn = int(round(-db / 2.5)) - boost
    return max(0, min(14, attn))


def pan_to_code(pan: int) -> int:
    if pan < 24:
        return 3   # hard L
    if pan < 52:
        return 1   # left bias
    if pan > 104:
        return 4   # hard R
    if pan > 76:
        return 2   # right bias
    return 0       # center


def emit_dur_op(out: bytearray, op: int, args: List[int], total_frames: int) -> None:
    """Emit a frame-timed opcode splitting durations > 240 frames cleanly."""
    rem = total_frames
    first = True
    while rem > 0:
        chunk = min(240, rem)
        if first or op == OP_REST:
            out.append(op)
            out.extend(args)
            out.append(chunk)
            first = False
        else:
            # Continue sustained note via REST? No: in our Z80 stream, repeated note would retrigger!
            # Instead, encode sustain chunks cleanly by clamping max single event <= 240 frames
            # (4.0 seconds max per note, longer notes re-emit only if > 4s, rare in Sonic BGM).
            out.append(OP_REST)
            out.append(chunk)
        rem -= chunk


def compress_channel_stream(raw_ops: List[bytes], loop_op_idx: Optional[int]) -> Tuple[bytes, List[bytes]]:
    """
    Deduplicate repeating phrase chunks into 1-level CALL/RET subroutines so full
    Sonic songs compress into <= 1,536 bytes for NGPC's 4 KB Z80 RAM.
    """
    # Split around loop_op_idx so CALL subroutines never cross the loop boundary!
    def split_and_pack(ops: List[bytes], pats: List[bytes], pat_map: Dict[bytes, int]) -> bytes:
        # Greedy longest-repeating n-gram replacement (phrase length 4..16 ops)
        tokens: List[Any] = list(ops)
        for win in (16, 12, 8, 6, 4):
            if len(pats) >= 48:
                break
            counts: Dict[bytes, int] = {}
            i = 0
            while i + win <= len(tokens):
                seg = tokens[i : i + win]
                if any(isinstance(t, int) for t in seg):
                    i += 1
                    continue
                blob = b"".join(seg)
                if len(blob) >= 7:
                    counts[blob] = counts.get(blob, 0) + 1
                    i += win
                else:
                    i += 1
            # Pick phrases that save the most bytes: savings = (len(blob)-2)*count - (len(blob)+1)
            candidates = sorted(
                (( (len(bl) - 2) * cnt - (len(bl) + 1), bl, cnt ) for bl, cnt in counts.items() if cnt >= 2),
                reverse=True,
            )
            for savings, blob, _cnt in candidates:
                if savings < 4 or len(pats) >= 48:
                    continue
                if blob not in pat_map:
                    pid = len(pats)
                    pat_map[blob] = pid
                    pats.append(blob + bytes([OP_RET]))
                else:
                    pid = pat_map[blob]
                new_toks: List[Any] = []
                i = 0
                while i < len(tokens):
                    if i + win <= len(tokens) and not any(isinstance(t, int) for t in tokens[i : i + win]):
                        if b"".join(tokens[i : i + win]) == blob:
                            new_toks.append(pid)
                            i += win
                            continue
                    new_toks.append(tokens[i])
                    i += 1
                tokens = new_toks
        out = bytearray()
        for t in tokens:
            if isinstance(t, int):
                out.extend((OP_CALL, t))
            else:
                out.extend(t)
        return bytes(out)

    pats: List[bytes] = []
    pat_map: Dict[bytes, int] = {}
    if loop_op_idx is not None and 0 < loop_op_idx < len(raw_ops):
        pre = split_and_pack(raw_ops[:loop_op_idx], pats, pat_map)
        body = split_and_pack(raw_ops[loop_op_idx:], pats, pat_map)
        return pre + bytes([OP_LOOP_MARK]) + body + bytes([OP_END]), pats
    body = split_and_pack(raw_ops, pats, pat_map)
    if loop_op_idx == 0:
        return bytes([OP_LOOP_MARK]) + body + bytes([OP_END]), pats
    return body + bytes([OP_END]), pats


def build_tone_ops_from_timeline(
    timeline: List[Optional[Tuple[Tuple[int, ...], int, int]]],
    loop_frame: Optional[int],
    env_id: int,
    default_pan: int,
    allow_arp: bool,
) -> Tuple[List[bytes], Optional[int]]:
    """
    Convert a per-frame timeline [(notes_tuple, attn, pan) | None] into compact
    Z80 bytecode op chunks.
      - allow_arp=True  (Smart Hybrid): 2-3 overlapping notes held >= 4 frames -> OP_ARP
      - allow_arp=False (Clean GG/SMS): strictly 1 note per event, zero arpeggios
    """
    ops: List[bytes] = [bytes([OP_SET_ENV, env_id]), bytes([OP_SET_PAN, default_pan])]
    cur_attn = -1
    cur_pan = default_pan
    loop_op_idx: Optional[int] = None

    total = len(timeline)
    f = 0
    while f < total:
        if loop_frame is not None and loop_op_idx is None and f >= loop_frame:
            loop_op_idx = len(ops)
        cur = timeline[f]
        # Advance run length, breaking at loop_frame or change in state
        end = f + 1
        while end < total and end - f < 240:
            if loop_frame is not None and f < loop_frame and end == loop_frame:
                break
            if timeline[end] != cur:
                break
            end += 1
        dur = end - f

        if cur is None:
            ops.append(bytes([OP_REST, dur]))
        else:
            ntup, attn, pan = cur
            if attn != cur_attn:
                ops.append(bytes([OP_SET_VOL, attn]))
                cur_attn = attn
            if pan != cur_pan:
                ops.append(bytes([OP_SET_PAN, pan]))
                cur_pan = pan
            if allow_arp and len(ntup) >= 2 and dur >= 4:
                n0 = ntup[0]
                n1 = ntup[1]
                n2 = ntup[2] if len(ntup) >= 3 else 0
                step = 2 if len(ntup) >= 3 else 3
                ops.append(bytes([OP_ARP, n0, n1, n2, step, dur]))
            else:
                ops.append(bytes([OP_NOTE, ntup[0], dur]))
        f = end

    return ops, loop_op_idx


# Warm T6W28 PSG register ceilings (prevents harsh shrill square waves above A5 / E5)
PSG_LEAD_MIN_MIDI = 52   # E3
PSG_LEAD_MAX_MIDI = 81   # A5 (880 Hz max, warm and punchy)
PSG_HARM_MIN_MIDI = 48   # C3
PSG_HARM_MAX_MIDI = 76   # E5 (659 Hz max, sits cleanly beneath lead)


def normalize_channel_phrases(
    evs: List[Tuple[int, int, int, int, int]],
    max_midi: int,
    min_midi: int,
    gap_frames: int = 24,
) -> List[Tuple[int, int, int, int, int]]:
    """
    Shift entire continuous musical phrases down by octaves if any note exceeds
    max_midi, preserving smooth melodic contours without jarring mid-phrase wraps.
    """
    if not evs:
        return evs
    evs_sorted = sorted(evs, key=lambda t: t[0])
    phrases: List[List[Tuple[int, int, int, int, int]]] = []
    cur: List[Tuple[int, int, int, int, int]] = [evs_sorted[0]]
    cur_end = evs_sorted[0][1]
    for ev in evs_sorted[1:]:
        if ev[0] - cur_end >= gap_frames:
            phrases.append(cur)
            cur = [ev]
            cur_end = ev[1]
        else:
            cur.append(ev)
            if ev[1] > cur_end:
                cur_end = ev[1]
    phrases.append(cur)

    out: List[Tuple[int, int, int, int, int]] = []
    for ph in phrases:
        hi = max(e[2] for e in ph)
        lo = min(e[2] for e in ph)
        shift = 0
        while hi + shift > max_midi and lo + shift - 12 >= T6W28_MIN_MIDI:
            shift -= 12
        while lo + shift < min_midi and hi + shift + 12 <= max_midi:
            shift += 12
        for sf, ef, note, attn, pan in ph:
            n_adj = note + shift
            while n_adj > max_midi:
                n_adj -= 12
            while n_adj < T6W28_MIN_MIDI:
                n_adj += 12
            out.append((sf, ef, n_adj, attn, pan))
    return out


def compile_bgm_track(
    bank: KcmaBank,
    track_name: str,
    cfg: Dict[str, Any],
    mode: str,
) -> Dict[str, Any]:
    """
    Compile one SonicN BGM track into 4-channel NGPC T6W28 bytecode.
    mode in ('smart_hybrid', 'clean_gg_sms').
    """
    seq = bank.parse_sequence(cfg["song_id"])
    dur_sec = seq["loop_end_sec"] if seq["loop_end_sec"] is not None else seq["duration_sec"]
    total_frames = max(1, quantize_to_frames(dur_sec))
    loop_frame = quantize_to_frames(seq["loop_start_sec"]) if seq["loop_start_sec"] is not None else None

    lead_chs: List[int] = cfg["lead_chs"]
    harm_chs: List[int] = cfg["harmony_chs"]
    bass_chs: List[int] = cfg["bass_chs"]
    drum_chs: List[int] = cfg["drum_chs"]
    ch_tr: Dict[int, int] = {int(k): int(v) for k, v in cfg.get("ch_transpose", {}).items()}

    # Build frame-indexed active note lists per MIDI channel
    # Store (start_frame, end_frame, midi_note, attn, pan, ch)
    ch_events: Dict[int, List[Tuple[int, int, int, int, int]]] = {}
    for ev in seq["notes"]:
        sf = quantize_to_frames(ev["start_sec"])
        ef = max(sf + 1, quantize_to_frames(ev["end_sec"]))
        if sf >= total_frames:
            continue
        ef = min(total_frames, ef)
        ch = ev["ch"]
        tr = ch_tr.get(ch, 0)
        note = ev["note"] + tr
        attn = vol_to_attn(ev["vel"], ev["vol"], boost=1) & 0x0E  # 2-step bucket for tighter phrase reuse
        pan = pan_to_code(ev["pan"])
        ch_events.setdefault(ch, []).append((sf, ef, note, attn, pan))

    # Apply phrase-coherent warm-register normalization per melodic channel
    drum_set = set(drum_chs)
    bass_set = set(bass_chs)
    lead_set = set(lead_chs)
    for ch in list(ch_events.keys()):
        if ch in drum_set:
            continue
        if ch in bass_set and ch not in lead_set:
            ch_events[ch] = normalize_channel_phrases(ch_events[ch], 64, T6W28_MIN_MIDI)
        elif ch in lead_set:
            ch_events[ch] = normalize_channel_phrases(ch_events[ch], PSG_LEAD_MAX_MIDI, PSG_LEAD_MIN_MIDI)
        else:
            ch_events[ch] = normalize_channel_phrases(ch_events[ch], PSG_HARM_MAX_MIDI, PSG_HARM_MIN_MIDI)

    # Build per-frame active sets for each channel
    active_at: List[Dict[int, List[Tuple[int, int, int, int]]]] = [{} for _ in range(total_frames)]
    for ch, evs in ch_events.items():
        for sf, ef, note, attn, pan in evs:
            for f in range(sf, ef):
                active_at[f].setdefault(ch, []).append((note, attn, pan, sf))

    tl_lead: List[Optional[Tuple[Tuple[int, ...], int, int]]] = [None] * total_frames
    tl_harm: List[Optional[Tuple[Tuple[int, ...], int, int]]] = [None] * total_frames
    tl_bass: List[Optional[Tuple[Tuple[int, ...], int, int]]] = [None] * total_frames
    drum_hits: Dict[int, Tuple[int, int, int]] = {}  # frame -> (noise_cfg, attn, decay)

    for f in range(total_frames):
        af = active_at[f]

        # 1. Lead channel (Tone 0): highest-priority active lead channel, highest note if dual-note
        used_lead_note: Optional[Tuple[int, int]] = None
        for lc in lead_chs:
            if lc in af:
                # Pick highest note on that channel
                best = max(af[lc], key=lambda t: (t[0], t[3]))
                n_clamped = clamp_midi(best[0], PSG_LEAD_MIN_MIDI, PSG_LEAD_MAX_MIDI)
                tl_lead[f] = ((n_clamped,), max(0, best[1] - 1), 0)
                used_lead_note = (lc, best[0])
                break

        # 2. Harmony channel (Tone 1): collect candidate harmony notes (avoiding exact duplicate of Lead)
        harm_cands: List[Tuple[int, int, int]] = []
        for hc in harm_chs:
            if hc not in af:
                continue
            for note, attn, pan, _sf in sorted(af[hc], key=lambda t: -t[0]):
                if used_lead_note is not None and used_lead_note == (hc, note):
                    continue
                n_clamped = clamp_midi(note, PSG_HARM_MIN_MIDI, PSG_HARM_MAX_MIDI)
                if all(abs(n_clamped - x[0]) >= 2 for x in harm_cands):
                    harm_cands.append((n_clamped, min(13, attn + 2), 1 if mode == "smart_hybrid" else 0))

        if harm_cands:
            if mode == "smart_hybrid" and len(harm_cands) >= 2:
                # Subtle 2-3 note chord arpeggio on sustained chords
                picked = tuple(x[0] for x in harm_cands[:3])
                tl_harm[f] = (picked, harm_cands[0][1], 2)
            else:
                # Clean GG/SMS single harmony voice
                tl_harm[f] = ((harm_cands[0][0],), harm_cands[0][1], 2)

        # 3. Bass channel (Tone 2): lowest active bass note clamped cleanly above T6W28 110 Hz floor
        for bc in bass_chs:
            if bc in af:
                best = min(af[bc], key=lambda t: t[0])
                n_clamped = clamp_midi(best[0], T6W28_MIN_MIDI, 64)
                tl_bass[f] = ((n_clamped,), max(0, best[1]), 1)
                break

    # 4. Drum channel (Noise + optional subtle Tone 2 kick thump on bass rests in smart_hybrid)
    for dc in drum_chs:
        for sf, _ef, note, attn, _pan in ch_events.get(dc, []):
            if sf >= total_frames:
                continue
            # Classify GM / SonicN drum key
            if note in (35, 36, 39):
                # Kick: low periodic/white thump
                hit = (0x02, min(12, attn + 2), 1)  # periodic slow rate, fast decay
                if mode == "smart_hybrid" and tl_bass[sf] is None:
                    # Inject 2-frame low bass-drum thump on Tone 2 when bass is silent
                    tl_bass[sf] = ((46,), min(12, attn + 2), 0)
                    if sf + 1 < total_frames and tl_bass[sf + 1] is None:
                        tl_bass[sf + 1] = ((43,), min(13, attn + 4), 0)
            elif note in (38, 40, 43):
                # Snare: medium white noise with punchy decay
                hit = (0x05, max(1, attn + 1), 2)
            elif note in (49, 51, 52, 55, 57):
                # Crash / ride cymbal: medium-high white noise, longer decay
                hit = (0x04, min(12, attn + 3), 4)
            else:
                # Closed / open hi-hat (42, 44, 46, 50, etc.): crisp high white noise
                hit = (0x04, min(13, attn + 4), 1)
            # Prioritize snare > crash > kick > hi-hat on simultaneous hits
            prev = drum_hits.get(sf)
            if prev is None or hit[1] < prev[1]:
                drum_hits[sf] = hit

    # Encode Noise ops
    noise_ops: List[bytes] = [bytes([OP_SET_PAN, 0])]
    noise_loop_idx: Optional[int] = None
    f = 0
    while f < total_frames:
        if loop_frame is not None and noise_loop_idx is None and f >= loop_frame:
            noise_loop_idx = len(noise_ops)
        if f in drum_hits:
            ncfg, nattn, ndec = drum_hits[f]
            # Find next hit or loop boundary
            nxt = f + 1
            while nxt < total_frames and nxt - f < 240:
                if loop_frame is not None and f < loop_frame and nxt == loop_frame:
                    break
                if nxt in drum_hits:
                    break
                nxt += 1
            noise_ops.append(bytes([OP_NOISE, ncfg, nattn, ndec, nxt - f]))
            f = nxt
        else:
            nxt = f + 1
            while nxt < total_frames and nxt - f < 240:
                if loop_frame is not None and f < loop_frame and nxt == loop_frame:
                    break
                if nxt in drum_hits:
                    break
                nxt += 1
            noise_ops.append(bytes([OP_REST, nxt - f]))
            f = nxt

    lead_ops, lead_li = build_tone_ops_from_timeline(
        tl_lead, loop_frame, ENV_PRESETS[cfg["lead_env"]], 0, allow_arp=False
    )
    harm_ops, harm_li = build_tone_ops_from_timeline(
        tl_harm, loop_frame, ENV_PRESETS[cfg["harmony_env"]], 2, allow_arp=(mode == "smart_hybrid")
    )
    bass_ops, bass_li = build_tone_ops_from_timeline(
        tl_bass, loop_frame, ENV_PRESETS[cfg["bass_env"]], 1, allow_arp=False
    )

    c0, p0 = compress_channel_stream(lead_ops, lead_li)
    c1, p1 = compress_channel_stream(harm_ops, harm_li)
    c2, p2 = compress_channel_stream(bass_ops, bass_li)
    c3, p3 = compress_channel_stream(noise_ops, noise_loop_idx)

    total_bytes = (
        len(c0) + len(c1) + len(c2) + len(c3)
        + sum(len(x) for x in p0 + p1 + p2 + p3)
    )

    # Also keep flat (uncompressed) channel streams + loop offsets for lock-free ROM -> Z80 ring streaming
    def flatten_ops(ops_list: List[bytes], loop_idx: Optional[int]) -> Tuple[bytes, int]:
        out = bytearray()
        loop_off = 0xFFFF
        for idx_o, chunk in enumerate(ops_list):
            if loop_idx is not None and idx_o == loop_idx:
                loop_off = len(out)
            out.extend(chunk)
        if loop_idx is not None and loop_off == 0xFFFF:
            loop_off = 0
        out.append(OP_END)
        return bytes(out), loop_off

    f0, l0 = flatten_ops(lead_ops, lead_li)
    f1, l1 = flatten_ops(harm_ops, harm_li)
    f2, l2 = flatten_ops(bass_ops, bass_li)
    f3, l3 = flatten_ops(noise_ops, noise_loop_idx)

    return {
        "name": f"{track_name}_{mode}" if track_name in ("nghz_act1", "nghz_act2") else track_name,
        "track": track_name,
        "mode": mode,
        "song_id": cfg["song_id"],
        "total_frames": total_frames,
        "loop_frame": loop_frame,
        "render_sec": cfg["loop_fade_sec"] if cfg["loop_fade_sec"] > 0 else (total_frames / 60.0 + 0.5),
        "compressed_bytes": total_bytes,
        "flat_bytes": len(f0) + len(f1) + len(f2) + len(f3),
        "flat_channels": [
            {"stream_b64": base64.b64encode(f0).decode("ascii"), "loop_off": l0},
            {"stream_b64": base64.b64encode(f1).decode("ascii"), "loop_off": l1},
            {"stream_b64": base64.b64encode(f2).decode("ascii"), "loop_off": l2},
            {"stream_b64": base64.b64encode(f3).decode("ascii"), "loop_off": l3},
        ],
        "channels": [
            {"stream_b64": base64.b64encode(c0).decode("ascii"), "pats_b64": [base64.b64encode(x).decode("ascii") for x in p0]},
            {"stream_b64": base64.b64encode(c1).decode("ascii"), "pats_b64": [base64.b64encode(x).decode("ascii") for x in p1]},
            {"stream_b64": base64.b64encode(c2).decode("ascii"), "pats_b64": [base64.b64encode(x).decode("ascii") for x in p2]},
            {"stream_b64": base64.b64encode(c3).decode("ascii"), "pats_b64": [base64.b64encode(x).decode("ascii") for x in p3]},
        ],
    }


def compile_sfx_entry(banks: Dict[str, KcmaBank], name: str, fn: str, sid: int, kind: str) -> Dict[str, Any]:
    bank = banks[fn]
    seq = bank.parse_sequence(sid)
    if kind == "dac":
        # Look up the Bank 0x02 EVAW PCM sample referenced by this SFX's program!
        prog = seq["notes"][0]["prog"] if seq["notes"] else 0
        inst = bank.insts.get((seq["bank_id"], prog)) or bank.insts.get((2, prog))
        if inst is None or inst["param"] not in bank.wavs:
            raise RuntimeError(f"Could not find EVAW PCM sample for DAC SFX {name} (id={sid}, prog={prog})")
        wid = inst["param"]
        sr, pcm_u8 = bank.decode_wav_u8(wid)
        return {
            "name": name,
            "song_id": sid,
            "kind": "dac",
            "wav_id": wid,
            "sr": sr,
            "bytes": len(pcm_u8),
            "pcm_u8_b64": base64.b64encode(pcm_u8).decode("ascii"),
        }

    # PSG SFX: compile exact note sequence + pitch-bend sweeps (or noise for explosion!)
    prog = seq["notes"][0]["prog"] if seq["notes"] else 0
    inst = bank.insts.get((seq["bank_id"], prog)) or bank.insts.get((0x0A, prog))
    is_noise = (inst is not None and inst["mode"] == 2) or (name == "se_explosion")

    ops = bytearray()
    if is_noise:
        pb_list = seq["pb_events"]
        if pb_list and seq["notes"]:
            # Authentic T6W28 Tone2-tracked swept white noise (Spindash Release / Somersault / Insta-Shield!)
            ops.extend((OP_SET_PAN, 0))
            cur_f = 0
            for ev in seq["notes"]:
                sf = quantize_to_frames(ev["start_sec"])
                ef = max(sf + 1, quantize_to_frames(ev["end_sec"]))
                if sf > cur_f:
                    ops.extend((OP_REST, min(120, sf - cur_f)))
                dur = max(4, min(60, ef - sf))
                attn = vol_to_attn(ev["vel"], ev["vol"], boost=2)
                note_pbs = [pb for (t, c, pb) in pb_list if c == ev["ch"] and ev["start_sec"] - 0.02 <= t <= ev["end_sec"] + 0.02]
                n_start = clamp_midi(ev["note"] + int(round(ev["pb_start"])), 48, 96)
                n_end = clamp_midi(ev["note"] + int(round(note_pbs[-1] if note_pbs else 0)), 48, 96)
                if n_end == n_start:
                    n_end = clamp_midi(n_start + 14, 48, 96)
                ops.extend((OP_NOISE_SLIDE, n_start, n_end, attn, dur))
                cur_f = sf + dur
            ops.append(OP_END)
        else:
            dur_f = max(10, min(40, quantize_to_frames(seq["duration_sec"])))
            ops.extend((OP_SET_PAN, 0, OP_NOISE, 0x06, 1, 3, dur_f, OP_END))
    else:
        ops.extend((OP_SET_ENV, ENV_PRESETS["sfx_flat"], OP_SET_PAN, 0))
        cur_f = 0
        pb_list = seq["pb_events"]
        for ev in seq["notes"]:
            sf = quantize_to_frames(ev["start_sec"])
            ef = max(sf + 1, quantize_to_frames(ev["end_sec"]))
            if sf > cur_f:
                ops.extend((OP_REST, min(120, sf - cur_f)))
            dur = max(1, min(120, ef - sf))
            attn = vol_to_attn(ev["vel"], ev["vol"], boost=2)
            ops.extend((OP_SET_VOL, attn))
            # Check pitch bends occurring during this note
            note_pbs = [pb for (t, c, pb) in pb_list if c == ev["ch"] and ev["start_sec"] - 0.01 <= t <= ev["end_sec"] + 0.01]
            n_start = clamp_midi(ev["note"] + int(round(ev["pb_start"])), T6W28_MIN_MIDI, T6W28_MAX_MIDI)
            if note_pbs:
                n_end = clamp_midi(ev["note"] + int(round(note_pbs[-1])), T6W28_MIN_MIDI, T6W28_MAX_MIDI)
                if n_end != n_start:
                    ops.extend((OP_PITCH_SLIDE, n_start, n_end, dur))
                else:
                    ops.extend((OP_NOTE, n_start, dur))
            else:
                ops.extend((OP_NOTE, n_start, dur))
            cur_f = sf + dur
        ops.append(OP_END)

    return {
        "name": name,
        "song_id": sid,
        "kind": "psg",
        "is_noise": is_noise,
        "bytes": len(ops),
        "stream_b64": base64.b64encode(bytes(ops)).decode("ascii"),
    }


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    mix_cfg = json.loads(MIX_CONFIG_PATH.read_text(encoding="utf-8"))
    banks = {
        "snd000.bin": KcmaBank(RETAIL_DIR / "snd000.bin"),
        "snd001.bin": KcmaBank(RETAIL_DIR / "snd001.bin"),
        "snd002.bin": KcmaBank(RETAIL_DIR / "snd002.bin"),
        "snd003.bin": KcmaBank(RETAIL_DIR / "snd003.bin"),
    }

    compiled_tracks = []
    print("=== Compiling SonicN Zone 1 BGM -> NGPC T6W28 Bytecode ===")
    for tname, tcfg in mix_cfg["tracks"].items():
        modes = ["smart_hybrid", "clean_gg_sms"] if tname in ("nghz_act1", "nghz_act2") else ["smart_hybrid"]
        for mode in modes:
            res = compile_bgm_track(banks[tcfg["file"]], tname, tcfg, mode)
            compiled_tracks.append(res)
            fit = "OK (fits 1.5KB Z80)" if res["compressed_bytes"] <= 1536 else (
                  "OK (fits 2.0KB Z80)" if res["compressed_bytes"] <= 2048 else "NEEDS SPLIT/TRIM")
            print("  %-24s id=%2d frames=%4d loop=%-4s bytes=%4d  [%s]" % (
                res["name"], res["song_id"], res["total_frames"],
                str(res["loop_frame"]), res["compressed_bytes"], fit))

    compiled_sfx = []
    total_psg_sfx = 0
    total_dac_sfx = 0
    print("\n=== Compiling SonicN Core Zone 1 SFX (Hybrid PSG + MicroDMA 8-bit DAC) ===")
    for sname, sfn, ssid, skind in CORE_SFX_SPECS:
        sres = compile_sfx_entry(banks, sname, sfn, ssid, skind)
        compiled_sfx.append(sres)
        if skind == "psg":
            total_psg_sfx += sres["bytes"]
            print("  %-18s id=%3d [PSG %-5s] bytes=%4d" % (
                sname, ssid, "NOISE" if sres["is_noise"] else "TONE", sres["bytes"]))
        else:
            total_dac_sfx += sres["bytes"]
            print("  %-18s id=%3d [DAC %4dHz] bytes=%5d (wav_id=%d, %.2fs)" % (
                sname, ssid, sres["sr"], sres["bytes"], sres["wav_id"], sres["bytes"] / sres["sr"]))

    print(f"\nTotal PSG SFX bank: {total_psg_sfx} bytes (Z80 resident)")
    print(f"Total DAC SFX bank: {total_dac_sfx} bytes (Cartridge ROM MicroDMA, 0 B Z80 RAM)")

    pkg = {
        "tracks": compiled_tracks,
        "sfx": compiled_sfx,
    }
    out_json = OUT_DIR / "compiled_zone1.json"
    out_json.write_text(json.dumps(pkg, indent=2), encoding="utf-8")
    print(f"Wrote {out_json}")

    export_c_bank(compiled_tracks, compiled_sfx, banks)
    return 0


def export_c_bank(
    compiled_tracks: List[Dict[str, Any]],
    compiled_sfx: List[Dict[str, Any]],
    banks: Optional[Dict[str, KcmaBank]] = None,
) -> None:
    """
    Export build/gen_assets/zone1_audio_bank.{h,c} for NGPC Cartridge ROM:
      - 7 Smart Hybrid Zone 1 BGM songs (streamed lock-free into Z80 256B page rings)
      - 18-entry resident Z80 PSG SFX blob (<= 512 B, lives at Z80 0x0600..0x07FF)
        so all in-game SFX play cleanly over BGM without muting the T6W28 PSG.
    """
    gen_dir = REPO_ROOT / "build" / "gen_assets"
    gen_dir.mkdir(parents=True, exist_ok=True)

    # Select Smart Hybrid tracks in fixed enum order
    bgm_order = [
        ("SN_BGM_TITLE",      "title_fanfare"),
        ("SN_BGM_NGHZ_1",     "nghz_act1_smart_hybrid"),
        ("SN_BGM_NGHZ_2",     "nghz_act2_smart_hybrid"),
        ("SN_BGM_BOSS_1",     "boss_fight"),
        ("SN_BGM_INVINC",     "invincibility"),
        ("SN_BGM_ACT_CLEAR",  "act_clear"),
        ("SN_BGM_BOSS_CLEAR", "boss_clear"),
        ("SN_BGM_SBZ_1",      "sbz_act1"),
        ("SN_BGM_SBZ_2",      "sbz_act2"),
        ("SN_BGM_BOSS_INTRO", "boss_intro"),
        ("SN_BGM_GAME_OVER",  "game_over"),
        ("SN_BGM_CPZ_1",      "cpz_act1"),
        ("SN_BGM_CPZ_2",      "cpz_act2"),
    ]
    tmap = {t["name"]: t for t in compiled_tracks}
    smap = {s["name"]: s for s in compiled_sfx}

    # Build flat ROM BGM data blob + per-song channel descriptor table
    bgm_blob = bytearray()
    bgm_descs: List[Tuple[str, List[Tuple[int, int, int]]]] = []
    for enum_name, tkey in bgm_order:
        tr = tmap[tkey]
        ch_meta = []
        for ci in range(4):
            fc = tr["flat_channels"][ci]
            raw = base64.b64decode(fc["stream_b64"])
            off = len(bgm_blob)
            bgm_blob.extend(raw)
            ch_meta.append((off, len(raw), fc["loop_off"]))
        bgm_descs.append((enum_name, ch_meta))

    # Build 18-slot resident Z80 PSG SFX bank (matches SN_SFX_* 1..18 in src/audio/sn_sfx.h)
    # Format in Z80 RAM 0x0600..0x07FF:
    #   0x0600..0x0625: 19 x u16 LE addresses (index 0 unused, 1..18 = SN_SFX_*)
    #   Each SFX starts with 1 header byte: channel_slot (0=Tone0, 1=Tone1, 2=Tone2, 3=Noise)
    #   followed by standard bytecode ending in OP_END (0x00).
    def get_psg_bytes(name: str) -> bytes:
        return base64.b64decode(smap[name]["stream_b64"])

    # Stereo/PSG versions of all 18 SN_SFX_* IDs (IDs 1..18)
    # Note: Ring L/R pan is dynamically alternated by Z80 when bit 7 of SFX cmd is set!
    sfx_defs: List[Tuple[int, bytes]] = [
        # 1: SN_SFX_JUMP (compiled from SonicN SE_JUMP 116, Tone 0)
        (0, get_psg_bytes("se_jump")),
        # 2: SN_SFX_ATTACK (compiled from SonicN SE_INSTA_SHIELD 113 swept noise, Ch 3)
        (3, get_psg_bytes("se_insta_shield")),
        # 3: SN_SFX_RING (classic crisp Sonic two-tone bell B5 -> E6 on Tone 1, fades smoothly)
        (1, bytes([OP_SET_ENV, ENV_PRESETS["sfx_decay"], OP_SET_VOL, 0, OP_NOTE, 83, 4, OP_NOTE, 88, 12, OP_END])),
        # 4: SN_SFX_SPINDASH_REV (rising spin rev pitch slide on Tone 1)
        (1, bytes([OP_SET_ENV, ENV_PRESETS["sfx_flat"], OP_SET_PAN, 0, OP_SET_VOL, 1, OP_PITCH_SLIDE, 56, 68, 8, OP_END])),
        # 5: SN_SFX_SPINDASH_REL (compiled from SonicN SE_SPINDASH_RELEASE 110 swept noise, Ch 3)
        (3, get_psg_bytes("se_spindash_rel")),
        # 6: SN_SFX_SPRING (compiled from SonicN SE_SPRING 170, Tone 0, trimmed to crisp 14 frames)
        (0, get_psg_bytes("se_spring")[:42] + bytes([OP_END])),
        # 7: SN_SFX_BOOSTER (fast upward swoosh on Tone 1)
        (1, bytes([OP_SET_ENV, ENV_PRESETS["sfx_flat"], OP_SET_PAN, 0, OP_SET_VOL, 1, OP_PITCH_SLIDE, 62, 86, 12, OP_END])),
        # 8: SN_SFX_POP (compiled from SonicN SE_EXPLOSION 144, Noise Ch 3)
        (3, get_psg_bytes("se_explosion")),
        # 9: SN_SFX_HURT_SCATTER (classic shimmering Sonic ring-scatter cascade on Tone 0)
        (0, bytes([
            OP_SET_ENV, ENV_PRESETS["sfx_decay"], OP_SET_PAN, 0, OP_SET_VOL, 1,
            OP_NOTE, 88, 2, OP_NOTE, 83, 2, OP_NOTE, 91, 2, OP_NOTE, 85, 2,
            OP_NOTE, 88, 2, OP_NOTE, 81, 2, OP_NOTE, 86, 2, OP_NOTE, 79, 3, OP_END,
        ])),
        # 10: SN_SFX_CHECKPOINT (compiled from SonicN SE_CHECKPOINT 169, Tone 0)
        (0, get_psg_bytes("se_checkpoint")),
        # 11: SN_SFX_GOAL_CLEAR (upbeat major chime on Tone 0)
        (0, bytes([
            OP_SET_ENV, ENV_PRESETS["sfx_decay"], OP_SET_PAN, 0, OP_SET_VOL, 0,
            OP_NOTE, 72, 4, OP_NOTE, 76, 4, OP_NOTE, 79, 4, OP_NOTE, 84, 14, OP_END,
        ])),
        # 12: SN_SFX_EMERALD (sparkling arpeggio fanfare on Tone 0)
        (0, bytes([
            OP_SET_ENV, ENV_PRESETS["sfx_decay"], OP_SET_PAN, 0, OP_SET_VOL, 0,
            OP_ARP, 72, 76, 79, 2, 12, OP_ARP, 76, 79, 84, 2, 16, OP_END,
        ])),
        # 13: SN_SFX_1UP (classic bright arpeggio on Tone 0)
        (0, bytes([
            OP_SET_ENV, ENV_PRESETS["sfx_flat"], OP_SET_PAN, 0, OP_SET_VOL, 0,
            OP_NOTE, 76, 5, OP_NOTE, 79, 5, OP_NOTE, 88, 5, OP_NOTE, 84, 5, OP_NOTE, 86, 5, OP_NOTE, 91, 10, OP_END,
        ])),
        # 14: SN_SFX_BOSS_HIT (metallic crunch + downward pitch slide on Noise Ch 3)
        (3, bytes([OP_SET_PAN, 0, OP_NOISE_SLIDE, 74, 50, 0, 14, OP_END])),
        # 15: SN_SFX_BOSS_SLAM (heavy low thud on Noise Ch 3)
        (3, bytes([OP_SET_PAN, 0, OP_NOISE, 0x06, 0, 3, 18, OP_END])),
        # 16: SN_SFX_BOSS_EXPLODE (big rumbling explosion on Noise Ch 3)
        (3, bytes([OP_SET_PAN, 0, OP_NOISE, 0x06, 0, 5, 28, OP_END])),
        # 17: SN_SFX_MENU_MOVE (compiled from SonicN SE_MENU_CURSOR_MOVE 108, Tone 0)
        (0, get_psg_bytes("se_menu_move")),
        # 18: SN_SFX_MENU_SELECT (compiled from SonicN SE_SELECT 106, Tone 0)
        (0, get_psg_bytes("se_menu_select")),
    ]

    Z80_SFX_BASE = 0x0800
    sfx_hdr_size = (len(sfx_defs) + 1) * 2  # 19 u16 pointers (slot 0 = 0x0000)
    sfx_blob = bytearray(sfx_hdr_size)
    for idx, (ch_slot, raw_ops) in enumerate(sfx_defs, start=1):
        addr = Z80_SFX_BASE + len(sfx_blob)
        struct.pack_into("<H", sfx_blob, idx * 2, addr)
        sfx_blob.append(ch_slot & 3)
        sfx_blob.extend(raw_ops)

    assert len(sfx_blob) <= 512, f"Z80 SFX blob {len(sfx_blob)} exceeds 512 B window (0x0600..0x07FF)!"

    # Write header
    h_lines = [
        "#ifndef ZONE1_AUDIO_BANK_H",
        "#define ZONE1_AUDIO_BANK_H",
        "",
        "#include \"../../src/core/sn_types.h\"",
        "",
        "#define SN_BGM_NONE       0u",
    ]
    for i, (ename, _) in enumerate(bgm_order, start=1):
        h_lines.append(f"#define {ename:18s}{i}u")
    h_lines += [
        f"#define SN_BGM_COUNT      {len(bgm_order)}u",
        f"#define SN_Z80_SFX_LEN    {len(sfx_blob)}u",
        f"#define SN_BGM_BLOB_LEN   {len(bgm_blob)}u",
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
    h_path = gen_dir / "zone1_audio_bank.h"
    c_path = gen_dir / "zone1_audio_bank.c"
    h_path.write_text("\n".join(h_lines), encoding="utf-8", newline="\n")

    # Write C source
    def fmt_bytes(arr: bytes) -> str:
        rows = []
        for i in range(0, len(arr), 16):
            rows.append("    " + ", ".join(f"0x{b:02X}u" for b in arr[i : i + 16]))
        return ",\n".join(rows)

    c_lines = [
        "#include \"zone1_audio_bank.h\"",
        "",
        f"const sn_u8 g_z1_sfx_z80_blob[SN_Z80_SFX_LEN] = {{",
        fmt_bytes(bytes(sfx_blob)),
        "};",
        "",
        f"const sn_u8 g_z1_bgm_blob[SN_BGM_BLOB_LEN] = {{",
        fmt_bytes(bytes(bgm_blob)),
        "};",
        "",
        "const SnBgmSongDesc g_z1_bgm_songs[SN_BGM_COUNT] = {",
    ]
    for ename, ch_meta in bgm_descs:
        c_lines.append(f"    {{ /* {ename} */ {{")
        for off, ln, loff in ch_meta:
            c_lines.append(f"        {{ {off}u, {ln}u, 0x{loff:04X}u }},")
        c_lines.append("    } },")
    c_lines += ["};", ""]
    c_path.write_text("\n".join(c_lines), encoding="utf-8", newline="\n")
    src_list = [MIX_CONFIG_PATH]
    if banks:
        for b in banks.values():
            src_list.append((b.path, b.sha256))
    provenance.stamp(h_path, src_list, generator="tools/extract_sonicn_audio.py")
    provenance.stamp(c_path, src_list, generator="tools/extract_sonicn_audio.py")
    print(f"\nExported C audio bank: BGM blob = {len(bgm_blob)} bytes ({len(bgm_order)} songs), Z80 SFX blob = {len(sfx_blob)} / 512 bytes (18 SFX)")


if __name__ == "__main__":
    sys.exit(main())
