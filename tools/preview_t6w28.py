#!/usr/bin/env python3
"""
Sonic Devanced - Cycle-Accurate NGPC T6W28 Stereo PSG + 8-Bit DAC WAV Renderer.

Executes the exact Z80 bytecode produced by tools/extract_sonicn_audio.py at
60 Hz and synthesizes 44.1 kHz 16-bit stereo WAV files modeling:
  - Toshiba T6W28 PSG (3,072,000 Hz clock, 10-bit square dividers F=96000/n,
    15-bit LFSR white & periodic noise, 16-step 2 dB/step stereo L/R attenuation)
  - NGPC dual 8-bit PCM DACs (0x00A2/0x00A3) at native 4,000 / 8,000 Hz sample rates
    with gentle analog output smoothing.

Outputs playable audition WAVs into build/audio_preview/.
"""

from __future__ import annotations

import array
import base64
import json
import math
import pathlib
import sys
import wave
from typing import Any, Dict, List, Optional, Tuple

from extract_sonicn_audio import (
    OP_ARP,
    OP_CALL,
    OP_END,
    OP_LOOP_MARK,
    OP_NOISE,
    OP_NOISE_SLIDE,
    OP_NOTE,
    OP_PITCH_SLIDE,
    OP_REST,
    OP_RET,
    OP_SET_ENV,
    OP_SET_PAN,
    OP_SET_VOL,
    midi_to_t6w28_div,
)

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_DIR = REPO_ROOT / "build" / "audio_preview"
SAMPLE_RATE = 44100
SAMPLES_PER_FRAME = SAMPLE_RATE // 60  # 735 samples/frame @ 60 Hz

# T6W28 hardware 2 dB/step attenuation table (0=loudest 1.0, 15=silent 0.0)
T6W28_VOL = [0.0 if a >= 15 else (10.0 ** (-a / 10.0)) for a in range(16)]

# Panning offsets (dL, dR) in attenuation steps (0..15)
PAN_OFFSETS = {
    0: (0, 0),   # Center
    1: (0, 2),   # Left bias (-4 dB right)
    2: (2, 0),   # Right bias (-4 dB left)
    3: (0, 15),  # Hard Left
    4: (15, 0),  # Hard Right
}

# Envelope curves: (attack_attn_delta, decay_frames_per_step, sustain_delta, vib_delay, vib_depth_div)
ENV_TABLE = {
    0: (0,  0, 0,  0, 0),  # clean
    1: (0,  6, 2, 10, 2),  # lead_bright (slight decay + gentle vibrato on long notes)
    2: (1,  5, 2, 12, 2),  # brass (punchy attack + warm sustain)
    3: (0,  3, 5,  0, 0),  # steel_pluck (crisp tropical decay)
    4: (0,  4, 4,  0, 0),  # pluck
    5: (0,  3, 3,  0, 0),  # arp_sharp
    6: (0,  8, 3,  0, 0),  # bass
    7: (0,  4, 4,  0, 0),  # bass_punch (tight percussive Sonic bass)
    8: (0,  0, 0,  0, 0),  # sfx_flat
    9: (0,  3, 8,  0, 0),  # sfx_decay
}


class BytecodeChannel:
    """Executes one channel of our target Z80 T6W28 bytecode at 60 Hz."""

    def __init__(self, stream: bytes, pats: List[bytes], is_noise: bool, loop: bool) -> None:
        self.stream = stream
        self.pats = pats
        self.is_noise = is_noise
        self.loop = loop
        self.pc = 0
        self.in_pat: Optional[int] = None
        self.pat_pc = 0
        self.loop_pc = 0
        self.done = False

        self.env_id = 0
        self.base_attn = 2
        self.pan = 0

        # Active note state
        self.timer = 0
        self.age = 0
        self.active = False
        self.cur_div = 200
        self.base_div = 200
        self.cur_attn = 15
        self.arp_notes: List[int] = []
        self.arp_step = 2
        self.slide_start = 0.0
        self.slide_end = 0.0
        self.slide_dur = 1
        self.noise_cfg = 0x04
        self.noise_decay = 2

    def _next_byte(self) -> int:
        if self.in_pat is not None:
            buf = self.pats[self.in_pat]
            if self.pat_pc >= len(buf):
                self.in_pat = None
                return self._next_byte()
            val = buf[self.pat_pc]
            self.pat_pc += 1
            return val
        if self.pc >= len(self.stream):
            return OP_END
        val = self.stream[self.pc]
        self.pc += 1
        return val

    def step_frame(self) -> Tuple[bool, int, int, int, int]:
        """Advance 1 frame (60 Hz). Returns (active, div_or_ncfg, attn_L, attn_R, is_noise)."""
        if self.done:
            return (False, 1, 15, 15, int(self.is_noise))

        # Fetch next timed command if current timer expired
        guard = 0
        while self.timer <= 0 and not self.done and guard < 64:
            guard += 1
            op = self._next_byte()
            if op == OP_END:
                if self.loop and self.loop_pc < len(self.stream):
                    self.in_pat = None
                    self.pc = self.loop_pc
                else:
                    self.done = True
                    self.active = False
                    break
            elif op == OP_LOOP_MARK:
                if self.in_pat is None:
                    self.loop_pc = self.pc
            elif op == OP_CALL:
                pid = self._next_byte()
                if pid < len(self.pats):
                    self.in_pat = pid
                    self.pat_pc = 0
            elif op == OP_RET:
                self.in_pat = None
            elif op == OP_SET_VOL:
                self.base_attn = self._next_byte() & 0x0F
            elif op == OP_SET_PAN:
                self.pan = self._next_byte()
            elif op == OP_SET_ENV:
                self.env_id = self._next_byte()
            elif op == OP_REST:
                self.timer = max(1, self._next_byte())
                self.active = False
            elif op == OP_NOTE:
                midi = self._next_byte()
                dur = max(1, self._next_byte())
                self.base_div = midi_to_t6w28_div(float(midi))
                self.cur_div = self.base_div
                self.arp_notes = []
                self.slide_dur = 0
                self.timer = dur
                self.age = 0
                self.active = True
            elif op == OP_ARP:
                n0 = self._next_byte()
                n1 = self._next_byte()
                n2 = self._next_byte()
                step = max(1, self._next_byte())
                dur = max(1, self._next_byte())
                self.arp_notes = [n0, n1] + ([n2] if n2 > 0 else [])
                self.arp_step = step
                self.base_div = midi_to_t6w28_div(float(n0))
                self.cur_div = self.base_div
                self.slide_dur = 0
                self.timer = dur
                self.age = 0
                self.active = True
            elif op == OP_PITCH_SLIDE:
                n0 = self._next_byte()
                n1 = self._next_byte()
                dur = max(1, self._next_byte())
                self.slide_start = float(n0)
                self.slide_end = float(n1)
                self.slide_dur = dur
                self.arp_notes = []
                self.cur_div = midi_to_t6w28_div(self.slide_start)
                self.timer = dur
                self.age = 0
                self.active = True
            elif op == OP_NOISE:
                self.noise_cfg = self._next_byte()
                self.base_attn = self._next_byte() & 0x0F
                self.noise_decay = max(1, self._next_byte())
                self.timer = max(1, self._next_byte())
                self.slide_dur = 0
                self.age = 0
                self.active = True
            elif op == OP_NOISE_SLIDE:
                n0 = self._next_byte()
                n1 = self._next_byte()
                self.base_attn = self._next_byte() & 0x0F
                dur = max(1, self._next_byte())
                self.noise_cfg = 0x07  # White noise clocked by Tone2 divider
                self.slide_start = float(n0)
                self.slide_end = float(n1)
                self.slide_dur = dur
                self.noise_decay = max(2, dur // 5)
                self.timer = dur
                self.age = 0
                self.active = True
            else:
                self.done = True
                break

        if not self.active:
            self.timer -= 1
            return (False, 1, 15, 15, int(self.is_noise))

        if self.is_noise:
            attn = min(15, self.base_attn + (self.age // self.noise_decay) * 2)
            if self.slide_dur > 0:
                t = min(1.0, self.age / max(1, self.slide_dur))
                midi_cur = self.slide_start + (self.slide_end - self.slide_start) * t
                # Pack Tone2-tracked divider in upper bits: (div << 4) | 0x07
                out_div = (midi_to_t6w28_div(midi_cur) << 4) | 0x07
            else:
                out_div = self.noise_cfg
        else:
            # Update arpeggio or pitch slide
            if self.arp_notes:
                idx = (self.age // self.arp_step) % len(self.arp_notes)
                self.cur_div = midi_to_t6w28_div(float(self.arp_notes[idx]))
            elif self.slide_dur > 0:
                t = min(1.0, self.age / max(1, self.slide_dur))
                midi_cur = self.slide_start + (self.slide_end - self.slide_start) * t
                self.cur_div = midi_to_t6w28_div(midi_cur)
            else:
                self.cur_div = self.base_div

            # Apply envelope + subtle vibrato
            atk, dec_spd, sus_d, vib_del, vib_dep = ENV_TABLE.get(self.env_id, (0, 0, 0, 0, 0))
            if dec_spd > 0:
                env_add = min(sus_d, self.age // dec_spd)
            else:
                env_add = 0
            if self.age == 0 and atk > 0:
                env_add = max(0, env_add - atk)
            attn = min(15, self.base_attn + env_add)
            if vib_dep > 0 and self.age >= vib_del and not self.arp_notes and self.slide_dur == 0:
                phase = (self.age - vib_del) & 7
                vib = vib_dep if phase < 4 else -vib_dep
                self.cur_div = max(1, min(1023, self.cur_div + vib))
            out_div = self.cur_div

        self.age += 1
        self.timer -= 1
        dl, dr = PAN_OFFSETS.get(self.pan, (0, 0))
        return (attn < 15, out_div, min(15, attn + dl), min(15, attn + dr), int(self.is_noise))


class T6W28Synth:
    """Hardware-accurate Toshiba T6W28 stereo PSG synthesizer."""

    def __init__(self, sample_rate: int = SAMPLE_RATE) -> None:
        self.sr = sample_rate
        # Clock ticks per output sample for tone counters: 96,000 Hz / sample_rate
        self.tone_inc = 96000.0 / sample_rate
        self.phase = [0.0, 0.0, 0.0]
        self.out_bit = [1, 1, 1]
        self.noise_phase = 0.0
        self.lfsr = 0x4000
        self.noise_out = 1
        # Gentle 1-pole DC blocker / speaker lowpass
        self.lp_l = 0.0
        self.lp_r = 0.0

    def render_frame(
        self,
        voices: List[Tuple[bool, int, int, int, int]],
        fade_gain: float = 1.0,
    ) -> Tuple[List[float], List[float]]:
        """Render 1 frame (735 samples) of stereo float audio in [-1..1]."""
        n = SAMPLES_PER_FRAME
        out_l = [0.0] * n
        out_r = [0.0] * n

        # Unpack 3 tone channels + 1 noise channel
        t_act = [voices[i][0] for i in range(3)]
        t_div = [max(1, voices[i][1]) for i in range(3)]
        t_gl  = [T6W28_VOL[voices[i][2]] * 0.24 * fade_gain for i in range(3)]
        t_gr  = [T6W28_VOL[voices[i][3]] * 0.24 * fade_gain for i in range(3)]

        n_act, n_cfg, n_al, n_ar, _ = voices[3]
        n_gl = T6W28_VOL[n_al] * 0.22 * fade_gain if n_act else 0.0
        n_gr = T6W28_VOL[n_ar] * 0.22 * fade_gain if n_act else 0.0
        # T6W28 noise divider rates: 0->16, 1->32, 2->64, 3->Tone2 divider (or packed swept div)
        n_rate_code = n_cfg & 3
        if n_rate_code == 3 and (n_cfg >> 4) > 0:
            n_div = max(2, (n_cfg >> 4) // 2)
        else:
            n_div = (16, 32, 64, t_div[2])[n_rate_code]
        n_white = bool(n_cfg & 4)

        tone_inc = self.tone_inc
        p0, p1, p2 = self.phase
        b0, b1, b2 = self.out_bit
        d0, d1, d2 = t_div
        a0, a1, a2 = t_act
        gl0, gl1, gl2 = t_gl
        gr0, gr1, gr2 = t_gr

        np_ = self.noise_phase
        lfsr = self.lfsr
        nout = self.noise_out
        lp_l, lp_r = self.lp_l, self.lp_r

        for i in range(n):
            sl = 0.0
            sr_ = 0.0
            if a0:
                p0 += tone_inc
                if p0 >= d0:
                    flips = int(p0 // d0)
                    p0 -= flips * d0
                    if flips & 1:
                        b0 = -b0
                sl += gl0 * b0
                sr_ += gr0 * b0
            if a1:
                p1 += tone_inc
                if p1 >= d1:
                    flips = int(p1 // d1)
                    p1 -= flips * d1
                    if flips & 1:
                        b1 = -b1
                sl += gl1 * b1
                sr_ += gr1 * b1
            if a2:
                p2 += tone_inc
                if p2 >= d2:
                    flips = int(p2 // d2)
                    p2 -= flips * d2
                    if flips & 1:
                        b2 = -b2
                sl += gl2 * b2
                sr_ += gr2 * b2
            if n_act:
                np_ += tone_inc
                if np_ >= n_div:
                    steps = int(np_ // n_div)
                    np_ -= steps * n_div
                    for _ in range(steps):
                        if n_white:
                            fb = ((lfsr & 1) ^ ((lfsr >> 1) & 1))
                        else:
                            fb = lfsr & 1
                        lfsr = (lfsr >> 1) | (fb << 14)
                    nout = 1 if (lfsr & 1) else -1
                sl += n_gl * nout
                sr_ += n_gr * nout

            # Gentle hardware analog smoothing (~12 kHz low-pass matching NGPC output)
            lp_l += 0.65 * (sl - lp_l)
            lp_r += 0.65 * (sr_ - lp_r)
            out_l[i] = lp_l
            out_r[i] = lp_r

        self.phase = [p0, p1, p2]
        self.out_bit = [b0, b1, b2]
        self.noise_phase = np_
        self.lfsr = lfsr
        self.noise_out = nout
        self.lp_l, self.lp_r = lp_l, lp_r
        return out_l, out_r


def write_stereo_wav(path: pathlib.Path, left: List[float], right: List[float]) -> Tuple[float, float]:
    """Write 44.1 kHz 16-bit stereo WAV and return (peak, rms)."""
    n = min(len(left), len(right))
    pcm = array.array("h")
    peak = 0.0
    sq_sum = 0.0
    for i in range(n):
        l = max(-0.98, min(0.98, left[i]))
        r = max(-0.98, min(0.98, right[i]))
        al, ar = abs(l), abs(r)
        if al > peak:
            peak = al
        if ar > peak:
            peak = ar
        sq_sum += l * l + r * r
        pcm.append(int(l * 32767.0))
        pcm.append(int(r * 32767.0))
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(SAMPLE_RATE)
        wf.writeframes(pcm.tobytes())
    rms = math.sqrt(sq_sum / max(1, 2 * n))
    return peak, rms


def render_bgm_track(track: Dict[str, Any], out_path: pathlib.Path) -> Tuple[float, float, float]:
    loop = track["loop_frame"] is not None
    chs = []
    for ci in range(4):
        cd = track["channels"][ci]
        stream = base64.b64decode(cd["stream_b64"])
        pats = [base64.b64decode(p) for p in cd["pats_b64"]]
        chs.append(BytecodeChannel(stream, pats, is_noise=(ci == 3), loop=loop))

    total_frames = int(round(track["render_sec"] * 60.0))
    fade_frames = 180 if loop else 0  # 3-second smooth fade at end of audition render
    synth = T6W28Synth()
    all_l: List[float] = []
    all_r: List[float] = []

    for f in range(total_frames):
        voices = [c.step_frame() for c in chs]
        if fade_frames > 0 and f >= total_frames - fade_frames:
            fg = max(0.0, (total_frames - f) / float(fade_frames))
        else:
            fg = 1.0
        fl, fr = synth.render_frame(voices, fade_gain=fg)
        all_l.extend(fl)
        all_r.extend(fr)
        if not loop and all(c.done for c in chs):
            break

    peak, rms = write_stereo_wav(out_path, all_l, all_r)
    return len(all_l) / float(SAMPLE_RATE), peak, rms


def render_sfx_samples(sfx: Dict[str, Any], pan_override: int = 0) -> Tuple[List[float], List[float]]:
    if sfx["kind"] == "dac":
        pcm = base64.b64decode(sfx["pcm_u8_b64"])
        sr_in = sfx["sr"]
        out_len = int(round(len(pcm) * (SAMPLE_RATE / float(sr_in))))
        out_l = [0.0] * out_len
        out_r = [0.0] * out_len
        dl, dr = PAN_OFFSETS.get(pan_override, (0, 0))
        gl = T6W28_VOL[dl] * 0.72
        gr = T6W28_VOL[dr] * 0.72
        lp_l, lp_r = 0.0, 0.0
        # Gentle hardware DAC reconstruction smoothing (~3.5 kHz for 4/8 kHz PCM)
        alpha = 0.35 if sr_in <= 4000 else 0.55
        for i in range(out_len):
            idx = min(len(pcm) - 1, int(i * sr_in / SAMPLE_RATE))
            val = (pcm[idx] - 128) / 128.0
            lp_l += alpha * (val * gl - lp_l)
            lp_r += alpha * (val * gr - lp_r)
            out_l[i] = lp_l
            out_r[i] = lp_r
        return out_l, out_r

    # PSG SFX rendered through exact T6W28 model
    stream = base64.b64decode(sfx["stream_b64"])
    is_noise = bool(sfx["is_noise"])
    ch = BytecodeChannel(stream, [], is_noise=is_noise, loop=False)
    synth = T6W28Synth()
    all_l: List[float] = []
    all_r: List[float] = []
    silent_voice = (False, 1, 15, 15, 0)
    silent_noise = (False, 4, 15, 15, 1)
    for _ in range(300):
        v = ch.step_frame()
        if is_noise:
            voices = [silent_voice, silent_voice, silent_voice, v]
        else:
            voices = [v, silent_voice, silent_voice, silent_noise]
        fl, fr = synth.render_frame(voices, fade_gain=1.2)
        all_l.extend(fl)
        all_r.extend(fr)
        if ch.done:
            break
    return all_l, all_r


def main() -> int:
    pkg_path = OUT_DIR / "compiled_zone1.json"
    if not pkg_path.exists():
        print(f"ERROR: {pkg_path} not found. Run tools/extract_sonicn_audio.py first.")
        return 1
    pkg = json.loads(pkg_path.read_text(encoding="utf-8"))

    # Ordered friendly filenames for easy auditioning
    name_map = {
        "nghz_act1_smart_hybrid": "01_nghz_act1_smart_hybrid.wav",
        "nghz_act1_clean_gg_sms": "02_nghz_act1_clean_gg_sms.wav",
        "nghz_act2_smart_hybrid": "03_nghz_act2_smart_hybrid.wav",
        "nghz_act2_clean_gg_sms": "04_nghz_act2_clean_gg_sms.wav",
        "boss_fight":             "05_boss_fight_smart_hybrid.wav",
        "title_fanfare":          "06_title_fanfare.wav",
        "invincibility":          "07_invincibility.wav",
        "act_clear":              "08_act_clear.wav",
        "boss_clear":             "09_boss_clear.wav",
    }

    print("=== Rendering Cycle-Accurate NGPC T6W28 BGM Audition WAVs ===")
    for track in pkg["tracks"]:
        out_name = name_map.get(track["name"], f"{track['name']}.wav")
        out_path = OUT_DIR / out_name
        sec, peak, rms = render_bgm_track(track, out_path)
        print("  %-34s dur=%5.1fs peak=%.3f rms=%.3f (Z80=%4d B)" % (
            out_name, sec, peak, rms, track["compressed_bytes"]))

    sfx_dir = OUT_DIR / "sfx"
    sfx_dir.mkdir(parents=True, exist_ok=True)
    showcase_l: List[float] = []
    showcase_r: List[float] = []
    gap = [0.0] * int(SAMPLE_RATE * 0.35)

    print("\n=== Rendering Hybrid PSG + MicroDMA 8-Bit DAC SFX Audition WAVs ===")
    for idx, sfx in enumerate(pkg["sfx"]):
        # Demonstrate alternating L/R stereo ring chimes for se_ring!
        if sfx["name"] == "se_ring":
            l1, r1 = render_sfx_samples(sfx, pan_override=1)
            l2, r2 = render_sfx_samples(sfx, pan_override=2)
            sl = l1 + [0.0] * int(SAMPLE_RATE * 0.12) + l2
            sr = r1 + [0.0] * int(SAMPLE_RATE * 0.12) + r2
        else:
            sl, sr = render_sfx_samples(sfx, pan_override=0)
        sp = sfx_dir / f"{idx + 1:02d}_{sfx['name']}_{sfx['kind']}.wav"
        peak, rms = write_stereo_wav(sp, sl, sr)
        print("  %-32s dur=%4.2fs peak=%.3f rms=%.3f [%s]" % (
            sp.name, len(sl) / float(SAMPLE_RATE), peak, rms, sfx["kind"].upper()))
        showcase_l.extend(sl)
        showcase_r.extend(sr)
        showcase_l.extend(gap)
        showcase_r.extend(gap)

    sc_path = OUT_DIR / "10_zone1_sfx_showcase.wav"
    peak, rms = write_stereo_wav(sc_path, showcase_l, showcase_r)
    print("\n  %-34s dur=%5.1fs peak=%.3f rms=%.3f" % (
        sc_path.name, len(showcase_l) / float(SAMPLE_RATE), peak, rms))
    return 0


if __name__ == "__main__":
    sys.exit(main())
