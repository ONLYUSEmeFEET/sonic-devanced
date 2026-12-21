#!/usr/bin/env python3
"""
Sonic Devanced - True-Stereo Z80 T6W28 Sound Driver Assembler & Verifier.

Generates build/gen_assets/z80_stereo_drv.{h,c} containing a self-contained
Z80 machine-code driver for NGPC shared Z80 RAM (0x0000..0x0FFF / CPU 0x7000..0x7FFF):
  - 0x0000..0x06FF: Z80 driver code (< 0x0700)
  - 0x0700..0x07B9: Pre-packed T6W28 note divider LUT (MIDI 43..100) + Env LUT + Pan LUT
  - 0x0800..0x09FF: Resident 18-SFX bank (up to 512 B, uploaded once at boot)
  - 0x0A00..0x0DFF: 4 x 256-byte page-aligned lock-free BGM ring buffers (Ch0..Ch3)
  - 0x0E00..0x0EFF: Shared control + 4 BGM + 4 SFX channel state blocks
  - 0x0F00..0x0FFF: Z80 stack (SP = 0x1000)

Hardware contracts verified against ares/ngp/{cpu/timers.cpp, apu/memory.cpp, psg/psg.cpp, t6w28.cpp}:
  - IM 1 IRQ (0x0038): Timer 3 rising edge at 60.000 Hz, acked via out (0xFF), a.
  - NMI (0x0066): Reads command byte at 0x8000 (TLCS-900 HW_Z80_COMM 0x00BC) into 16-byte queue.
  - Stereo T6W28: 0x4001 = Tone0/1/2 pitch + Left attn; 0x4000 = Noise pitch/ctrl + Right attn.
"""

from __future__ import annotations

import pathlib
import struct
import sys
from typing import Dict, List, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
GEN_DIR = REPO_ROOT / "build" / "gen_assets"

# Fixed Z80 RAM map (must match src/audio/sn_sfx.c and tools/extract_sonicn_audio.py!)
Z80_LUT_NOTES   = 0x0700  # 58 * 2 = 116 bytes (MIDI 43..100 -> lo4, hi6)
Z80_LUT_ENV     = 0x0780  # 10 * 4 = 40 bytes: (dec_spd, sus_add, vib_delay, vib_depth)
Z80_LUT_PAN     = 0x07B0  # 5 * 2 = 10 bytes: (dL, dR)
Z80_SFX_BASE    = 0x0800  # 512 bytes resident SFX bank (0x0800..0x09FF)
Z80_RING_BASE   = 0x0A00  # Ch0=0x0A00, Ch1=0x0B00, Ch2=0x0C00, Ch3=0x0D00

# Shared control variables (TLCS-900 accesses at 0x7000 + addr)
VAR_TICK_CNT    = 0x0E00  # u8: incremented by 60 Hz IM 1 Timer 3 ISR
VAR_BGM_ACTIVE  = 0x0E01  # u8: 0=stopped/paused, 1=playing
VAR_CMD_WR      = 0x0E02  # u8: NMI command ring write idx (0..15)
VAR_CMD_RD      = 0x0E03  # u8: main loop command ring read idx (0..15)
VAR_RING_RD     = 0x0E04  # u8[4]: Z80 read pointers (0..255) for Ch0..Ch3
VAR_RING_WR     = 0x0E08  # u8[4]: TLCS-900 write pointers (0..255) for Ch0..Ch3
VAR_RING_ALT    = 0x0E0C  # u8: toggles 0/1 for stereo alternating ring SFX pan
VAR_ALIVE_CNT   = 0x0E0D  # u8: incremented every processed 60 Hz tick
VAR_CMD_Q       = 0x0E10  # u8[16]: NMI command queue

# Channel structs (16 bytes each):
#   BGM Ch0..3: 0x0E20, 0x0E30, 0x0E40, 0x0E50
#   SFX Ch0..3: 0x0E60, 0x0E70, 0x0E80, 0x0E90
BGM_ST_BASE     = 0x0E20
SFX_ST_BASE     = 0x0E60

# Struct field offsets (16 bytes per channel, indexed via IX):
F_FLAGS   = 0   # bit0=active, bit1=is_sfx, bit2=arp_mode, bit3=slide_mode, bit4=noise_slide, bit7=is_noise
F_TIMER   = 1   # remaining frames on current event
F_AGE     = 2   # frames elapsed since note start
F_ENV     = 3   # env preset id (0..9)
F_VOL     = 4   # base attenuation (0..15)
F_PAN     = 5   # pan code (0..4)
F_NOTE0   = 6   # current MIDI note (or arp n0 / slide start / noise_cfg)
F_NOTE1   = 7   # arp n1 / slide end / noise_decay
F_NOTE2   = 8   # arp n2 (0 if 2-note arp)
F_ARP_STP = 9   # arp step frames (or slide_dur)
F_PC_LO   = 10  # SFX stream ptr lo (for BGM: unused, uses VAR_RING_RD[ch])
F_PC_HI   = 11  # SFX stream ptr hi (0 = SFX inactive)
F_CH_IDX  = 12  # channel index 0..3
F_LAST_AL = 13  # cached last attn_L (for debugging/restore)
F_LAST_AR = 14  # cached last attn_R
F_CUR_N   = 15  # current effective MIDI note (43..100)

# NMI commands
CMD_BGM_STOP    = 0x80
CMD_BGM_START   = 0x81
CMD_BGM_PAUSE   = 0x82
CMD_BGM_RESUME  = 0x83
CMD_MUTE_ALL    = 0x84


class Z80Asm:
    """Minimal, deterministic two-pass Z80 macro-assembler with strict range checks."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.labels: Dict[str, int] = {}
        self.fixups: List[Tuple[int, str, str]] = []  # (offset, kind: 'abs16'|'rel8', label)

    def pc(self) -> int:
        return len(self.buf)

    def org(self, addr: int) -> None:
        assert addr >= len(self.buf), f"ORG 0x{addr:04X} behind current PC 0x{len(self.buf):04X}"
        self.buf.extend(b"\x00" * (addr - len(self.buf)))

    def label(self, name: str) -> None:
        assert name not in self.labels, f"Duplicate label {name}"
        self.labels[name] = len(self.buf)

    def db(self, *vals: int) -> None:
        for v in vals:
            self.buf.append(v & 0xFF)

    def dw(self, *vals: int) -> None:
        for v in vals:
            self.buf.extend((v & 0xFF, (v >> 8) & 0xFF))

    def emit(self, *bs: int) -> None:
        self.buf.extend(b & 0xFF for b in bs)

    def emit_abs(self, prefix: Tuple[int, ...], lbl: str) -> None:
        self.buf.extend(prefix)
        self.fixups.append((len(self.buf), "abs16", lbl))
        self.buf.extend((0, 0))

    def emit_rel(self, op: int, lbl: str) -> None:
        self.buf.append(op)
        self.fixups.append((len(self.buf), "rel8", lbl))
        self.buf.append(0)

    # Mnemonics
    def nop(self) -> None: self.emit(0x00)
    def di(self) -> None: self.emit(0xF3)
    def ei(self) -> None: self.emit(0xFB)
    def im1(self) -> None: self.emit(0xED, 0x56)
    def ret(self) -> None: self.emit(0xC9)
    def ret_z(self) -> None: self.emit(0xC8)
    def ret_nz(self) -> None: self.emit(0xC0)
    def ret_c(self) -> None: self.emit(0xD8)
    def ret_nc(self) -> None: self.emit(0xD0)
    def reti(self) -> None: self.emit(0xED, 0x4D)
    def retn(self) -> None: self.emit(0xED, 0x45)
    def out_imm_a(self, port: int) -> None: self.emit(0xD3, port)
    def push_af(self) -> None: self.emit(0xF5)
    def pop_af(self) -> None: self.emit(0xF1)
    def push_bc(self) -> None: self.emit(0xC5)
    def pop_bc(self) -> None: self.emit(0xC1)
    def push_de(self) -> None: self.emit(0xD5)
    def pop_de(self) -> None: self.emit(0xD1)
    def push_hl(self) -> None: self.emit(0xE5)
    def pop_hl(self) -> None: self.emit(0xE1)
    def push_ix(self) -> None: self.emit(0xDD, 0xE5)
    def pop_ix(self) -> None: self.emit(0xDD, 0xE1)
    def jp(self, lbl: str) -> None: self.emit_abs((0xC3,), lbl)
    def jp_z(self, lbl: str) -> None: self.emit_abs((0xCA,), lbl)
    def jp_nz(self, lbl: str) -> None: self.emit_abs((0xC2,), lbl)
    def jp_c(self, lbl: str) -> None: self.emit_abs((0xDA,), lbl)
    def jp_nc(self, lbl: str) -> None: self.emit_abs((0xD2,), lbl)
    def call(self, lbl: str) -> None: self.emit_abs((0xCD,), lbl)
    def jr(self, lbl: str) -> None: self.emit_rel(0x18, lbl)
    def jr_z(self, lbl: str) -> None: self.emit_rel(0x28, lbl)
    def jr_nz(self, lbl: str) -> None: self.emit_rel(0x20, lbl)
    def jr_c(self, lbl: str) -> None: self.emit_rel(0x38, lbl)
    def jr_nc(self, lbl: str) -> None: self.emit_rel(0x30, lbl)
    def djnz(self, lbl: str) -> None: self.emit_rel(0x10, lbl)

    def ld_sp_imm(self, v: int) -> None: self.emit(0x31, v & 0xFF, (v >> 8) & 0xFF)
    def ld_bc_imm(self, v: int) -> None: self.emit(0x01, v & 0xFF, (v >> 8) & 0xFF)
    def ld_de_imm(self, v: int) -> None: self.emit(0x11, v & 0xFF, (v >> 8) & 0xFF)
    def ld_hl_imm(self, v: int) -> None: self.emit(0x21, v & 0xFF, (v >> 8) & 0xFF)
    def ld_ix_imm(self, v: int) -> None: self.emit(0xDD, 0x21, v & 0xFF, (v >> 8) & 0xFF)
    def ld_a_imm(self, v: int) -> None: self.emit(0x3E, v & 0xFF)
    def ld_b_imm(self, v: int) -> None: self.emit(0x06, v & 0xFF)
    def ld_c_imm(self, v: int) -> None: self.emit(0x0E, v & 0xFF)
    def ld_d_imm(self, v: int) -> None: self.emit(0x16, v & 0xFF)
    def ld_e_imm(self, v: int) -> None: self.emit(0x1E, v & 0xFF)
    def ld_h_imm(self, v: int) -> None: self.emit(0x26, v & 0xFF)
    def ld_l_imm(self, v: int) -> None: self.emit(0x2E, v & 0xFF)
    def ld_a_mem(self, addr: int) -> None: self.emit(0x3A, addr & 0xFF, (addr >> 8) & 0xFF)
    def ld_mem_a(self, addr: int) -> None: self.emit(0x32, addr & 0xFF, (addr >> 8) & 0xFF)
    def ld_hl_mem(self, addr: int) -> None: self.emit(0x2A, addr & 0xFF, (addr >> 8) & 0xFF)
    def ld_mem_hl(self, addr: int) -> None: self.emit(0x22, addr & 0xFF, (addr >> 8) & 0xFF)

    # Register moves
    def ld_r_r(self, dst: str, src: str) -> None:
        m = {"b": 0, "c": 1, "d": 2, "e": 3, "h": 4, "l": 5, "(hl)": 6, "a": 7}
        self.emit(0x40 | (m[dst] << 3) | m[src])

    def ld_ix_r(self, off: int, src: str) -> None:
        m = {"b": 0, "c": 1, "d": 2, "e": 3, "h": 4, "l": 5, "a": 7}
        self.emit(0xDD, 0x70 | m[src], off & 0xFF)

    def ld_r_ix(self, dst: str, off: int) -> None:
        m = {"b": 0, "c": 1, "d": 2, "e": 3, "h": 4, "l": 5, "a": 7}
        self.emit(0xDD, 0x46 | (m[dst] << 3), off & 0xFF)

    def ld_ix_imm8(self, off: int, val: int) -> None:
        self.emit(0xDD, 0x36, off & 0xFF, val & 0xFF)

    def inc_ix(self, off: int) -> None: self.emit(0xDD, 0x34, off & 0xFF)
    def dec_ix(self, off: int) -> None: self.emit(0xDD, 0x35, off & 0xFF)
    def bit_ix(self, bit: int, off: int) -> None: self.emit(0xDD, 0xCB, off & 0xFF, 0x46 | (bit << 3))
    def set_ix(self, bit: int, off: int) -> None: self.emit(0xDD, 0xCB, off & 0xFF, 0xC6 | (bit << 3))
    def res_ix(self, bit: int, off: int) -> None: self.emit(0xDD, 0xCB, off & 0xFF, 0x86 | (bit << 3))
    def add_ix_de(self) -> None: self.emit(0xDD, 0x19)
    def add_hl_de(self) -> None: self.emit(0x19)
    def add_hl_bc(self) -> None: self.emit(0x09)
    def add_hl_hl(self) -> None: self.emit(0x29)
    def inc_hl(self) -> None: self.emit(0x23)
    def inc_de(self) -> None: self.emit(0x13)
    def inc_a(self) -> None: self.emit(0x3C)
    def dec_a(self) -> None: self.emit(0x3D)
    def inc_b(self) -> None: self.emit(0x04)
    def dec_b(self) -> None: self.emit(0x05)
    def inc_c(self) -> None: self.emit(0x0C)
    def dec_c(self) -> None: self.emit(0x0D)
    def inc_e(self) -> None: self.emit(0x1C)
    def inc_l(self) -> None: self.emit(0x2C)
    def xor_a(self) -> None: self.emit(0xAF)
    def or_a(self) -> None: self.emit(0xB7)
    def or_b(self) -> None: self.emit(0xB0)
    def or_c(self) -> None: self.emit(0xB1)
    def or_e(self) -> None: self.emit(0xB3)
    def and_imm(self, v: int) -> None: self.emit(0xE6, v & 0xFF)
    def or_imm(self, v: int) -> None: self.emit(0xF6, v & 0xFF)
    def xor_imm(self, v: int) -> None: self.emit(0xEE, v & 0xFF)
    def add_a_imm(self, v: int) -> None: self.emit(0xC6, v & 0xFF)
    def add_a_b(self) -> None: self.emit(0x80)
    def add_a_c(self) -> None: self.emit(0x81)
    def add_a_e(self) -> None: self.emit(0x83)
    def add_a_l(self) -> None: self.emit(0x85)
    def add_a_a(self) -> None: self.emit(0x87)
    def sub_imm(self, v: int) -> None: self.emit(0xD6, v & 0xFF)
    def sub_b(self) -> None: self.emit(0x90)
    def sub_c(self) -> None: self.emit(0x91)
    def sub_d(self) -> None: self.emit(0x92)
    def sub_l(self) -> None: self.emit(0x95)
    def cp_imm(self, v: int) -> None: self.emit(0xFE, v & 0xFF)
    def cp_b(self) -> None: self.emit(0xB8)
    def cp_c(self) -> None: self.emit(0xB9)
    def cp_d(self) -> None: self.emit(0xBA)
    def cp_hl(self) -> None: self.emit(0xBE)
    def srl_a(self) -> None: self.emit(0xCB, 0x3F)
    def rla(self) -> None: self.emit(0x17)
    def rrca(self) -> None: self.emit(0x0F)
    def rlca(self) -> None: self.emit(0x07)
    def bit_a(self, bit: int) -> None: self.emit(0xCB, 0x47 | (bit << 3))

    def finalize(self) -> bytes:
        for off, kind, lbl in self.fixups:
            assert lbl in self.labels, f"Unresolved Z80 label: {lbl}"
            tgt = self.labels[lbl]
            if kind == "abs16":
                self.buf[off] = tgt & 0xFF
                self.buf[off + 1] = (tgt >> 8) & 0xFF
            elif kind == "rel8":
                rel = tgt - (off + 1)
                assert -128 <= rel <= 127, f"Relative branch to {lbl} out of range ({rel}) at 0x{off:04X}"
                self.buf[off] = rel & 0xFF
        return bytes(self.buf)


def build_driver_binary() -> bytes:
    a = Z80Asm()

    # ------------------------------------------------------------------
    # 0x0000: Reset Vector
    # ------------------------------------------------------------------
    a.jp("main_init")

    # ------------------------------------------------------------------
    # 0x0038: IM 1 Timer 3 60.000 Hz Tick ISR
    # ------------------------------------------------------------------
    a.org(0x0038)
    a.push_af()
    a.ld_a_mem(VAR_TICK_CNT)
    a.inc_a()
    a.ld_mem_a(VAR_TICK_CNT)
    a.out_imm_a(0xFF)  # Acknowledge NGPC Timer 3 IRQ line!
    a.pop_af()
    a.ei()
    a.reti()

    # ------------------------------------------------------------------
    # 0x0066: NMI Command Intake ISR (TLCS-900 writes 0x00BC + pulses 0x00BA)
    # ------------------------------------------------------------------
    a.org(0x0066)
    a.push_af()
    a.push_hl()
    a.ld_a_mem(0x8000)       # Read command byte from TLCS-900 HW_Z80_COMM
    a.ld_hl_imm(VAR_CMD_Q)
    a.push_af()
    a.ld_a_mem(VAR_CMD_WR)
    a.and_imm(0x0F)
    a.add_a_imm(VAR_CMD_Q & 0xFF)
    a.ld_r_r("l", "a")
    a.pop_af()
    a.ld_r_r("(hl)", "a")
    a.ld_a_mem(VAR_CMD_WR)
    a.inc_a()
    a.and_imm(0x0F)
    a.ld_mem_a(VAR_CMD_WR)
    a.pop_hl()
    a.pop_af()
    a.retn()

    # ------------------------------------------------------------------
    # 0x0090: Cold Initialization
    # ------------------------------------------------------------------
    a.org(0x0090)
    a.label("main_init")
    a.di()
    a.ld_sp_imm(0x1000)
    a.im1()
    a.call("psg_silence_all")
    # Zero work RAM 0x0E00..0x0EFF
    a.ld_hl_imm(VAR_TICK_CNT)
    a.ld_b_imm(0)  # 256 bytes
    a.xor_a()
    a.label("zero_loop")
    a.ld_r_r("(hl)", "a")
    a.inc_hl()
    a.djnz("zero_loop")
    # Initialize channel indices in BGM (0..3) and SFX (0..3) structs
    a.call("init_ch_structs")
    a.out_imm_a(0xFF)  # Clear any pending IRQ before enabling
    a.ei()

    # ------------------------------------------------------------------
    # Main Loop: drain NMI commands, then step 60 Hz ticks
    # ------------------------------------------------------------------
    a.label("main_loop")
    a.call("drain_cmds")
    a.ld_a_mem(VAR_TICK_CNT)
    a.or_a()
    a.jr_z("main_loop")
    # Consume 1 tick atomically
    a.di()
    a.ld_a_mem(VAR_TICK_CNT)
    a.dec_a()
    a.ld_mem_a(VAR_TICK_CNT)
    a.ei()
    # Bump alive counter
    a.ld_a_mem(VAR_ALIVE_CNT)
    a.inc_a()
    a.ld_mem_a(VAR_ALIVE_CNT)
    # Step 4 BGM channels (only if VAR_BGM_ACTIVE != 0)
    a.ld_a_mem(VAR_BGM_ACTIVE)
    a.or_a()
    a.jr_z("skip_bgm")
    a.ld_ix_imm(BGM_ST_BASE)
    a.ld_b_imm(4)
    a.label("bgm_loop")
    a.push_bc()
    a.call("step_channel")
    a.ld_de_imm(16)
    a.add_ix_de()
    a.pop_bc()
    a.djnz("bgm_loop")
    a.label("skip_bgm")
    # Step 4 SFX channels (always active even when BGM is paused/stopped)
    a.ld_ix_imm(SFX_ST_BASE)
    a.ld_b_imm(4)
    a.label("sfx_loop")
    a.push_bc()
    a.call("step_channel")
    a.ld_de_imm(16)
    a.add_ix_de()
    a.pop_bc()
    a.djnz("sfx_loop")
    # Render final T6W28 registers for all 4 hardware voices (SFX overrides BGM!)
    a.call("render_psg_all")
    a.jr("main_loop")

    # ------------------------------------------------------------------
    # Helper: psg_silence_all -> writes 0x9F/0xBF/0xDF/0xFF to 0x4001 & 0x4000
    # ------------------------------------------------------------------
    a.label("psg_silence_all")
    for reg in (0x9F, 0xBF, 0xDF, 0xFF):
        a.ld_a_imm(reg)
        a.ld_mem_a(0x4001)
        a.ld_mem_a(0x4000)
    a.ret()

    # ------------------------------------------------------------------
    # Helper: init_ch_structs (sets F_CH_IDX and F_FLAGS bit1/bit7)
    # ------------------------------------------------------------------
    a.label("init_ch_structs")
    a.ld_ix_imm(BGM_ST_BASE)
    a.ld_c_imm(0)
    a.label("init_bgm_l")
    a.ld_ix_r(F_CH_IDX, "c")
    a.ld_a_imm(0x00)
    a.ld_r_r("b", "c")
    a.ld_a_r_check = None
    a.ld_r_r("a", "c")
    a.cp_imm(3)
    a.jr_nz("init_bgm_not_n")
    a.ld_a_imm(0x80)
    a.jr("init_bgm_stf")
    a.label("init_bgm_not_n")
    a.xor_a()
    a.label("init_bgm_stf")
    a.ld_ix_r(F_FLAGS, "a")
    a.ld_ix_imm8(F_VOL, 2)
    a.ld_ix_imm8(F_TIMER, 0)
    a.ld_de_imm(16)
    a.add_ix_de()
    a.inc_c()
    a.ld_r_r("a", "c")
    a.cp_imm(4)
    a.jr_nz("init_bgm_l")
    # SFX structs
    a.ld_ix_imm(SFX_ST_BASE)
    a.ld_c_imm(0)
    a.label("init_sfx_l")
    a.ld_ix_r(F_CH_IDX, "c")
    a.ld_r_r("a", "c")
    a.cp_imm(3)
    a.jr_nz("init_sfx_not_n")
    a.ld_a_imm(0x82)  # is_noise | is_sfx
    a.jr("init_sfx_stf")
    a.label("init_sfx_not_n")
    a.ld_a_imm(0x02)  # is_sfx
    a.label("init_sfx_stf")
    a.ld_ix_r(F_FLAGS, "a")
    a.ld_ix_imm8(F_PC_HI, 0)
    a.ld_ix_imm8(F_TIMER, 0)
    a.ld_de_imm(16)
    a.add_ix_de()
    a.inc_c()
    a.ld_r_r("a", "c")
    a.cp_imm(4)
    a.jr_nz("init_sfx_l")
    a.ret()

    # ------------------------------------------------------------------
    # Helper: drain_cmds (processes NMI command ring)
    # ------------------------------------------------------------------
    a.label("drain_cmds")
    a.ld_a_mem(VAR_CMD_RD)
    a.ld_r_r("b", "a")
    a.ld_a_mem(VAR_CMD_WR)
    a.cp_b()
    a.ret_z()
    # Read cmd = CMD_Q[CMD_RD]
    a.ld_hl_imm(VAR_CMD_Q)
    a.ld_r_r("a", "b")
    a.add_a_imm(VAR_CMD_Q & 0xFF)
    a.ld_r_r("l", "a")
    a.ld_r_r("c", "(hl)")
    a.ld_r_r("a", "b")
    a.inc_a()
    a.and_imm(0x0F)
    a.ld_mem_a(VAR_CMD_RD)
    a.ld_r_r("a", "c")
    # Dispatch command in A
    a.cp_imm(CMD_BGM_STOP)
    a.jr_z("cmd_bgm_stop")
    a.cp_imm(CMD_BGM_START)
    a.jr_z("cmd_bgm_start")
    a.cp_imm(CMD_BGM_PAUSE)
    a.jr_z("cmd_bgm_pause")
    a.cp_imm(CMD_BGM_RESUME)
    a.jr_z("cmd_bgm_resume")
    a.cp_imm(CMD_MUTE_ALL)
    a.jr_z("cmd_mute_all")
    # Else 1..18 = Play SFX!
    a.or_a()
    a.jr_z("drain_cmds")
    a.cp_imm(19)
    a.jr_nc("drain_cmds")
    a.call("start_sfx_a")
    a.jr("drain_cmds")

    a.label("cmd_bgm_stop")
    a.call("reset_bgm_state")
    a.call("psg_silence_all")
    a.xor_a()
    a.ld_mem_a(VAR_BGM_ACTIVE)
    a.jr("drain_cmds")

    a.label("cmd_bgm_start")
    a.call("reset_bgm_state")
    a.ld_a_imm(1)
    a.ld_mem_a(VAR_BGM_ACTIVE)
    a.jr("drain_cmds")

    a.label("cmd_bgm_pause")
    a.xor_a()
    a.ld_mem_a(VAR_BGM_ACTIVE)
    a.call("psg_silence_all")
    a.jr("drain_cmds")

    a.label("cmd_bgm_resume")
    a.ld_a_imm(1)
    a.ld_mem_a(VAR_BGM_ACTIVE)
    a.jr("drain_cmds")

    a.label("cmd_mute_all")
    a.xor_a()
    a.ld_mem_a(VAR_BGM_ACTIVE)
    a.call("reset_bgm_state")
    # Also stop all SFX
    a.ld_ix_imm(SFX_ST_BASE)
    a.ld_b_imm(4)
    a.label("mute_sfx_l")
    a.ld_ix_imm8(F_PC_HI, 0)
    a.res_ix(0, F_FLAGS)
    a.ld_de_imm(16)
    a.add_ix_de()
    a.djnz("mute_sfx_l")
    a.call("psg_silence_all")
    a.jp("drain_cmds")

    # ------------------------------------------------------------------
    # Helper: reset_bgm_state (clears BGM structs & sets RING_RD[0..3]=0)
    # ------------------------------------------------------------------
    a.label("reset_bgm_state")
    a.ld_hl_imm(BGM_ST_BASE)
    a.ld_b_imm(64)
    a.xor_a()
    a.label("rbs_z")
    a.ld_r_r("(hl)", "a")
    a.inc_hl()
    a.djnz("rbs_z")
    # Reset RING_RD[0..3] = 0
    a.ld_hl_imm(VAR_RING_RD)
    a.ld_b_imm(4)
    a.label("rbs_rd")
    a.ld_r_r("(hl)", "a")
    a.inc_hl()
    a.djnz("rbs_rd")
    # Restore ch indices & flags
    a.ld_ix_imm(BGM_ST_BASE)
    a.ld_c_imm(0)
    a.label("rbs_ci")
    a.ld_ix_r(F_CH_IDX, "c")
    a.ld_ix_imm8(F_VOL, 2)
    a.ld_r_r("a", "c")
    a.cp_imm(3)
    a.jr_nz("rbs_nn")
    a.set_ix(7, F_FLAGS)
    a.label("rbs_nn")
    a.ld_de_imm(16)
    a.add_ix_de()
    a.inc_c()
    a.ld_r_r("a", "c")
    a.cp_imm(4)
    a.jr_nz("rbs_ci")
    a.ret()

    # ------------------------------------------------------------------
    # Helper: start_sfx_a (A = 1..18)
    # Looks up Z80_SFX_BASE + A*2 -> ptr; byte0 = ch_slot (0..3); rest = bytecode
    # ------------------------------------------------------------------
    a.label("start_sfx_a")
    a.push_af()
    a.add_a_a()  # A * 2
    a.ld_hl_imm(Z80_SFX_BASE)
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)
    a.add_hl_de()
    a.ld_r_r("e", "(hl)")
    a.inc_hl()
    a.ld_r_r("d", "(hl)")
    # Check non-zero ptr
    a.ld_r_r("a", "d")
    a.or_e()
    a.jr_nz("sfx_valid")
    a.pop_af()
    a.ret()
    a.label("sfx_valid")
    # DE = ptr to [ch_slot, opcodes...]
    a.ld_r_r("h", "d")
    a.ld_r_r("l", "e")
    a.ld_r_r("c", "(hl)")    # C = ch_slot (0..3)
    a.inc_hl()               # HL = bytecode start
    # Compute IX = SFX_ST_BASE + C * 16
    a.ld_r_r("a", "c")
    a.add_a_a()
    a.add_a_a()
    a.add_a_a()
    a.add_a_a()
    a.ld_ix_imm(SFX_ST_BASE)
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)
    a.add_ix_de()
    # Initialize SFX struct
    a.ld_ix_r(F_PC_LO, "l")
    a.ld_ix_r(F_PC_HI, "h")
    a.ld_ix_imm8(F_TIMER, 0)
    a.ld_ix_imm8(F_AGE, 0)
    a.ld_ix_imm8(F_ENV, 8)   # sfx_flat default
    a.ld_ix_imm8(F_VOL, 0)
    a.ld_ix_imm8(F_PAN, 0)
    a.ld_ix_r(F_CH_IDX, "c")
    a.ld_r_r("a", "c")
    a.cp_imm(3)
    a.jr_nz("sfx_not_n")
    a.ld_a_imm(0x82)
    a.jr("sfx_sf")
    a.label("sfx_not_n")
    a.ld_a_imm(0x02)
    a.label("sfx_sf")
    a.ld_ix_r(F_FLAGS, "a")
    # If SFX ID == 3 (SN_SFX_RING), alternate stereo pan L/R!
    a.pop_af()
    a.cp_imm(3)
    a.ret_nz()
    a.ld_a_mem(VAR_RING_ALT)
    a.xor_imm(1)
    a.ld_mem_a(VAR_RING_ALT)
    a.inc_a()  # 1 = Left bias, 2 = Right bias
    a.ld_ix_r(F_PAN, "a")
    a.ret()

    # ------------------------------------------------------------------
    # Helper: fetch_byte (IX = channel struct) -> A = byte, Carry=1 if empty/underrun
    # ------------------------------------------------------------------
    a.label("fetch_byte")
    a.bit_ix(1, F_FLAGS)  # is_sfx?
    a.jr_z("fb_bgm")
    # SFX fetch from (F_PC_HI:F_PC_LO)
    a.ld_r_ix("h", F_PC_HI)
    a.ld_r_r("a", "h")
    a.or_a()
    a.jr_nz("fb_sfx_ok")
    a.ld_a_imm(0)
    a.emit(0x37)  # scf (empty)
    a.ret()
    a.label("fb_sfx_ok")
    a.ld_r_ix("l", F_PC_LO)
    a.ld_r_r("a", "(hl)")
    a.inc_hl()
    a.ld_ix_r(F_PC_LO, "l")
    a.ld_ix_r(F_PC_HI, "h")
    a.or_a()  # clear carry
    a.ret()

    # BGM fetch from page-aligned 256-byte ring buffer at (0x08 + ch):RING_RD[ch]
    a.label("fb_bgm")
    a.ld_r_ix("e", F_CH_IDX)
    a.ld_d_imm(0)
    a.ld_hl_imm(VAR_RING_RD)
    a.add_hl_de()
    a.ld_r_r("b", "(hl)")     # B = rd
    a.ld_hl_imm(VAR_RING_WR)
    a.add_hl_de()
    a.ld_r_r("a", "(hl)")     # A = wr
    a.cp_b()
    a.jr_nz("fb_bgm_ok")
    a.emit(0x37)              # scf -> ring empty (wait cleanly until VBlank refills)
    a.ret()
    a.label("fb_bgm_ok")
    # Read byte at H = 0x08 + ch, L = rd
    a.ld_r_r("a", "e")
    a.add_a_imm(Z80_RING_BASE >> 8)
    a.ld_r_r("h", "a")
    a.ld_r_r("l", "b")
    a.ld_r_r("c", "(hl)")     # C = byte!
    # Store rd + 1 back to VAR_RING_RD[ch]
    a.inc_b()
    a.ld_hl_imm(VAR_RING_RD)
    a.add_hl_de()
    a.ld_r_r("(hl)", "b")
    a.ld_r_r("a", "c")
    a.or_a()                  # clear carry
    a.ret()

    # ------------------------------------------------------------------
    # Helper: step_channel (IX = channel struct) -> advances 1 frame @ 60 Hz
    # ------------------------------------------------------------------
    a.label("step_channel")
    # If SFX and F_PC_HI == 0 and timer == 0, nothing to do
    a.bit_ix(1, F_FLAGS)
    a.jr_z("sc_run")
    a.ld_r_ix("a", F_PC_HI)
    a.or_a()
    a.jr_nz("sc_run")
    a.ld_r_ix("a", F_TIMER)
    a.or_a()
    a.ret_z()

    a.label("sc_run")
    a.ld_r_ix("a", F_TIMER)
    a.or_a()
    a.jp_nz("sc_tick_active")

    # Timer == 0 -> fetch & parse opcodes until timed op or OP_END or ring empty
    a.label("sc_parse_loop")
    a.call("fetch_byte")
    a.ret_c()                 # Ring empty / SFX done
    # Dispatch opcode in A
    a.or_a()                  # OP_END (0x00)
    a.jr_nz("op_not_end")
    a.res_ix(0, F_FLAGS)      # active = 0
    a.ld_ix_imm8(F_PC_HI, 0)  # stop SFX (for BGM one-shot, stays silent)
    a.ret()

    a.label("op_not_end")
    a.cp_imm(1)               # OP_REST <dur>
    a.jr_nz("op_not_rest")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_TIMER, "a")
    a.res_ix(0, F_FLAGS)      # active = 0
    a.jp("sc_tick_active")

    a.label("op_not_rest")
    a.cp_imm(2)               # OP_NOTE <midi> <dur>
    a.jr_nz("op_not_note")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE0, "a")
    a.ld_ix_r(F_CUR_N, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_TIMER, "a")
    a.ld_ix_imm8(F_AGE, 0)
    a.set_ix(0, F_FLAGS)      # active = 1
    a.res_ix(2, F_FLAGS)      # arp = 0
    a.res_ix(3, F_FLAGS)      # slide = 0
    a.res_ix(4, F_FLAGS)      # noise_slide = 0
    a.jp("sc_tick_active")

    a.label("op_not_note")
    a.cp_imm(3)               # OP_ARP <n0> <n1> <n2> <step> <dur>
    a.jr_nz("op_not_arp")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE0, "a")
    a.ld_ix_r(F_CUR_N, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE1, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE2, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_ARP_STP, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_TIMER, "a")
    a.ld_ix_imm8(F_AGE, 0)
    a.set_ix(0, F_FLAGS)
    a.set_ix(2, F_FLAGS)      # arp = 1
    a.res_ix(3, F_FLAGS)
    a.res_ix(4, F_FLAGS)
    a.jp("sc_tick_active")

    a.label("op_not_arp")
    a.cp_imm(4)               # OP_NOISE <cfg> <attn> <decay> <dur>
    a.jr_nz("op_not_noise")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE0, "a")   # noise_cfg
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_VOL, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE1, "a")   # noise_decay
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_TIMER, "a")
    a.ld_ix_imm8(F_AGE, 0)
    a.set_ix(0, F_FLAGS)
    a.res_ix(4, F_FLAGS)      # static noise (not swept)
    # Trigger LFSR reset on noise hit via F_ARP_STP = 1 (retrigger flag)
    a.ld_ix_imm8(F_ARP_STP, 1)
    a.jp("sc_tick_active")

    a.label("op_not_noise")
    a.cp_imm(5)               # OP_SET_VOL <attn>
    a.jr_nz("op_not_vol")
    a.call("fetch_byte")
    a.ret_c()
    a.and_imm(0x0F)
    a.ld_ix_r(F_VOL, "a")
    a.jp("sc_parse_loop")

    a.label("op_not_vol")
    a.cp_imm(6)               # OP_SET_PAN <pan>
    a.jr_nz("op_not_pan")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_PAN, "a")
    a.jp("sc_parse_loop")

    a.label("op_not_pan")
    a.cp_imm(7)               # OP_SET_ENV <env_id>
    a.jr_nz("op_not_env")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_ENV, "a")
    a.jp("sc_parse_loop")

    a.label("op_not_env")
    a.cp_imm(11)              # OP_PITCH_SLIDE <n0> <n1> <dur>
    a.jr_nz("op_not_pslide")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE0, "a")
    a.ld_ix_r(F_CUR_N, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE1, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_TIMER, "a")
    a.ld_ix_r(F_ARP_STP, "a")  # save total slide_dur
    a.ld_ix_imm8(F_AGE, 0)
    a.set_ix(0, F_FLAGS)
    a.res_ix(2, F_FLAGS)
    a.set_ix(3, F_FLAGS)       # slide = 1
    a.res_ix(4, F_FLAGS)
    a.jp("sc_tick_active")

    a.label("op_not_pslide")
    a.cp_imm(12)              # OP_NOISE_SLIDE <n0> <n1> <attn> <dur>
    a.jr_nz("op_unknown")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE0, "a")
    a.ld_ix_r(F_CUR_N, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_NOTE1, "a")
    a.call("fetch_byte")      # attn | (0x10 for periodic/metallic 0xE3 noise)
    a.ret_c()
    a.ld_r_r("b", "a")
    a.and_imm(0x0F)
    a.ld_ix_r(F_VOL, "a")
    a.call("fetch_byte")
    a.ret_c()
    a.ld_ix_r(F_TIMER, "a")
    a.ld_ix_r(F_ARP_STP, "a")  # slide_dur
    a.ld_ix_imm8(F_AGE, 0)
    a.set_ix(0, F_FLAGS)
    a.set_ix(4, F_FLAGS)       # noise_slide = 1
    a.ld_r_r("a", "b")
    a.and_imm(0x10)
    a.jr_z("ns_white")
    a.ld_ix_imm8(F_NOTE2, 2)   # retrigger flag: 2 = periodic/metallic 0xE3
    a.jr("ns_mode_ok")
    a.label("ns_white")
    a.ld_ix_imm8(F_NOTE2, 1)   # retrigger flag: 1 = white noise 0xE7
    a.label("ns_mode_ok")
    a.jp("sc_tick_active")

    a.label("op_unknown")
    a.jp("sc_parse_loop")

    # ------------------------------------------------------------------
    # Advance active event by 1 frame (update arp/slide note, age++, timer--)
    # ------------------------------------------------------------------
    a.label("sc_tick_active")
    a.bit_ix(0, F_FLAGS)
    a.jp_z("sc_dec_timer")
    # Update arpeggio if bit2 set
    a.bit_ix(2, F_FLAGS)
    a.jr_z("sc_chk_slide")
    # idx = (age / max(1, arp_stp)) % (3 if note2 != 0 else 2)
    a.ld_r_ix("b", F_ARP_STP)
    a.ld_r_r("a", "b")
    a.or_a()
    a.jr_nz("arp_stp_ok")
    a.ld_b_imm(1)
    a.label("arp_stp_ok")
    a.ld_r_ix("a", F_AGE)
    a.ld_c_imm(0)
    a.label("arp_div_l")
    a.cp_b()
    a.jr_c("arp_div_done")
    a.sub_b()
    a.inc_c()
    a.jr("arp_div_l")
    a.label("arp_div_done")
    # C = step_count; mod 2 or 3
    a.ld_r_ix("a", F_NOTE2)
    a.or_a()
    a.jr_nz("arp_mod3")
    a.ld_r_r("a", "c")
    a.and_imm(1)
    a.jr("arp_pick")
    a.label("arp_mod3")
    a.ld_r_r("a", "c")
    a.label("arp_m3_l")
    a.cp_imm(3)
    a.jr_c("arp_pick")
    a.sub_imm(3)
    a.jr("arp_m3_l")
    a.label("arp_pick")
    a.or_a()
    a.jr_nz("arp_p1")
    a.ld_r_ix("a", F_NOTE0)
    a.jr("arp_set")
    a.label("arp_p1")
    a.cp_imm(1)
    a.jr_nz("arp_p2")
    a.ld_r_ix("a", F_NOTE1)
    a.jr("arp_set")
    a.label("arp_p2")
    a.ld_r_ix("a", F_NOTE2)
    a.label("arp_set")
    a.ld_ix_r(F_CUR_N, "a")
    a.jp("sc_inc_age")

    # Update pitch slide (bit3) or noise slide (bit4):
    # Exact duration-scaled linear interpolation across dur frames:
    #   cur_n = n0 +/- floor((abs(n1 - n0) * age + denom/2) / denom), denom = max(1, dur - 1)
    a.label("sc_chk_slide")
    a.ld_r_ix("a", F_FLAGS)
    a.and_imm(0x18)
    a.jp_z("sc_inc_age")
    a.ld_r_ix("a", F_ARP_STP)  # slide_dur
    a.cp_imm(2)
    a.jr_c("sl_set_end")       # dur <= 1 -> snap directly to F_NOTE1
    a.dec_a()
    a.ld_r_r("b", "a")         # B = denom = dur - 1 (>= 1)
    a.ld_r_ix("a", F_AGE)
    a.cp_b()
    a.jr_nc("sl_set_end")      # age >= denom -> snap to F_NOTE1
    a.ld_r_r("c", "a")         # C = age
    a.ld_r_ix("d", F_NOTE0)    # D = n0
    a.ld_r_ix("a", F_NOTE1)    # A = n1
    a.cp_d()
    a.jp_z("sc_inc_age")       # n0 == n1 -> flat
    a.ld_e_imm(0)              # E = 0 -> upward
    a.jr_nc("sl_abs_ok")
    a.ld_e_imm(1)              # E = 1 -> downward
    a.ld_r_r("a", "d")
    a.ld_r_ix("d", F_NOTE1)    # swap: A = n0, D = n1
    a.label("sl_abs_ok")
    a.sub_d()                  # A = abs(n1 - n0)
    a.push_de()                # save E = direction
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)              # DE = abs(n1 - n0)
    a.ld_hl_imm(0)             # HL = accumulator
    a.ld_r_r("a", "c")         # A = age
    a.ld_c_imm(8)              # 8-bit shift-add multiply: HL = DE * age
    a.label("sl_mul_l")
    a.add_hl_hl()
    a.rlca()
    a.jr_nc("sl_mul_skip")
    a.add_hl_de()
    a.label("sl_mul_skip")
    a.dec_c()
    a.jr_nz("sl_mul_l")
    # Round half-up: HL += (B >> 1)
    a.ld_r_r("a", "b")
    a.srl_a()
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)
    a.add_hl_de()
    # Explicit zero-divisor guard before 16-by-8 restoring division HL / B
    a.ld_r_r("a", "b")
    a.or_a()
    a.jr_nz("sl_div_ok")
    a.ld_b_imm(1)
    a.label("sl_div_ok")
    a.xor_a()                  # A = remainder
    a.ld_c_imm(16)
    a.label("sl_div_l")
    a.add_hl_hl()
    a.rla()
    a.jr_c("sl_div_sub")       # 9-bit remainder >= 256 >= B
    a.cp_b()
    a.jr_c("sl_div_no_sub")
    a.label("sl_div_sub")
    a.sub_b()
    a.inc_l()
    a.label("sl_div_no_sub")
    a.dec_c()
    a.jr_nz("sl_div_l")
    a.pop_de()                 # restore E = direction (0=up, 1=down)
    a.ld_r_r("a", "e")
    a.or_a()
    a.ld_r_ix("a", F_NOTE0)
    a.jr_nz("sl_dir_dn")
    a.add_a_l()
    a.jr("sl_st")
    a.label("sl_dir_dn")
    a.sub_l()
    a.jr("sl_st")
    a.label("sl_set_end")
    a.ld_r_ix("a", F_NOTE1)
    a.label("sl_st")
    a.ld_ix_r(F_CUR_N, "a")

    a.label("sc_inc_age")
    a.ld_r_ix("a", F_AGE)
    a.cp_imm(250)
    a.jr_nc("sc_dec_timer")
    a.inc_ix(F_AGE)

    a.label("sc_dec_timer")
    a.ld_r_ix("a", F_TIMER)
    a.or_a()
    a.ret_z()
    a.dec_ix(F_TIMER)
    a.ret()

    # ------------------------------------------------------------------
    # Helper: render_psg_all (for ch 0..3, picks SFX if active else BGM, writes T6W28!)
    # ------------------------------------------------------------------
    a.label("render_psg_all")
    a.ld_c_imm(0)  # C = hardware voice 0..3
    a.label("rpa_loop")
    a.push_bc()
    # Check if SFX[C] is active (F_PC_HI != 0 or F_TIMER != 0)
    a.ld_r_r("a", "c")
    a.add_a_a()
    a.add_a_a()
    a.add_a_a()
    a.add_a_a()
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)
    a.ld_ix_imm(SFX_ST_BASE)
    a.add_ix_de()
    a.ld_r_ix("a", F_PC_HI)
    a.ld_r_ix("b", F_TIMER)
    a.or_b()
    a.jr_nz("rpa_use_ix")
    # Else check if BGM is active
    a.ld_a_mem(VAR_BGM_ACTIVE)
    a.or_a()
    a.jr_nz("rpa_use_bgm")
    # Both silent -> mute hardware voice C
    a.call("mute_voice_c")
    a.jr("rpa_next")
    a.label("rpa_use_bgm")
    a.ld_ix_imm(BGM_ST_BASE)
    a.add_ix_de()
    a.label("rpa_use_ix")
    a.call("render_voice_ix")
    a.label("rpa_next")
    a.pop_bc()
    a.inc_c()
    a.ld_r_r("a", "c")
    a.cp_imm(4)
    a.jr_nz("rpa_loop")
    a.ret()

    # ------------------------------------------------------------------
    # Helper: mute_voice_c (C = 0..3 -> writes 0x9F/0xBF/0xDF/0xFF to 0x4001 & 0x4000)
    # ------------------------------------------------------------------
    a.label("mute_voice_c")
    a.ld_r_r("a", "c")
    a.rlca()
    a.rlca()
    a.rlca()
    a.rlca()
    a.rlca()
    a.or_imm(0x9F)
    a.ld_mem_a(0x4001)
    a.ld_mem_a(0x4000)
    a.ret()

    # ------------------------------------------------------------------
    # Helper: render_voice_ix (IX = active BGM or SFX struct, C = hw voice 0..3)
    # ------------------------------------------------------------------
    a.label("render_voice_ix")
    a.bit_ix(0, F_FLAGS)
    a.jp_z("mute_voice_c")

    a.bit_ix(7, F_FLAGS)  # Is Noise voice (Ch 3)?
    a.jp_nz("rv_noise")

    # --- TONE VOICE (Ch 0, 1, or 2) ---
    # Compute MIDI note index = clamp(F_CUR_N, 43, 100) - 43
    a.ld_r_ix("a", F_CUR_N)
    a.cp_imm(43)
    a.jr_nc("rv_nmin_ok")
    a.ld_a_imm(43)
    a.label("rv_nmin_ok")
    a.cp_imm(101)
    a.jr_c("rv_nmax_ok")
    a.ld_a_imm(100)
    a.label("rv_nmax_ok")
    a.sub_imm(43)
    a.add_a_a()  # index * 2
    a.ld_hl_imm(Z80_LUT_NOTES)
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)
    a.add_hl_de()
    a.ld_r_r("d", "(hl)")    # D = lo4
    a.inc_hl()
    a.ld_r_r("e", "(hl)")    # E = hi6

    # Optional subtle vibrato on sustained notes (env vib_depth > 0 and age >= vib_delay)
    a.ld_r_ix("a", F_FLAGS)
    a.and_imm(0x0C)          # skip vibrato during arp or slide
    a.jr_nz("rv_write_pitch")
    a.ld_r_ix("a", F_ENV)
    a.add_a_a()
    a.add_a_a()              # env * 4
    a.ld_hl_imm(Z80_LUT_ENV + 2)  # vib_delay
    a.ld_r_r("b", "a")
    a.add_a_imm((Z80_LUT_ENV + 2) & 0xFF)
    a.ld_r_r("l", "a")
    a.ld_r_r("a", "(hl)")    # vib_delay
    a.or_a()
    a.jr_z("rv_write_pitch")
    a.ld_r_ix("b", F_AGE)
    a.cp_b()                 # vib_delay vs age
    a.jr_nc("rv_write_pitch")
    # Toggle +1 / 0 on lo4 every 4 frames for subtle warm vibrato
    a.ld_r_r("a", "b")
    a.and_imm(4)
    a.jr_z("rv_write_pitch")
    a.ld_r_r("a", "d")
    a.cp_imm(15)
    a.jr_nc("rv_write_pitch")
    a.inc_a()
    a.ld_r_r("d", "a")

    a.label("rv_write_pitch")
    # Write Tone latch + data to 0x4001 (Left port holds Tone 0/1/2 pitch on T6W28!)
    a.ld_r_r("a", "c")
    a.rlca()
    a.rlca()
    a.rlca()
    a.rlca()
    a.rlca()                 # C << 5: 0x00, 0x20, 0x40
    a.or_imm(0x80)
    a.or_imm(0x00)
    a.ld_r_r("b", "a")
    a.ld_r_r("a", "d")
    a.or_b()
    a.ld_mem_a(0x4001)       # Latch byte (lo4)
    a.ld_r_r("a", "e")
    a.ld_mem_a(0x4001)       # Data byte (hi6)

    # Compute envelope attenuation = min(15, F_VOL + min(sus_add, age / dec_spd))
    a.ld_r_ix("a", F_ENV)
    a.add_a_a()
    a.add_a_a()
    a.ld_hl_imm(Z80_LUT_ENV)
    a.add_a_imm(Z80_LUT_ENV & 0xFF)
    a.ld_r_r("l", "a")
    a.ld_r_r("b", "(hl)")    # B = dec_spd
    a.inc_hl()
    a.ld_r_r("d", "(hl)")    # D = sus_add
    a.ld_e_imm(0)            # E = env_add
    a.ld_r_r("a", "b")
    a.or_a()
    a.jr_z("rv_env_done")
    a.ld_r_ix("a", F_AGE)
    a.label("rv_env_div")
    a.cp_b()
    a.jr_c("rv_env_clamp")
    a.sub_b()
    a.inc_e()
    a.jr("rv_env_div")
    a.label("rv_env_clamp")
    a.ld_r_r("a", "e")
    a.cp_d()
    a.jr_c("rv_env_done")
    a.ld_r_r("e", "d")
    a.label("rv_env_done")
    a.ld_r_ix("a", F_VOL)
    a.add_a_e()
    a.cp_imm(15)
    a.jp_c("rv_write_vol")
    a.ld_a_imm(15)
    a.jp("rv_write_vol")

    # --- NOISE VOICE (Ch 3) ---
    a.label("rv_noise")
    a.bit_ix(4, F_FLAGS)     # Swept white noise (OP_NOISE_SLIDE)?
    a.jr_z("rv_noise_static")
    # Swept white noise: write independent noise pitch on 0x4000 (0xC0 + hi6)!
    a.ld_r_ix("a", F_CUR_N)
    a.cp_imm(43)
    a.jr_nc("rvn_min")
    a.ld_a_imm(43)
    a.label("rvn_min")
    a.cp_imm(101)
    a.jr_c("rvn_max")
    a.ld_a_imm(100)
    a.label("rvn_max")
    a.sub_imm(43)
    a.add_a_a()
    a.ld_hl_imm(Z80_LUT_NOTES)
    a.ld_r_r("e", "a")
    a.ld_d_imm(0)
    a.add_hl_de()
    a.ld_r_r("a", "(hl)")    # lo4
    a.or_imm(0xC0)           # Noise own pitch latch on 0x4000!
    a.ld_mem_a(0x4000)
    a.inc_hl()
    a.ld_r_r("a", "(hl)")    # hi6
    a.ld_mem_a(0x4000)
    # Write 0xE7 (white) or 0xE3 (periodic/metallic) tracked to own noise.pitch on retrigger
    a.ld_r_ix("a", F_NOTE2)
    a.or_a()
    a.jr_z("rvn_s_vol")
    a.ld_ix_imm8(F_NOTE2, 0)
    a.cp_imm(2)
    a.jr_z("rvn_s_per")
    a.ld_a_imm(0xE7)
    a.jr("rvn_s_wr")
    a.label("rvn_s_per")
    a.ld_a_imm(0xE3)
    a.label("rvn_s_wr")
    a.ld_mem_a(0x4000)
    a.label("rvn_s_vol")
    # Gentle decay over slide: attn = min(15, F_VOL + (age >> 2))
    a.ld_r_ix("a", F_AGE)
    a.srl_a()
    a.srl_a()
    a.ld_r_r("e", "a")
    a.ld_r_ix("a", F_VOL)
    a.add_a_e()
    a.cp_imm(15)
    a.jr_c("rv_write_vol")
    a.ld_a_imm(15)
    a.jr("rv_write_vol")

    a.label("rv_noise_static")
    # Write noise control 0xE0 | F_NOTE0 on retrigger only (avoids resetting LFSR every frame!)
    a.ld_r_ix("a", F_ARP_STP)
    a.or_a()
    a.jr_z("rvn_vol")
    a.ld_ix_imm8(F_ARP_STP, 0)
    a.ld_r_ix("a", F_NOTE0)
    a.and_imm(0x07)
    a.or_imm(0xE0)
    a.ld_mem_a(0x4000)
    a.label("rvn_vol")
    # Decay: attn = min(15, F_VOL + (age / max(1, F_NOTE1)) * 2)
    a.ld_r_ix("b", F_NOTE1)
    a.ld_r_r("a", "b")
    a.or_a()
    a.jr_nz("rvn_dok")
    a.ld_b_imm(1)
    a.label("rvn_dok")
    a.ld_r_ix("a", F_AGE)
    a.ld_e_imm(0)
    a.label("rvn_div")
    a.cp_b()
    a.jr_c("rvn_done")
    a.sub_b()
    a.inc_e()
    a.inc_e()
    a.jr("rvn_div")
    a.label("rvn_done")
    a.ld_r_ix("a", F_VOL)
    a.add_a_e()
    a.cp_imm(15)
    a.jr_c("rv_write_vol")
    a.ld_a_imm(15)

    # --- WRITE STEREO LEFT (0x4001) & RIGHT (0x4000) ATTENUATION ---
    # A = base attn (0..15), C = voice 0..3
    a.label("rv_write_vol")
    a.ld_r_r("d", "a")       # D = attn
    # Lookup pan offsets (dL, dR) at Z80_LUT_PAN + F_PAN*2
    a.ld_r_ix("a", F_PAN)
    a.cp_imm(5)
    a.jr_c("rv_pan_ok")
    a.xor_a()
    a.label("rv_pan_ok")
    a.add_a_a()
    a.ld_hl_imm(Z80_LUT_PAN)
    a.add_a_imm(Z80_LUT_PAN & 0xFF)
    a.ld_r_r("l", "a")
    # Build register latch prefix in B = 0x90 | (C << 5)
    a.ld_r_r("a", "c")
    a.rlca()
    a.rlca()
    a.rlca()
    a.rlca()
    a.rlca()
    a.or_imm(0x90)
    a.ld_r_r("b", "a")
    # Left attn = min(15, D + (hl)) -> 0x4001
    a.ld_r_r("a", "(hl)")
    a.add_a_imm(0)
    a.ld_r_r("e", "a")
    a.ld_r_r("a", "d")
    a.add_a_e()
    a.cp_imm(15)
    a.jr_c("rv_l_ok")
    a.ld_a_imm(15)
    a.label("rv_l_ok")
    a.ld_ix_r(F_LAST_AL, "a")
    a.or_b()
    a.ld_mem_a(0x4001)       # Left stereo attenuation
    # Right attn = min(15, D + (hl+1)) -> 0x4000
    a.inc_hl()
    a.ld_r_r("e", "(hl)")
    a.ld_r_r("a", "d")
    a.add_a_e()
    a.cp_imm(15)
    a.jr_c("rv_r_ok")
    a.ld_a_imm(15)
    a.label("rv_r_ok")
    a.ld_ix_r(F_LAST_AR, "a")
    a.or_b()
    a.ld_mem_a(0x4000)       # Right stereo attenuation
    a.ret()

    code_end = a.pc()
    assert code_end <= Z80_LUT_NOTES, f"Z80 code (0x{code_end:04X}) overflowed LUT start 0x{Z80_LUT_NOTES:04X}!"

    # ------------------------------------------------------------------
    # 0x0700: Pre-packed T6W28 Note Divider LUT (MIDI 43..100, 58 entries)
    # ------------------------------------------------------------------
    a.org(Z80_LUT_NOTES)
    for midi in range(43, 101):
        hz = 440.0 * (2.0 ** ((midi - 69.0) / 12.0))
        n = max(1, min(1023, int(round(96000.0 / hz))))
        a.db(n & 0x0F, (n >> 4) & 0x3F)

    # ------------------------------------------------------------------
    # 0x0780: Envelope LUT (10 presets x 4 bytes: dec_spd, sus_add, vib_delay, vib_depth)
    # ------------------------------------------------------------------
    a.org(Z80_LUT_ENV)
    env_rows = [
        (0, 0,  0, 0),  # 0: clean
        (6, 2, 10, 1),  # 1: lead_bright
        (5, 2, 12, 1),  # 2: brass
        (3, 5,  0, 0),  # 3: steel_pluck
        (4, 4,  0, 0),  # 4: pluck
        (3, 3,  0, 0),  # 5: arp_sharp
        (8, 3,  0, 0),  # 6: bass
        (4, 4,  0, 0),  # 7: bass_punch
        (0, 0,  0, 0),  # 8: sfx_flat
        (3, 8,  0, 0),  # 9: sfx_decay
    ]
    for row in env_rows:
        a.db(*row)

    # ------------------------------------------------------------------
    # 0x07B0: Stereo Pan Attenuation Offsets (dL, dR)
    # ------------------------------------------------------------------
    a.org(Z80_LUT_PAN)
    for dl, dr in [(0, 0), (0, 2), (2, 0), (0, 15), (15, 0)]:
        a.db(dl, dr)

    raw = a.finalize()
    print(f"Assembled Z80 Stereo T6W28 Driver: code=0x{code_end:04X} ({code_end} B, < 0x0700), total w/ LUTs={len(raw)} B (<= 0x0800)")
    return raw


def export_c(drv_bytes: bytes) -> None:
    import sys as _sys
    _sys.path.insert(0, str(REPO_ROOT / "tools"))
    import provenance

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "z80_stereo_drv.h"
    c_path = GEN_DIR / "z80_stereo_drv.c"
    h_txt = (
        "#ifndef Z80_STEREO_DRV_H\n"
        "#define Z80_STEREO_DRV_H\n\n"
        "#include \"../../src/core/sn_types.h\"\n\n"
        f"#define Z80_STEREO_DRV_LEN {len(drv_bytes)}u\n\n"
        "extern const sn_u8 g_z80_stereo_drv[Z80_STEREO_DRV_LEN];\n\n"
        "#endif /* Z80_STEREO_DRV_H */\n"
    )
    h_path.write_text(h_txt, encoding="utf-8", newline="\n")
    provenance.stamp(h_path, [pathlib.Path(__file__).resolve()], generator="tools/build_z80_drv.py")

    rows = []
    for i in range(0, len(drv_bytes), 16):
        rows.append("    " + ", ".join(f"0x{b:02X}u" for b in drv_bytes[i : i + 16]))
    c_txt = (
        "#include \"z80_stereo_drv.h\"\n\n"
        "const sn_u8 g_z80_stereo_drv[Z80_STEREO_DRV_LEN] = {\n"
        + ",\n".join(rows)
        + "\n};\n"
    )
    c_path.write_text(c_txt, encoding="utf-8", newline="\n")
    provenance.stamp(c_path, [pathlib.Path(__file__).resolve()], generator="tools/build_z80_drv.py")
    print(f"Wrote {h_path} and {c_path}")


def main() -> int:
    drv = build_driver_binary()
    export_c(drv)
    return 0


if __name__ == "__main__":
    sys.exit(main())
