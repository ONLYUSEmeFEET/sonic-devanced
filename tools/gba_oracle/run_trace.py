#!/usr/bin/env python3
"""
run_trace.py - Headless GBA oracle tracer for Sonic Advance (Europe) using the
mGBA libretro core (tools/emulator/mgba/mgba_libretro.dll).

Emits compact binary SNTR v1 traces (.gbatrace) matching trace_format.py,
tests/trace/pc_trace.c, and src/ngpc/sn_trace_runner.c.

Usage:
  python tools/gba_oracle/run_trace.py --script <in.inputs> --out <out.gbatrace>
  python tools/gba_oracle/run_trace.py --corpus tests/corpus --out-dir build/traces/gba
  python tools/gba_oracle/run_trace.py --check-regions
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import pathlib
import struct
import sys
from typing import Dict, List, Optional, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
DEFAULT_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
DEFAULT_US_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (USA) (En,Ja).gba"
DEFAULT_MGBA_DIR = REPO_ROOT / "tools" / "emulator" / "mgba"
DEFAULT_LIBRETRO_DLL = DEFAULT_MGBA_DIR / "mgba_libretro.dll"
SYMBOLS_JSON = SCRIPT_DIR / "symbols_sa1.json"
TRACE_DIFF = REPO_ROOT / "tools" / "trace_diff.py"

sys.path.insert(0, str(SCRIPT_DIR))
import trace_format as tf  # noqa: E402

# Canonical SA1 MOVESTATE bitmask tracked in SNTR v1 traces.
# Source: sa2-main/include/constants/sa1/move_states.h
SNTR_MOVESTATE_MASK = (
    0x00000001  # MOVESTATE_FACING_LEFT
    | 0x00000002  # MOVESTATE_IN_AIR
    | 0x00000004  # MOVESTATE_SPIN_ATTACK
    | 0x00000008  # MOVESTATE_STOOD_ON_OBJ
    | 0x00000020  # MOVESTATE_20 (pushing)
    | 0x00000040  # MOVESTATE_IN_WATER
    | 0x00000080  # MOVESTATE_DEAD
    | 0x00000400  # MOVESTATE_SPINDASH
    | 0x00400000  # MOVESTATE_IA_OVERRIDE
    | 0x08000000  # MOVESTATE_GOAL_REACHED
    | 0x20000000  # MOVESTATE_SOME_ATTACK
    | 0x40000000  # MOVESTATE_IN_SCRIPTED
)

# libretro joypad ID -> canonical SNTR / GBA KEYINPUT bit
# RETRO_DEVICE_ID_JOYPAD: B=0, SEL=2, START=3, UP=4, DOWN=5, LEFT=6, RIGHT=7, A=8, L=10, R=11
# SNTR/GBA KEYINPUT:      A=0, B=1, SEL=2, START=3, RIGHT=4, LEFT=5, UP=6, DOWN=7, R=8, L=9
LR_TO_SNTR_BIT = {
    0: 1,   # B
    2: 2,   # SELECT
    3: 3,   # START
    4: 6,   # UP
    5: 7,   # DOWN
    6: 5,   # LEFT
    7: 4,   # RIGHT
    8: 0,   # A
    10: 9,  # L
    11: 8,  # R
}


class _RetroGameInfo(ctypes.Structure):
    _fields_ = [
        ("path", ctypes.c_char_p),
        ("data", ctypes.c_void_p),
        ("size", ctypes.c_size_t),
        ("meta", ctypes.c_char_p),
    ]


class _RetroMemDesc(ctypes.Structure):
    _fields_ = [
        ("flags", ctypes.c_uint64),
        ("ptr", ctypes.c_void_p),
        ("offset", ctypes.c_size_t),
        ("start", ctypes.c_size_t),
        ("select", ctypes.c_size_t),
        ("disconnect", ctypes.c_size_t),
        ("len", ctypes.c_size_t),
        ("addrspace", ctypes.c_char_p),
    ]


class _RetroMemMap(ctypes.Structure):
    _fields_ = [
        ("descriptors", ctypes.POINTER(_RetroMemDesc)),
        ("num_descriptors", ctypes.c_uint),
    ]


class ScriptMeta:
    def __init__(self, path: pathlib.Path) -> None:
        self.path = path
        self.segs, self.act_id = tf.parse_inputs_file(path)
        self.frames = 300
        self.char_id = 0
        self.has_warp_x = False
        self.has_warp_y = False
        self.warp_x = 0
        self.warp_y = 0
        self.init_rings = 0
        for raw_line in path.read_text(encoding="utf-8").splitlines():
            s = raw_line.strip()
            if not s.startswith("#"):
                continue
            if "frames=" in s:
                self.frames = int(s.split("frames=", 1)[1].strip().split()[0])
            if "char=" in s:
                self.char_id = int(s.split("char=", 1)[1].strip().split()[0])
            if "warp_x=" in s:
                self.has_warp_x = True
                self.warp_x = int(s.split("warp_x=", 1)[1].strip().split()[0])
            if "warp_y=" in s:
                self.has_warp_y = True
                self.warp_y = int(s.split("warp_y=", 1)[1].strip().split()[0])
            if "rings=" in s:
                self.init_rings = int(s.split("rings=", 1)[1].strip().split()[0])


class MgbaOracle:
    def __init__(self, dll_path: pathlib.Path, rom_path: pathlib.Path, syms: dict) -> None:
        self.dll_path = dll_path.resolve()
        self.rom_path = rom_path.resolve()
        self.syms = syms
        self.S = syms["symbols"]
        self.mem: Dict[int, Tuple[int, int]] = {}
        self.cur_mask = 0
        self._rom_buf = None
        self._playable_state = None
        self._state_size = 0

        self.core = ctypes.CDLL(str(self.dll_path))
        self.core.retro_serialize_size.restype = ctypes.c_size_t
        self.core.retro_serialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        self.core.retro_serialize.restype = ctypes.c_bool
        self.core.retro_unserialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        self.core.retro_unserialize.restype = ctypes.c_bool

        @ctypes.CFUNCTYPE(ctypes.c_bool, ctypes.c_uint, ctypes.c_void_p)
        def env_cb(cmd: int, data: ctypes.c_void_p) -> bool:
            if cmd == 3:  # RETRO_ENVIRONMENT_GET_CAN_DUPE
                if data:
                    ctypes.cast(data, ctypes.POINTER(ctypes.c_bool))[0] = True
                return True
            if cmd == 10:  # RETRO_ENVIRONMENT_SET_PIXEL_FORMAT
                return True
            if cmd in (36, 36 | 0x10000):  # SET_MEMORY_MAPS
                mm = ctypes.cast(data, ctypes.POINTER(_RetroMemMap))[0]
                for i in range(mm.num_descriptors):
                    d = mm.descriptors[i]
                    if d.ptr:
                        self.mem[int(d.start)] = (int(d.ptr) + int(d.offset), int(d.len))
                return True
            return False

        @ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_size_t)
        def vid_cb(d, w, h, p) -> None:
            pass

        @ctypes.CFUNCTYPE(None, ctypes.c_int16, ctypes.c_int16)
        def aud_cb(l, r) -> None:
            pass

        @ctypes.CFUNCTYPE(ctypes.c_size_t, ctypes.POINTER(ctypes.c_int16), ctypes.c_size_t)
        def aud_batch_cb(d, f) -> int:
            return int(f)

        @ctypes.CFUNCTYPE(None)
        def poll_cb() -> None:
            pass

        @ctypes.CFUNCTYPE(ctypes.c_int16, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)
        def input_cb(port: int, device: int, index: int, id_: int) -> int:
            if port == 0 and device == 1 and id_ in LR_TO_SNTR_BIT:
                return 1 if (self.cur_mask & (1 << LR_TO_SNTR_BIT[id_])) else 0
            return 0

        # Keep callback references alive
        self._cbs = (env_cb, vid_cb, aud_cb, aud_batch_cb, poll_cb, input_cb)
        self.core.retro_set_environment(env_cb)
        self.core.retro_set_video_refresh(vid_cb)
        self.core.retro_set_audio_sample(aud_cb)
        self.core.retro_set_audio_sample_batch(aud_batch_cb)
        self.core.retro_set_input_poll(poll_cb)
        self.core.retro_set_input_state(input_cb)
        self.core.retro_init()

        rb = self.rom_path.read_bytes()
        self.rom_bytes = rb
        self._rom_buf = ctypes.create_string_buffer(rb, len(rb))
        info = _RetroGameInfo(
            str(self.rom_path).encode("utf-8"),
            ctypes.cast(self._rom_buf, ctypes.c_void_p),
            len(rb),
            None,
        )
        if not self.core.retro_load_game(ctypes.byref(info)):
            raise RuntimeError(f"mgba_libretro failed to load ROM: {self.rom_path}")

        self._state_size = int(self.core.retro_serialize_size())
        self._boot_to_playable()

    def close(self) -> None:
        self.core.retro_unload_game()
        self.core.retro_deinit()

    def _ptr(self, addr: int, n: int) -> int:
        for base in (0x03000000, 0x02000000, 0x08000000):
            if base in self.mem:
                ptr, ln = self.mem[base]
                if base <= addr and addr + n <= base + ln:
                    return ptr + (addr - base)
        raise KeyError(f"Address not mapped: 0x{addr:08X}")

    def ru8(self, a: int) -> int:
        return ctypes.string_at(self._ptr(a, 1), 1)[0]

    def rs8(self, a: int) -> int:
        return struct.unpack("<b", ctypes.string_at(self._ptr(a, 1), 1))[0]

    def ru16(self, a: int) -> int:
        return struct.unpack("<H", ctypes.string_at(self._ptr(a, 2), 2))[0]

    def rs16(self, a: int) -> int:
        return struct.unpack("<h", ctypes.string_at(self._ptr(a, 2), 2))[0]

    def ru32(self, a: int) -> int:
        return struct.unpack("<I", ctypes.string_at(self._ptr(a, 4), 4))[0]

    def rs32(self, a: int) -> int:
        return struct.unpack("<i", ctypes.string_at(self._ptr(a, 4), 4))[0]

    def wu8(self, a: int, v: int) -> None:
        ctypes.memmove(self._ptr(a, 1), bytes([v & 0xFF]), 1)

    def wu16(self, a: int, v: int) -> None:
        ctypes.memmove(self._ptr(a, 2), struct.pack("<H", v & 0xFFFF), 2)

    def ws16(self, a: int, v: int) -> None:
        ctypes.memmove(self._ptr(a, 2), struct.pack("<h", int(v)), 2)

    def ws32(self, a: int, v: int) -> None:
        ctypes.memmove(self._ptr(a, 4), struct.pack("<i", int(v)), 4)

    def _boot_to_playable(self) -> None:
        p = self.S["gPlayer"]["address_int"]
        sf_addr = self.S["gStageFlags"]["address_int"]
        ct_addr = self.S["gCourseTime"]["address_int"]
        for f in range(1600):
            m = 0
            if f < 1180 and (f % 30) in (0, 1, 2, 3):
                m = tf.BTN_START if ((f // 30) % 2 == 0) else tf.BTN_A
            self.cur_mask = m
            self.core.retro_run()
            if f >= 1300 and (self.ru32(sf_addr) & 0xFFFF) == 0 and self.ru32(ct_addr) > 0 and (self.ru32(p + 0x10) & 0x200000) == 0:
                sb = ctypes.create_string_buffer(self._state_size)
                if not self.core.retro_serialize(sb, self._state_size):
                    raise RuntimeError("retro_serialize failed during boot")
                self._playable_state = sb
                return
        raise RuntimeError("Timed out booting SA1 ROM to playable Z1A1")

    def _enter_act(self, act_id: int, char_id: int = 0) -> None:
        if not self.core.retro_unserialize(self._playable_state, self._state_size):
            raise RuntimeError("retro_unserialize failed")
        if act_id == 0 and char_id == 0:
            # Already cleanly standing at spawn on Z1A1 as Sonic with MOVESTATE_IGNORE_INPUT cleared
            pass
        sp_entries = self.S["gSpawnPositions"]["entries"]
        if act_id >= len(sp_entries):
            raise ValueError(f"act_id {act_id} out of range")
        sp_x, sp_y = sp_entries[act_id]
        p = self.S["gPlayer"]["address_int"]
        ct_addr = self.S["gCourseTime"]["address_int"]
        # gSelectedCharacter = 0x03005084, gPlayer.character = gPlayer + 0x59 (verified live in SA1 EU)
        self.wu8(0x03005084, char_id & 0xFF)
        self.wu8(p + 0x59, char_id & 0xFF)
        self.wu8(self.S["gCurrentLevel"]["address_int"], act_id)
        self.wu8(self.S["gNumLives"]["address_int"], 5)
        self.ws16(p + 0x48, sp_x)
        self.ws16(p + 0x4A, sp_y)
        self.ws32(p + 0x4C, 0)
        self.wu8(p + 0x10, 0x80)  # MOVESTATE_DEAD
        self.ws32(p + 0x04, 5000 << 8)
        saw_reload = False
        for _ in range(420):
            self.cur_mask = 0
            self.core.retro_run()
            ct = self.ru32(ct_addr)
            mv = self.ru32(p + 0x10)
            if (mv & 0x200000) != 0:
                saw_reload = True
            if saw_reload and ct > 0 and (mv & 0x200000) == 0:
                return
        raise RuntimeError(f"Timed out reloading act={act_id} via CreateGameStage")

    def _sample_scatter_rings(self) -> Tuple[int, List[tf.ObjSlot]]:
        rst_ptr = self.ru32(self.S["gRingsScatterTask"]["address_int"])
        if rst_ptr == 0:
            return 0, []
        # In SA1 Task struct (0x14 bytes): offset 0x0C is Task.unkC (u16) / offset 0x10 is Task.data (u16 IWRAM offset).
        # Verify by reading struct Task field offsets from symbols_sa1.json.
        t_fields = self.syms["structs"]["Task"]["fields"]
        data_off = t_fields["data"]["offset"] if "data" in t_fields else 0x06
        flags_off = t_fields["flags"]["offset"] if "flags" in t_fields else 0x12
        t_data_field = self.ru16(rst_ptr + data_off)
        t_flags = self.ru16(rst_ptr + flags_off)
        if t_data_field == 0:
            return 0, []
        if t_flags & 0x0010:
            data_addr = 0x02000000 + t_data_field
        else:
            data_addr = 0x03000000 + t_data_field
        try:
            _ = self._ptr(data_addr + 0x30, 48 * 16)
        except KeyError:
            return 0, []
        slots: List[tf.ObjSlot] = []
        active = 0
        for i in range(48):
            ra = data_addr + 0x30 + i * 16
            timer = self.ru16(ra + 0x0C)
            if 0 < timer <= 256:
                active += 1
                if len(slots) < tf.SNTR_MAX_OBJ_SLOTS:
                    rx = self.rs32(ra + 0x00) >> 8
                    ry = self.rs32(ra + 0x04) >> 8
                    slots.append(tf.ObjSlot(kind=0x0200, x=rx, y=ry, flags=timer))
        return active, slots

    def _iter_active_tasks(self) -> List[Tuple[int, int, int, int]]:
        """Return list of (data_addr, main_ptr, dtor_ptr, priority) for active GBA Tasks."""
        gtasks_addr = self.S["gTasks"]["address_int"]
        out: List[Tuple[int, int, int, int]] = []
        for i in range(128):
            ta = gtasks_addr + i * 20
            main_ptr = self.ru32(ta + 0x08)
            flags = self.ru16(ta + 0x12)
            if main_ptr == 0 or (flags & 0x0003) != 0:
                continue
            dtor_ptr = self.ru32(ta + 0x0C)
            data_off = self.ru16(ta + 0x06)
            prio = self.ru16(ta + 0x10)
            base = 0x02000000 if (flags & 0x0010) else 0x03000000
            data_addr = (base + data_off) if data_off != 0 else 0
            out.append((data_addr, main_ptr, dtor_ptr, prio))
        return out

    def _sample_boss(self, act_id: int, cam_x: int, cam_y: int, boss_index: int) -> Tuple[int, int, int, int]:
        """Sample live (boss_hp, boss_state, boss_x, boss_y) from GBA SA1 Europe gTasks RAM."""
        tasks = self._iter_active_tasks()

        if act_id == 1:  # Boss 1: Egg Hammer Tank II (NGHZ Act 2)
            b1_tank_states = {
                0x08027869: 5,  # Wait121 (Task_EggHammerTankMain)
                0x0802611D: 6,  # Phase 1 combat
                0x080264C9: 7,  # Phase 2 catapult
                0x08026C45: 8,  # Defeat bounce
                0x08026ED1: 9,  # Defeat explode -> capsule
            }
            b1_intro_states = {
                0x08025BE1: 1,  # Intro wait
                0x08025CC5: 2,  # Intro shock
                0x08025D81: 3,  # Intro turnaround
                0x08025E6D: 4,  # Intro flee
            }
            intro_hit = None
            for da, main_ptr, dtor_ptr, _ in tasks:
                if dtor_ptr != 0x080278C9 or da == 0:
                    continue
                if main_ptr in b1_tank_states:
                    st = b1_tank_states[main_ptr]
                    hp = max(0, 8 - self.rs8(da + 0x9A))
                    if main_ptr == 0x08027869:
                        bx = 10968 + (self.rs32(da + 0x8C) >> 8)
                        by = 752
                    else:
                        bx = self.rs16(da + 0x22) + cam_x
                        by = self.rs16(da + 0x24) + cam_y
                    return hp, st, bx, by
                if main_ptr in b1_intro_states:
                    st = b1_intro_states[main_ptr]
                    bx = 10544 + (self.rs32(da + 0x8C) >> 8)
                    by = 648
                    intro_hit = (8, st, bx, by)
            if intro_hit is not None:
                return intro_hit
            return 0, 0, 0, 0

        if act_id == 3:  # Boss 2: Egg Press (SBZ Act 2)
            b2_states = {
                0x0802DB4D: 1,   # Wait121
                0x0802DC3D: 2,   # Intro drop + land
                0x0802DDCD: 3,   # Intro stand + laugh
                0x0802DEFD: 4,   # Coil
                0x0802E131: 5,   # Normal hop
                0x0802E291: 6,   # Normal land
                0x0802E3DD: 7,   # Rest
                0x0802E501: 8,   # High jump + slam
                0x0802E715: 9,   # High jump recovery
                0x0802EA8D: 10,  # Defeat bounce
                0x0802ECFD: 11,  # Defeat explode -> capsule
            }
            for da, main_ptr, dtor_ptr, _ in tasks:
                if dtor_ptr == 0x0802EF09 and da != 0 and main_ptr in b2_states:
                    hp = max(0, 8 - self.rs8(da + 0xAE))
                    bx = 9008 + (self.rs32(da + 0x94) >> 8)
                    by = 1440 if main_ptr == 0x0802DB4D else (1440 + (self.rs32(da + 0x98) >> 8))
                    return hp, b2_states[main_ptr], bx, by
            return 0, 0, 0, 0

        if act_id == 5:  # Boss 3: Egg Ball (CPZ Act 2)
            b3_states = {
                0x0802F4A9: 1,  # Wait121
                0x0802F56D: 2,  # Intro rise + wait
                0x0802F645: 3,  # Intro laugh + ascend
                0x0802F805: 4,  # Inter-volley wait
                0x0802F9F9: 5,  # Active volley
                0x0802FC15: 6,  # Defeat bounce
                0x0802FE89: 7,  # Defeat explode -> capsule
            }
            for da, main_ptr, dtor_ptr, _ in tasks:
                if dtor_ptr == 0x08030725 and da != 0 and main_ptr in b3_states:
                    hp = max(0, 8 - self.rs8(da + 0x8A))
                    bx = 7664 + (self.rs32(da + 0x70) >> 8)
                    by = 2256 if main_ptr == 0x0802F4A9 else (2256 + (self.rs32(da + 0x74) >> 8))
                    return hp, b3_states[main_ptr], bx, by
            return 0, 0, 0, 0

        if act_id == 7:  # Boss 4: Egg Spider (IMZ Act 2)
            for da, main_ptr, dtor_ptr, _ in tasks:
                if dtor_ptr != 0x08031CB5 or da == 0:
                    continue
                sub = self.ru8(da + 0x8C)
                if main_ptr == 0x08030CA5:
                    st = 1 + min(sub, 4)        # 1..5 Intro
                elif main_ptr == 0x08030EE5:
                    st = 6 + min(sub, 3)        # 6..9 Battle (wait/walk/pre-shake/shake)
                elif main_ptr == 0x08031481:
                    st = 10                     # Defeat fall
                elif main_ptr == 0x0803170D:
                    st = 11                     # Defeat explode
                else:
                    continue
                hp = max(0, 8 - self.rs8(da + 0x86))
                bx = 8816 + (self.rs32(da + 0x6C) >> 8)
                by = 1616 + (self.rs32(da + 0x70) >> 8)
                return hp, st, bx, by
            return 0, 0, 0, 0

        if act_id == 9:  # Boss 5: Mecha Knuckles (AIZ Act 2)
            for da, main_ptr, dtor_ptr, _ in tasks:
                if (main_ptr == 0x0804E595 or dtor_ptr == 0x0804FDB9) and da != 0:
                    hp = max(0, self.rs8(da + 0x95))
                    st = (self.ru8(da + 0x9A) + 1) & 0xFF
                    bx = self.rs32(da + 0x8C) + (self.rs32(da + 0x74) >> 8)
                    by = self.rs32(da + 0x90) + (self.rs32(da + 0x78) >> 8)
                    return hp, st, bx, by
            return 0, 0, 0, 0

        if act_id == 10:  # ERZ (Z6 Act 1): gBossIndex stage progression
            return 0, boss_index, 0, 0

        if act_id == 11:  # Boss 6: Egg Snake (CAZ Act 2)
            b6_macros = {
                0x080321C1: 1,  # Init
                0x08032371: 2,  # Combat
                0x08032AF9: 3,  # DefeatFall
                0x08032D45: 4,  # DefeatWait
                0x08032F59: 5,  # Outro
            }
            for da, main_ptr, dtor_ptr, _ in tasks:
                if dtor_ptr == 0x08034209 and da != 0 and main_ptr in b6_macros:
                    macro = b6_macros[main_ptr]
                    sub = self.ru8(da + 0xA9) & 0x0F
                    hp = max(0, 8 - self.rs8(da + 0x9A))
                    bx = self.rs16(da + 0x22) + cam_x
                    by = self.rs16(da + 0x24) + cam_y
                    return hp, ((macro << 4) | sub), bx, by
            return 0, 0, 0, 0

        if act_id == 12:  # X-Zone (Z7 Act 1): Boss X1 / X2 / X3
            x1_phases = {0x08034645: 0, 0x08034719: 1, 0x0803491D: 2, 0x08034CA1: 3}
            x2_phases = {0x08035D19: 0, 0x08035DD5: 1, 0x08035F71: 2, 0x0803623D: 3}
            x3_phases = {0x080373FD: 0, 0x0803753D: 1, 0x0803775D: 2, 0x08038155: 3}
            for da, main_ptr, dtor_ptr, _ in tasks:
                if da == 0:
                    continue
                if dtor_ptr == 0x080357FD and main_ptr in x1_phases:
                    ph = x1_phases[main_ptr]
                    sub = self.ru8(da + 0x8D) & 0x0F
                    hp = max(0, 4 - self.rs8(da + 0x86))
                    bx = self.rs16(da + 0x7C) + (self.rs32(da + 0x6C) >> 8)
                    by = self.rs16(da + 0x7E) + (self.rs32(da + 0x70) >> 8)
                    return hp, (0x40 | (ph << 4) | sub), bx, by
                if dtor_ptr == 0x08036CC5 and main_ptr in x2_phases:
                    ph = x2_phases[main_ptr]
                    sub = self.ru8(da + 0x8D) & 0x0F
                    hp = max(0, 4 - self.rs8(da + 0x86))
                    bx = self.rs16(da + 0x7C) + (self.rs32(da + 0x6C) >> 8)
                    by = self.rs16(da + 0x7E) + (self.rs32(da + 0x70) >> 8)
                    return hp, (0x80 | (ph << 4) | sub), bx, by
                if dtor_ptr == 0x0803A531 and main_ptr in x3_phases:
                    ph = x3_phases[main_ptr]
                    sub = self.ru8(da + 0x99)
                    hp = max(0, 8 - self.rs8(da + 0x94))
                    bx = self.rs16(da + 0x88) + (self.rs32(da + 0x74) >> 8)
                    by = self.rs16(da + 0x8A) + (self.rs32(da + 0x78) >> 8)
                    if ph == 2:
                        enc = 0xD0 + ((sub >> 4) * 6) + (sub & 0x07)
                    elif ph == 3:
                        enc = 0xC8 + (sub & 0x03)
                    else:
                        enc = 0xC0 + (ph << 2) + (sub & 0x03)
                    return hp, (enc & 0xFF), bx, by
            return 0, boss_index, 0, 0

        if act_id == 13:  # Moon Zone (Z7 Act 2): Extra Boss Super Egg Robo
            for da, main_ptr, dtor_ptr, _ in tasks:
                if main_ptr == 0x0804FE55 and da != 0:
                    hp = max(0, self.rs8(da + 0x68))
                    st = self.ru8(da + 0x6E)
                    bx = self.rs32(da + 0x60) + (self.rs32(da + 0x44) >> 8)
                    by = self.rs32(da + 0x64) + (self.rs32(da + 0x48) >> 8)
                    return hp, st, bx, by
            return 0, 0, 0, 0

        return 0, boss_index, 0, 0

    def capture_script(self, meta: ScriptMeta, frames_override: Optional[int], act_override: Optional[int], out_path: pathlib.Path) -> None:
        act_id = act_override if act_override is not None else meta.act_id
        num_frames = frames_override if frames_override is not None else meta.frames
        self._enter_act(act_id, meta.char_id)

        p = self.S["gPlayer"]["address_int"]
        cam = self.S["gCamera"]["address_int"]
        rc_addr = self.S["gRingCount"]["address_int"]
        ct_addr = self.S["gCourseTime"]["address_int"]
        bi_addr = self.S["gBossIndex"]["address_int"]

        if meta.has_warp_x:
            self.ws32(p + 0x00, meta.warp_x << 8)
        if meta.has_warp_y:
            self.ws32(p + 0x04, meta.warp_y << 8)
        if meta.has_warp_x or meta.has_warp_y:
            px = self.rs32(p + 0x00) >> 8
            py = self.rs32(p + 0x04) >> 8
            self.ws16(p + 0x08, 0)
            self.ws16(p + 0x0A, 0)
            self.ws16(p + 0x0C, 0)
            cx = max(0, px - 120)
            cy = max(0, py - 80 + (14 - 4))
            self.ws16(cam + 0x00, cx)
            self.ws16(cam + 0x02, cy)
            self.ws16(cam + 0x08, cx)
            self.ws16(cam + 0x0A, cy)
        if meta.init_rings > 0:
            self.wu16(rc_addr, meta.init_rings)

        # Reset gStageTime, gPseudoRandom, and gFrameCount so periodic interactables
        # and boss RNG (Boss 3-6, X1-X3, Extra) do not drift with _enter_act() reload frames.
        self.ws32(self.S["gStageTime"]["address_int"], 0)
        self.ws32(0x03004C58, 0)  # gPseudoRandom (verified from SA1 EU ROM pool 0x08031A90)
        self.ws32(0x03001B24, 0)  # gFrameCount (verified from SA1 EU ROM pool 0x0802F21C)
        ct0 = self.ru32(ct_addr)
        trace_frames: List[tf.TraceFrame] = []
        for f in range(num_frames):
            mask = tf.mask_for_frame(meta.segs, f)
            self.cur_mask = mask
            self.core.retro_run()

            px = self.rs32(p + 0x00)
            py = self.rs32(p + 0x04)
            vx = self.rs16(p + 0x08)
            vy = self.rs16(p + 0x0A)
            gs = self.rs16(p + 0x0C)
            mv = self.ru32(p + 0x10) & SNTR_MOVESTATE_MASK
            rot = self.ru8(p + 0x14)
            lay = self.ru8(p + 0x27)

            cx = self.rs16(cam + 0x00)
            cy = self.rs16(cam + 0x02)
            rings = self.ru16(rc_addr)
            ct = self.ru32(ct_addr)
            timer = max(0, ct - ct0)
            boss_index = self.ru8(bi_addr)
            boss_hp, boss_state, boss_x, boss_y = self._sample_boss(act_id, cx, cy, boss_index)

            # Note: active scatter ring count/slots; enemy slot ID mapping added as corpus expands.
            active_sc, sc_slots = self._sample_scatter_rings()
            slots = sc_slots + [tf.ObjSlot() for _ in range(tf.SNTR_MAX_OBJ_SLOTS - len(sc_slots))]

            fr = tf.TraceFrame(
                frame=f,
                input_mask=mask,
                player_x=px,
                player_y=py,
                player_vx=vx,
                player_vy=vy,
                ground_speed=gs,
                layer=lay,
                rotation=rot,
                move_state=mv,
                cam_x=cx,
                cam_y=cy,
                rings=rings,
                timer=timer,
                active_obj_count=active_sc,
                boss_hp=boss_hp,
                boss_state=boss_state,
                boss_x=boss_x,
                boss_y=boss_y,
                obj_slots=slots,
            )
            trace_frames.append(fr)

        tf.write_trace(out_path, tf.SOURCE_GBA, act_id, trace_frames)
        print(f"[PASS] Wrote {out_path} ({out_path.stat().st_size} bytes, {num_frames} frames, act={act_id})")


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def check_regions(dll_path: pathlib.Path, syms: dict) -> int:
    print("[check-regions] Checking SA1 Europe vs USA ROM metadata:")
    for label, p in (("Europe", DEFAULT_EU_ROM), ("USA", DEFAULT_US_ROM)):
        if not p.is_file():
            print(f"  {label}: MISSING ({p})")
            return 2
        raw = p.read_bytes()
        title = raw[0xA0:0xAC].decode("ascii", errors="replace").rstrip("\x00")
        code = raw[0xAC:0xB0].decode("ascii", errors="replace")
        maker = raw[0xB0:0xB2].decode("ascii", errors="replace")
        ver = raw[0xBC]
        print(f"  {label}: title={title!r} code={code} maker={maker} rev={ver} size={len(raw)} sha256={sha256_file(p)}")

    eu_dir = REPO_ROOT / "build" / "traces" / "gba_eu"
    us_dir = REPO_ROOT / "build" / "traces" / "gba_us"
    eu_dir.mkdir(parents=True, exist_ok=True)
    us_dir.mkdir(parents=True, exist_ok=True)
    sample = REPO_ROOT / "tests" / "corpus" / "z1_a1.inputs"
    meta = ScriptMeta(sample)
    for rom, out_dir in ((DEFAULT_EU_ROM, eu_dir), (DEFAULT_US_ROM, us_dir)):
        oracle = MgbaOracle(dll_path, rom, syms)
        try:
            oracle.capture_script(meta, 300, 0, out_dir / "z1_a1.gbatrace")
        finally:
            oracle.close()
    res = subprocess_diff(eu_dir, us_dir)
    return res


def subprocess_diff(dir_a: pathlib.Path, dir_b: pathlib.Path) -> int:
    import subprocess
    res = subprocess.run([sys.executable, str(TRACE_DIFF), "--corpus-a", str(dir_a), "--corpus-b", str(dir_b)])
    return res.returncode


def main() -> int:
    ap = argparse.ArgumentParser(description="Capture Sonic Advance GBA oracle traces via headless mGBA libretro.")
    ap.add_argument("--rom", default=str(DEFAULT_EU_ROM), help="Path to SA1 GBA ROM")
    ap.add_argument("--script", default=None, help="Path to .inputs script")
    ap.add_argument("--frames", type=int, default=None, help="Optional frame count override")
    ap.add_argument("--out", default=None, help="Output .gbatrace path")
    ap.add_argument("--corpus", default=None, help="Directory of *.inputs scripts")
    ap.add_argument("--out-dir", default=str(REPO_ROOT / "build" / "traces" / "gba"), help="Output directory for --corpus")
    ap.add_argument("--act-id", type=int, default=None, help="Optional act_id override")
    ap.add_argument("--dll", default=str(DEFAULT_LIBRETRO_DLL), help="Path to mgba_libretro.dll")
    ap.add_argument("--check-regions", action="store_true", help="Compare Europe vs USA ROM metadata and traces")
    args = ap.parse_args()

    if not SYMBOLS_JSON.is_file():
        print(f"[FAIL] Missing {SYMBOLS_JSON}; run python tools/gba_oracle/gen_symbols.py", file=sys.stderr)
        return 1
    syms = json.loads(SYMBOLS_JSON.read_text(encoding="utf-8"))
    for req in ("gPlayer", "gCamera", "gRingCount", "gCourseTime", "gCurrentLevel", "gSpawnPositions"):
        if req not in syms.get("symbols", {}):
            print(f"[FAIL] {SYMBOLS_JSON} missing {req}", file=sys.stderr)
            return 1

    dll_path = pathlib.Path(args.dll)
    if not dll_path.is_file():
        print(
            f"[BLOCKED] Missing mGBA libretro core at {dll_path}.\n"
            "  Run: powershell -NoProfile -ExecutionPolicy Bypass -File tools/setup_toolchain.ps1 -InstallMgbaLibretro",
            file=sys.stderr,
        )
        return 2

    if args.check_regions:
        return check_regions(dll_path, syms)

    rom_path = pathlib.Path(args.rom)
    if not rom_path.is_file():
        print(f"[FAIL] ROM not found: {rom_path}", file=sys.stderr)
        return 1

    oracle = MgbaOracle(dll_path, rom_path, syms)
    try:
        if args.corpus:
            cdir = pathlib.Path(args.corpus)
            scripts = sorted(cdir.glob("*.inputs"))
            if not scripts:
                print(f"[FAIL] No .inputs files found in {cdir}", file=sys.stderr)
                return 1
            out_dir = pathlib.Path(args.out_dir)
            for sp in scripts:
                meta = ScriptMeta(sp)
                out_p = out_dir / (sp.stem + ".gbatrace")
                oracle.capture_script(meta, args.frames, args.act_id, out_p)
            return 0

        if not args.script or not args.out:
            ap.error("Specify either --check-regions, --corpus DIR, or both --script and --out.")
        meta = ScriptMeta(pathlib.Path(args.script))
        oracle.capture_script(meta, args.frames, args.act_id, pathlib.Path(args.out))
        return 0
    finally:
        oracle.close()


if __name__ == "__main__":
    sys.exit(main())
