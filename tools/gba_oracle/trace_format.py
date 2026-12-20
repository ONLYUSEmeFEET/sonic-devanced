#!/usr/bin/env python3
"""
trace_format.py - Shared compact binary trace schema ("SNTR" v1) for
GBA oracle traces (.gbatrace), PC core traces (.pctrace), and NGPC device
traces (.devtrace).

All multi-byte fields are little-endian and packed explicitly.
The 64-bit FNV-1a state_hash is computed over bytes [0, HASH_OFFSET) of each
frame record (every canonical field except state_hash itself).
"""

from __future__ import annotations

import pathlib
import struct
from dataclasses import dataclass, field
from typing import List, Tuple

SNTR_MAGIC = b"SNTR"
SNTR_VERSION = 1
SNTR_MAX_OBJ_SLOTS = 8

SOURCE_GBA = b"GBA\x00"
SOURCE_PC = b"PC\x00\x00"
SOURCE_DEV = b"DEV\x00"

# Canonical input bitmask matching src/host/oracle.h and pc_trace.c
BTN_A = 1 << 0
BTN_B = 1 << 1
BTN_SELECT = 1 << 2
BTN_START = 1 << 3
BTN_RIGHT = 1 << 4
BTN_LEFT = 1 << 5
BTN_UP = 1 << 6
BTN_DOWN = 1 << 7
BTN_R = 1 << 8
BTN_L = 1 << 9

BTN_NAME_TO_BIT = {
    "A": BTN_A,
    "B": BTN_B,
    "SELECT": BTN_SELECT,
    "SEL": BTN_SELECT,
    "START": BTN_START,
    "RIGHT": BTN_RIGHT,
    "LEFT": BTN_LEFT,
    "UP": BTN_UP,
    "DOWN": BTN_DOWN,
    "R": BTN_R,
    "L": BTN_L,
}

# Header: 24 bytes
# magic(4s), version(H), source_tag(4s), act_id(H), frame_count(I),
# max_obj_slots(H), record_size(H), reserved(I)
HEADER_STRUCT = struct.Struct("<4sH4sHIHHI")

# Object slot: 8 bytes: kind(H), x(h), y(h), flags(H)
OBJ_SLOT_STRUCT = struct.Struct("<HhhH")

# Frame body before obj_slots: 46 bytes
# frame(I), input_mask(I), player_x(i), player_y(i),
# player_vx(h), player_vy(h), ground_speed(h), layer(B), rotation(B),
# move_state(I), cam_x(h), cam_y(h), rings(H), timer(I),
# active_obj_count(H), boss_hp(B), boss_state(B), boss_x(h), boss_y(h)
FRAME_HEAD_STRUCT = struct.Struct("<IIiihhhBBIhhHIHBBhh")

# Trailing pad(H) + state_hash(Q) = 10 bytes
FRAME_PAD_STRUCT = struct.Struct("<H")
FRAME_HASH_STRUCT = struct.Struct("<Q")

HASH_OFFSET = FRAME_HEAD_STRUCT.size + SNTR_MAX_OBJ_SLOTS * OBJ_SLOT_STRUCT.size + FRAME_PAD_STRUCT.size
RECORD_SIZE = HASH_OFFSET + FRAME_HASH_STRUCT.size

assert HEADER_STRUCT.size == 24
assert OBJ_SLOT_STRUCT.size == 8
assert HASH_OFFSET == 112
assert RECORD_SIZE == 120

FNV1A_OFFSET_BASIS = 14695981039346656037
FNV1A_PRIME = 1099511628211
MASK_U64 = 0xFFFFFFFFFFFFFFFF


def fnv1a_64(data: bytes) -> int:
    h = FNV1A_OFFSET_BASIS
    for b in data:
        h ^= b
        h = (h * FNV1A_PRIME) & MASK_U64
    return h


@dataclass
class ObjSlot:
    kind: int = 0
    x: int = 0
    y: int = 0
    flags: int = 0


@dataclass
class TraceFrame:
    frame: int = 0
    input_mask: int = 0
    player_x: int = 0
    player_y: int = 0
    player_vx: int = 0
    player_vy: int = 0
    ground_speed: int = 0
    layer: int = 0
    rotation: int = 0
    move_state: int = 0
    cam_x: int = 0
    cam_y: int = 0
    rings: int = 0
    timer: int = 0
    active_obj_count: int = 0
    boss_hp: int = 0
    boss_state: int = 0
    boss_x: int = 0
    boss_y: int = 0
    obj_slots: List[ObjSlot] = field(default_factory=lambda: [ObjSlot() for _ in range(SNTR_MAX_OBJ_SLOTS)])
    state_hash: int = 0

    def pack_body(self) -> bytes:
        head = FRAME_HEAD_STRUCT.pack(
            self.frame & 0xFFFFFFFF,
            self.input_mask & 0xFFFFFFFF,
            int(self.player_x),
            int(self.player_y),
            max(-32768, min(32767, int(self.player_vx))),
            max(-32768, min(32767, int(self.player_vy))),
            max(-32768, min(32767, int(self.ground_speed))),
            int(self.layer) & 0xFF,
            int(self.rotation) & 0xFF,
            self.move_state & 0xFFFFFFFF,
            max(-32768, min(32767, int(self.cam_x))),
            max(-32768, min(32767, int(self.cam_y))),
            int(self.rings) & 0xFFFF,
            int(self.timer) & 0xFFFFFFFF,
            int(self.active_obj_count) & 0xFFFF,
            int(self.boss_hp) & 0xFF,
            int(self.boss_state) & 0xFF,
            max(-32768, min(32767, int(self.boss_x))),
            max(-32768, min(32767, int(self.boss_y))),
        )
        slots_bytes = bytearray()
        for i in range(SNTR_MAX_OBJ_SLOTS):
            s = self.obj_slots[i] if i < len(self.obj_slots) else ObjSlot()
            slots_bytes += OBJ_SLOT_STRUCT.pack(
                int(s.kind) & 0xFFFF,
                max(-32768, min(32767, int(s.x))),
                max(-32768, min(32767, int(s.y))),
                int(s.flags) & 0xFFFF,
            )
        return head + bytes(slots_bytes) + FRAME_PAD_STRUCT.pack(0)

    def compute_hash(self) -> int:
        return fnv1a_64(self.pack_body())

    def pack(self) -> bytes:
        body = self.pack_body()
        h = fnv1a_64(body)
        self.state_hash = h
        return body + FRAME_HASH_STRUCT.pack(h)

    @classmethod
    def unpack(cls, raw: bytes) -> Tuple["TraceFrame", bool]:
        if len(raw) != RECORD_SIZE:
            raise ValueError(f"Expected {RECORD_SIZE} bytes per frame, got {len(raw)}")
        vals = FRAME_HEAD_STRUCT.unpack_from(raw, 0)
        off = FRAME_HEAD_STRUCT.size
        slots: List[ObjSlot] = []
        for _ in range(SNTR_MAX_OBJ_SLOTS):
            k, x, y, fl = OBJ_SLOT_STRUCT.unpack_from(raw, off)
            slots.append(ObjSlot(kind=k, x=x, y=y, flags=fl))
            off += OBJ_SLOT_STRUCT.size
        off += FRAME_PAD_STRUCT.size
        (stored_hash,) = FRAME_HASH_STRUCT.unpack_from(raw, off)
        calc_hash = fnv1a_64(raw[:HASH_OFFSET])
        fr = cls(
            frame=vals[0],
            input_mask=vals[1],
            player_x=vals[2],
            player_y=vals[3],
            player_vx=vals[4],
            player_vy=vals[5],
            ground_speed=vals[6],
            layer=vals[7],
            rotation=vals[8],
            move_state=vals[9],
            cam_x=vals[10],
            cam_y=vals[11],
            rings=vals[12],
            timer=vals[13],
            active_obj_count=vals[14],
            boss_hp=vals[15],
            boss_state=vals[16],
            boss_x=vals[17],
            boss_y=vals[18],
            obj_slots=slots,
            state_hash=stored_hash,
        )
        return fr, (stored_hash == calc_hash)


@dataclass
class TraceFile:
    source_tag: bytes
    act_id: int
    frames: List[TraceFrame]
    version: int = SNTR_VERSION
    max_obj_slots: int = SNTR_MAX_OBJ_SLOTS
    record_size: int = RECORD_SIZE
    reserved: int = 0

    @property
    def source_name(self) -> str:
        return self.source_tag.rstrip(b"\x00").decode("ascii", errors="replace")


def write_trace(path: pathlib.Path, source_tag: bytes, act_id: int, frames: List[TraceFrame]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    hdr = HEADER_STRUCT.pack(
        SNTR_MAGIC,
        SNTR_VERSION,
        source_tag.ljust(4, b"\x00")[:4],
        act_id & 0xFFFF,
        len(frames),
        SNTR_MAX_OBJ_SLOTS,
        RECORD_SIZE,
        0,
    )
    with path.open("wb") as f:
        f.write(hdr)
        for fr in frames:
            f.write(fr.pack())


def read_trace(path: pathlib.Path) -> Tuple[TraceFile, List[int]]:
    """Read an SNTR trace file and return (TraceFile, list_of_bad_hash_frame_indices)."""
    raw = path.read_bytes()
    if len(raw) < HEADER_STRUCT.size:
        raise ValueError(f"{path}: truncated header ({len(raw)} bytes)")
    magic, ver, src_tag, act_id, count, max_slots, rec_size, reserved = HEADER_STRUCT.unpack_from(raw, 0)
    if magic != SNTR_MAGIC:
        raise ValueError(f"{path}: bad magic {magic!r} (expected {SNTR_MAGIC!r})")
    if ver != SNTR_VERSION:
        raise ValueError(f"{path}: unsupported version {ver} (expected {SNTR_VERSION})")
    if rec_size != RECORD_SIZE or max_slots != SNTR_MAX_OBJ_SLOTS:
        raise ValueError(f"{path}: incompatible layout rec_size={rec_size} max_slots={max_slots}")
    expected_len = HEADER_STRUCT.size + count * RECORD_SIZE
    if len(raw) != expected_len:
        raise ValueError(f"{path}: size mismatch {len(raw)} != expected {expected_len}")

    frames: List[TraceFrame] = []
    bad_hashes: List[int] = []
    off = HEADER_STRUCT.size
    for _ in range(count):
        fr, ok = TraceFrame.unpack(raw[off : off + RECORD_SIZE])
        if not ok:
            bad_hashes.append(fr.frame)
        frames.append(fr)
        off += RECORD_SIZE
    tf = TraceFile(
        source_tag=src_tag,
        act_id=act_id,
        frames=frames,
        version=ver,
        max_obj_slots=max_slots,
        record_size=rec_size,
        reserved=reserved,
    )
    return tf, bad_hashes


def parse_inputs_file(path: pathlib.Path) -> Tuple[List[Tuple[int, int, int]], int]:
    """
    Parse a .inputs file with lines like:
      # comment
      # act=0
      0-120:RIGHT
      130-150:A+RIGHT
    Returns (segments, act_id_default_0).
    """
    segs: List[Tuple[int, int, int]] = []
    act_id = 0
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line:
            continue
        if line.startswith("#"):
            m = None
            if "act=" in line:
                part = line.split("act=", 1)[1].strip().split()[0]
                if part.isdigit():
                    act_id = int(part)
            continue
        for tok in line.split(","):
            tok = tok.strip()
            if not tok or ":" not in tok:
                continue
            rng, btn_spec = tok.split(":", 1)
            rng = rng.strip()
            if "-" in rng:
                s_str, e_str = rng.split("-", 1)
                s, e = int(s_str.strip()), int(e_str.strip())
            else:
                s = int(rng)
                e = s + 2
            mask = 0
            for b in btn_spec.upper().split("+"):
                b = b.strip()
                if b in BTN_NAME_TO_BIT:
                    mask |= BTN_NAME_TO_BIT[b]
            segs.append((s, e, mask))
    return segs, act_id


def mask_for_frame(segs: List[Tuple[int, int, int]], frame: int) -> int:
    m = 0
    for s, e, bits in segs:
        if s <= frame <= e:
            m |= bits
    return m
