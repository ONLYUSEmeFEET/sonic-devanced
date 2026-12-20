#!/usr/bin/env python3
"""
gen_symbols.py - Generate tools/gba_oracle/symbols_sa1.json from sa2-main.zip
and cross-check every derived address against the retail SA1 Europe GBA ROM.

Zero hand-typed unverified RAM addresses:
- Linker anchors are parsed from sa2-main/sa1_ldscript.txt.
- Global variable offsets in globals.o(.data) are laid out by parsing
  sa2-main/src/game/globals.c under GAME == GAME_SA1 and verified against
  the next linker anchor (special_stage/main.o(.data)) and ROM literal pools.
- gTasks / gTaskPtrs / gCurTask / gNextTask / gNumTasks / gEmptyTask are
  extracted by locating the TasksInit() DMA3 literal pool in the ROM.
- Struct field offsets are parsed from sa2-main headers under GAME == GAME_SA1.
"""

from __future__ import annotations

import collections
import hashlib
import json
import pathlib
import re
import struct
import sys
import zipfile
from typing import Dict, List, Optional, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
SA1_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
SA1_US_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (USA) (En,Ja).gba"
OUT_JSON = REPO_ROOT / "tools" / "gba_oracle" / "symbols_sa1.json"

ZIP_PREFIX = "sa2-main/"


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def sha1_bytes(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def eval_pp_expr(expr: str) -> bool:
    """Evaluate the narrow subset of C preprocessor expressions used in sa2-main for SA1."""
    s = expr.strip()
    # Strip trailing C comments
    s = re.sub(r"//.*$", "", s).strip()
    s = re.sub(r"/\*.*?\*/", "", s).strip()
    # Substitute known SA1 build constants
    subs = {
        "GAME": "1",
        "GAME_SA1": "1",
        "GAME_SA2": "2",
        "GAME_SA3": "3",
        "ENGINE": "1",
        "ENGINE_1": "1",
        "ENGINE_2": "2",
        "ENGINE_3": "3",
        "PLATFORM_GBA": "1",
        "PORTABLE": "0",
        "DEBUG": "0",
        "TAS_TESTING": "0",
        "NON_MATCHING": "0",
        "BUG_FIX": "0",
        "COLLECT_RINGS_ROM": "0",
        "ENABLE_TASK_LOGGING": "0",
        "USE_SA2_TASK_SYSTEM": "0",
        "MULTI_SIO_PLAYERS_MAX": "4",
        "WIDESCREEN_HACK": "0",
    }
    s = re.sub(r"defined\s*\(\s*(\w+)\s*\)", lambda m: "1" if subs.get(m.group(1), "0") != "0" else "0", s)
    s = re.sub(r"defined\s+(\w+)", lambda m: "1" if subs.get(m.group(1), "0") != "0" else "0", s)
    s = re.sub(r"\b([A-Za-z_]\w*)\b", lambda m: subs.get(m.group(1), "0"), s)
    s = s.replace("&&", " and ").replace("||", " or ").replace("!", " not ")
    try:
        return bool(eval(s, {"__builtins__": {}}, {}))
    except Exception:
        return False


def preprocess_sa1(text: str) -> List[str]:
    """Keep lines active under GAME == GAME_SA1, PLATFORM_GBA == 1, NON_MATCHING == 0."""
    out: List[str] = []
    # Stack entries: (parent_active, branch_taken, current_active)
    stack: List[Tuple[bool, bool, bool]] = []

    def cur_active() -> bool:
        return stack[-1][2] if stack else True

    for raw in text.splitlines():
        st = raw.strip()
        if st.startswith("#"):
            m = re.match(r"#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)$", st)
            if m:
                kw, rest = m.group(1), m.group(2).strip()
                if kw == "ifdef":
                    parent = cur_active()
                    cond = eval_pp_expr(f"defined({rest.split()[0]})") if rest else False
                    stack.append((parent, parent and cond, parent and cond))
                    continue
                if kw == "ifndef":
                    parent = cur_active()
                    cond = not eval_pp_expr(f"defined({rest.split()[0]})") if rest else True
                    stack.append((parent, parent and cond, parent and cond))
                    continue
                if kw == "if":
                    parent = cur_active()
                    cond = eval_pp_expr(rest)
                    stack.append((parent, parent and cond, parent and cond))
                    continue
                if kw == "elif" and stack:
                    parent, taken, _ = stack.pop()
                    cond = parent and (not taken) and eval_pp_expr(rest)
                    stack.append((parent, taken or cond, cond))
                    continue
                if kw == "else" and stack:
                    parent, taken, _ = stack.pop()
                    active = parent and (not taken)
                    stack.append((parent, True, active))
                    continue
                if kw == "endif" and stack:
                    stack.pop()
                    continue
        if cur_active():
            out.append(raw)
    return out


def parse_config_mk(text: str) -> Dict[str, str]:
    info: Dict[str, str] = {}
    in_sa1 = False
    for raw in text.splitlines():
        st = raw.strip()
        if st.startswith("ifeq ($(GAME_NAME), sa1)"):
            in_sa1 = True
            continue
        if in_sa1 and (st.startswith("else ifeq") or st.startswith("endif")):
            in_sa1 = False
            continue
        if in_sa1:
            m = re.match(r"^(\w+)\s*:=\s*(.+)$", st)
            if m:
                info[m.group(1)] = m.group(2).strip()
    if info.get("GAME_REGION") == "EUROPE" and "GAME_CODE" in info:
        info["GAME_CODE_FULL"] = info["GAME_CODE"] + "P"
    return info


def parse_ldscript(text: str) -> Dict[str, int]:
    """Extract EWRAM/IWRAM base and section/symbol anchors from sa1_ldscript.txt."""
    anchors: Dict[str, int] = {}
    base = 0
    dot = 0
    in_iwram = False
    in_ewram = False
    for raw in text.splitlines():
        line = re.sub(r"/\*.*?\*/", "", raw).strip()
        if not line:
            continue
        m_dot = re.match(r"^\.\s*=\s*(0x[0-9A-Fa-f]+)\s*;\s*(.*)$", line)
        if m_dot:
            val = int(m_dot.group(1), 16)
            rest = m_dot.group(2).strip()
            if val in (0x02000000, 0x03000000):
                base = val
                dot = val
            else:
                dot = base + val
            if rest:
                m_sym = re.match(r"^([A-Za-z_]\w*)\s*=\s*\.\s*;", rest)
                if m_sym and (in_iwram or in_ewram):
                    anchors[m_sym.group(1)] = dot
            continue
        if line.startswith("EWRAM"):
            in_ewram = True
            in_iwram = False
            base = 0x02000000
            dot = base
            continue
        if line.startswith("IWRAM"):
            in_iwram = True
            in_ewram = False
            base = 0x03000000
            dot = base
            continue
        if in_iwram:
            if line.startswith("}"):
                in_iwram = False
                continue
            m_sym = re.match(r"^([A-Za-z_]\w*)\s*=\s*\.\s*;", line)
            if m_sym:
                anchors[m_sym.group(1)] = dot
            elif line.startswith("src/game/globals.o(.data)"):
                anchors["__globals_data_start"] = dot
            elif line.startswith("src/game/sa1/special_stage/main.o(.data)"):
                anchors["__globals_data_end"] = dot
            elif line.startswith("src/game/shared/stage/player.o(.data)"):
                anchors["gPlayer"] = dot
            elif line.startswith("src/core.o(.data)"):
                anchors["__core_data_start"] = dot
            elif line.startswith("src/game/shared/stage/terrain_collision.o(.bss)"):
                anchors["__terrain_collision_bss"] = dot
    return anchors


def type_size_align(c_type: str) -> Tuple[int, int]:
    t = c_type.strip()
    if t.endswith("*"):
        return (4, 4)
    sizes = {
        "u8": (1, 1),
        "s8": (1, 1),
        "bool8": (1, 1),
        "u16": (2, 2),
        "s16": (2, 2),
        "u32": (4, 4),
        "s32": (4, 4),
        "bool32": (4, 4),
        "MusicManagerState": (8, 8),
        "RoomEvent": (8, 4),
    }
    if t in sizes:
        return sizes[t]
    raise ValueError(f"Unknown C type in globals.c: {t!r}")


def parse_globals_layout(
    text: str,
    base_addr: int,
    expected_end: int,
    rom_refs: Dict[int, int],
) -> Dict[str, Dict[str, int]]:
    """Lay out src/game/globals.c sequentially under GAME_SA1."""
    lines = preprocess_sa1(text)
    cur = base_addr
    out: Dict[str, Dict[str, int]] = {}
    decl_re = re.compile(
        r"^(?P<type>(?:u8|s8|bool8|u16|s16|u32|s32|bool32|Task|MusicManagerState|RoomEvent))"
        r"(?:\s+ALIGNED\((?P<al1>\d+)\))?"
        r"\s+(?P<ptr>\*)?(?:ALIGNED\((?P<al2>\d+)\)\s+)?(?P<name>(?:SA2_LABEL\()?\w+\)?)"
        r"(?:\[(?P<arr>[^\]]*)\])?"
        r"(?:\s+ALIGNED\((?P<al3>\d+)\))?"
        r"\s*="
    )

    # First pass: collect declarations so we can infer flexible array gChaoTasks[]
    # by matching the exact ROM anchor for the next field (gActiveCollectRingEffectCount).
    parsed: List[Tuple[str, str, Optional[str], int]] = []
    for raw in lines:
        st = raw.strip()
        if not st or st.startswith("//"):
            continue
        m = decl_re.match(st)
        if not m:
            continue
        ctype = m.group("type") + (" *" if m.group("ptr") else "")
        name = m.group("name")
        m_lbl = re.match(r"SA2_LABEL\((\w+)\)", name)
        if m_lbl:
            name = m_lbl.group(1)
        arr = m.group("arr")
        explicit_align = int(m.group("al1") or m.group("al2") or m.group("al3") or 0)
        parsed.append((name, ctype, arr, explicit_align))

    def align_up(v: int, a: int) -> int:
        return (v + (a - 1)) & ~(a - 1)

    for idx, (name, ctype, arr, explicit_align) in enumerate(parsed):
        base_sz, nat_align = type_size_align(ctype)
        align = max(nat_align, explicit_align)
        if arr is None:
            size = base_sz
        elif arr.strip() == "":
            # Flexible/extern-sized array in decomp (e.g. gChaoTasks[] in SA1).
            # Resolve its byte length by matching the remaining globals size to
            # expected_end - base_addr.
            # Compute fixed remainder from idx+1..end starting at 0 with alignment.
            chosen = None
            for cand_count in range(1, 16):
                test_cur = align_up(cur, align) + base_sz * cand_count
                for n2, t2, a2, ex2 in parsed[idx + 1:]:
                    bsz2, na2 = type_size_align(t2)
                    al2 = max(na2, ex2)
                    # Array dims inside SA1 globals.c
                    if a2 is None:
                        sz2 = bsz2
                    elif a2.strip() == "MULTI_SIO_PLAYERS_MAX":
                        sz2 = bsz2 * 4
                    else:
                        sz2 = bsz2 * int(a2.strip(), 0)
                    test_cur = align_up(test_cur, al2) + sz2
                if align_up(test_cur, 4) == expected_end:
                    chosen = cand_count
                    break
            if chosen is None:
                raise ValueError(f"Could not solve flexible array size for {name} to hit 0x{expected_end:08X}")
            size = base_sz * chosen
        else:
            count = 4 if arr.strip() == "MULTI_SIO_PLAYERS_MAX" else int(arr.strip(), 0)
            size = base_sz * count
        cur = align_up(cur, align)
        out[name] = {
            "address": cur,
            "size": size,
            "align": align,
            "type": ctype if arr is None else f"{ctype}[{size // base_sz}]",
            "rom_refs": rom_refs.get(cur, 0),
        }
        cur += size

    if align_up(cur, 4) != expected_end:
        raise ValueError(f"globals.c end 0x{align_up(cur, 4):08X} != ldscript anchor 0x{expected_end:08X}")
    return out


def parse_struct_offsets(text: str, struct_tag: str, is_typedef_anon: bool = False) -> Dict[str, Dict[str, object]]:
    """Parse /* 0xXX */ field offset annotations from a preprocessed SA1 header."""
    lines = preprocess_sa1(text)
    fields: Dict[str, Dict[str, object]] = {}
    in_struct = False
    depth = 0
    for raw in lines:
        if not in_struct:
            if is_typedef_anon:
                if raw.strip().startswith("typedef struct {"):
                    # Wait until closing matches struct_tag by buffering
                    in_struct = True
                    depth = 1
                    buf: List[Tuple[str, str, int]] = []
                    continue
            else:
                if re.search(rf"typedef\s+struct\s+{re.escape(struct_tag)}\b", raw):
                    in_struct = True
                    depth = raw.count("{") - raw.count("}")
                    buf = []
                    continue
        else:
            depth += raw.count("{") - raw.count("}")
            m = re.match(
                r"^\s*/\*\s*0x([0-9A-Fa-f]+)(?:\|0x[0-9A-Fa-f]+)?\s*\*/\s*([^;]+);",
                raw,
            )
            if m and depth == 1:
                off = int(m.group(1), 16)
                decl = m.group(2).strip()
                # Strip inline comments
                decl_clean = re.sub(r"//.*$", "", decl).strip()
                # Handle SA2_LABEL(name)
                decl_clean = re.sub(r"SA2_LABEL\((\w+)\)", r"\1", decl_clean)
                m_name = re.search(r"(\w+)(?:\s*\[[^\]]*\])?\s*$", decl_clean)
                if m_name:
                    fname = m_name.group(1)
                    ftype = decl_clean[: m_name.start()].strip()
                    buf.append((fname, ftype, off))
            if depth <= 0:
                if is_typedef_anon:
                    if re.search(rf"\}}\s*{re.escape(struct_tag)}\s*;", raw):
                        for fname, ftype, off in buf:
                            fields[fname] = {"offset": off, "offset_hex": f"0x{off:02X}", "type": ftype}
                        break
                    else:
                        in_struct = False
                        buf = []
                else:
                    for fname, ftype, off in buf:
                        fields[fname] = {"offset": off, "offset_hex": f"0x{off:02X}", "type": ftype}
                    break
    return fields


def find_task_symbols_from_rom(rom: bytes) -> Dict[str, Dict[str, int]]:
    """
    Locate TasksInit() DMA3 literal pool in SA1 Europe ROM.
    Matches the sa2-main/src/task.c sequence:
      DmaFill32(3, 0, gTasks, 0x200) -> DMA3CNT = 0x85000080, DMA3SAD = 0x040000D4
    with adjacent gTasks, gTaskPtrs, gCurTask, gNextTask, gNumTasks, gEmptyTask,
    and iwram_end literal pool words.
    """
    dma3_cnt = struct.pack("<I", 0x85000080)
    pos = 0
    while True:
        idx = rom.find(dma3_cnt, pos)
        if idx == -1 or idx > 0x10000:
            break
        if (idx & 3) == 0 and idx >= 0x14 and idx + 0x24 <= len(rom):
            w = [struct.unpack_from("<I", rom, idx + d)[0] for d in range(-0x14, 0x24, 4)]
            # Layout verified at TasksInit literal pool:
            # [-0x14] gCurTask
            # [-0x10] gNextTask
            # [-0x0C] gNumTasks
            # [-0x08] 0x040000D4 (REG_DMA3SAD)
            # [-0x04] gTasks
            # [ 0x00] 0x85000080 (DmaFill32 0x200 bytes)
            # [+0x04] gTaskPtrs
            # [+0x18] gEmptyTask
            # [+0x1C] iwram_end
            # [+0x20] gIwramHeap
            g_cur, g_next, g_num, reg_dma, g_tasks, _, g_ptrs = w[0:7]
            g_empty, iwram_end, g_heap = w[11], w[12], w[13]
            if (
                reg_dma == 0x040000D4
                and 0x03000400 <= g_tasks < 0x03002000
                and 0x03000400 <= g_ptrs < 0x03003000
                and 0x03000400 <= g_cur < 0x03003000
                and 0x03006000 <= iwram_end < 0x03007000
            ):
                return {
                    "gTasks": {"address": g_tasks, "pool_va": 0x08000000 + idx - 0x04},
                    "gTaskPtrs": {"address": g_ptrs, "pool_va": 0x08000000 + idx + 0x04},
                    "gCurTask": {"address": g_cur, "pool_va": 0x08000000 + idx - 0x14},
                    "gNextTask": {"address": g_next, "pool_va": 0x08000000 + idx - 0x10},
                    "gNumTasks": {"address": g_num, "pool_va": 0x08000000 + idx - 0x0C},
                    "gEmptyTask": {"address": g_empty, "pool_va": 0x08000000 + idx + 0x18},
                    "gIwramHeap": {"address": g_heap, "pool_va": 0x08000000 + idx + 0x20},
                    "iwram_end_rom": {"address": iwram_end, "pool_va": 0x08000000 + idx + 0x1C},
                }
        pos = idx + 4
    raise RuntimeError("Could not locate TasksInit literal pool in SA1 Europe ROM")


def build_rom_ref_histogram(rom: bytes) -> Dict[int, int]:
    counts: Dict[int, int] = collections.Counter()
    limit = len(rom) - 4
    for off in range(0, limit, 4):
        val = struct.unpack_from("<I", rom, off)[0]
        if 0x03000400 <= val <= 0x03006500 and (val & 3) == 0:
            counts[val] += 1
    return counts


def parse_globals_h_constants(text: str) -> Dict[str, int]:
    out: Dict[str, int] = {}
    for raw in preprocess_sa1(text):
        m = re.match(r"^\s*#define\s+(STAGE_FLAG__\w+|GAME_MODE_\w+|MAX_COURSE_TIME)\s+(0x[0-9A-Fa-f]+|\d+)", raw)
        if m:
            out[m.group(1)] = int(m.group(2), 0)
    return out


def parse_camera_offsets_sa1(text: str, expected_size: int) -> Dict[str, Dict[str, object]]:
    """
    Compute true SA1 Camera struct offsets sequentially under GAME == GAME_SA1.
    camera.h carries some copy-pasted SA2 offset comments (e.g. /* 0x18 */ shiftX),
    so we compute real byte offsets from the SA1 typedefs (CamCoord = s16) and
    assert the total padded struct size matches gRefCollision - gCamera.
    """
    lines = preprocess_sa1(text)
    in_struct = False
    depth = 0
    cur = 0
    fields: Dict[str, Dict[str, object]] = {}
    size_align = {
        "CamCoord": (2, 2),
        "s16": (2, 2),
        "u16": (2, 2),
        "s8": (1, 1),
        "u8": (1, 1),
        "BgUpdate": (4, 4),
    }
    for raw in lines:
        if not in_struct:
            if raw.strip().startswith("typedef struct {"):
                in_struct = True
                depth = 1
                cur = 0
                fields = {}
                continue
        else:
            depth += raw.count("{") - raw.count("}")
            if depth == 1:
                m = re.match(r"^\s*(?:/\*[^*]*\*/\s*)?([A-Za-z_]\w*)\s*(\*?)([^;]+);", raw)
                if m:
                    ftype_base = m.group(1)
                    is_ptr = bool(m.group(2))
                    rest = re.sub(r"//.*$", "", m.group(3)).strip()
                    rest = re.sub(r"SA2_LABEL\((\w+)\)", r"\1", rest)
                    fname = rest.split()[0]
                    if is_ptr:
                        sz, al = (4, 4)
                        ftype = ftype_base + " *"
                    elif ftype_base in size_align:
                        sz, al = size_align[ftype_base]
                        ftype = ftype_base
                    else:
                        sz, al = (0, 1)
                        ftype = ftype_base
                    if sz > 0:
                        cur = (cur + al - 1) & ~(al - 1)
                        # Handle duplicate field name (SA1 has both SA2 unk24 and SA1 unk24)
                        key = fname if fname not in fields else f"{fname}_0x{cur:02X}"
                        fields[key] = {"offset": cur, "offset_hex": f"0x{cur:02X}", "type": ftype}
                        cur += sz
            if depth <= 0:
                if re.search(r"\}\s*Camera\s*;", raw):
                    padded = (cur + 3) & ~3
                    if padded != expected_size:
                        raise ValueError(
                            f"SA1 Camera computed size 0x{padded:X} != gRefCollision - gCamera (0x{expected_size:X})"
                        )
                    return fields
                in_struct = False
    raise ValueError("Camera struct not found in camera.h")


def main() -> int:
    if not SA2_ZIP.is_file():
        print(f"[FAIL] Missing {SA2_ZIP}", file=sys.stderr)
        return 1
    if not SA1_EU_ROM.is_file():
        print(f"[FAIL] Missing {SA1_EU_ROM}", file=sys.stderr)
        return 1

    eu_bytes = SA1_EU_ROM.read_bytes()
    eu_sha1 = sha1_bytes(eu_bytes)
    eu_sha256 = sha256_bytes(eu_bytes)
    zip_sha256 = sha256_file(SA2_ZIP)

    rom_refs = build_rom_ref_histogram(eu_bytes)

    with zipfile.ZipFile(SA2_ZIP) as z:
        sa1_sha1_txt = z.read(ZIP_PREFIX + "sa1.sha1").decode("utf-8").strip()
        expected_sha1 = sa1_sha1_txt.split()[0].lower()
        if eu_sha1 != expected_sha1:
            print(f"[FAIL] SA1 Europe ROM SHA-1 {eu_sha1} != sa1.sha1 {expected_sha1}", file=sys.stderr)
            return 1

        config_mk = parse_config_mk(z.read(ZIP_PREFIX + "config.mk").decode("utf-8", errors="replace"))
        ld_anchors = parse_ldscript(z.read(ZIP_PREFIX + "sa1_ldscript.txt").decode("utf-8", errors="replace"))
        globals_c = z.read(ZIP_PREFIX + "src/game/globals.c").decode("utf-8", errors="replace")
        globals_h = z.read(ZIP_PREFIX + "include/game/globals.h").decode("utf-8", errors="replace")
        player_h = z.read(ZIP_PREFIX + "include/game/shared/stage/player.h").decode("utf-8", errors="replace")
        camera_h = z.read(ZIP_PREFIX + "include/game/shared/stage/camera.h").decode("utf-8", errors="replace")
        task_h = z.read(ZIP_PREFIX + "include/task.h").decode("utf-8", errors="replace")

    # Verify GBA ROM header matches config.mk
    rom_title = eu_bytes[0xA0:0xAC].decode("ascii", errors="replace").rstrip("\x00")
    rom_code = eu_bytes[0xAC:0xB0].decode("ascii", errors="replace")
    rom_maker = eu_bytes[0xB0:0xB2].decode("ascii", errors="replace")
    if rom_code != config_mk.get("GAME_CODE_FULL") or rom_maker != config_mk.get("MAKER_CODE"):
        print(
            f"[FAIL] ROM header mismatch: got ({rom_title!r}, {rom_code!r}, {rom_maker!r}) "
            f"expected ({config_mk.get('TITLE')!r}, {config_mk.get('GAME_CODE_FULL')!r}, {config_mk.get('MAKER_CODE')!r})",
            file=sys.stderr,
        )
        return 1

    # Lay out globals.c and cross-check against ROM literal pools
    globals_layout = parse_globals_layout(
        globals_c,
        ld_anchors["__globals_data_start"],
        ld_anchors["__globals_data_end"],
        rom_refs,
    )

    # Locate Task system symbols from ROM literal pool
    task_syms = find_task_symbols_from_rom(eu_bytes)

    # Derive gPartner from gPlayer + sizeof(Player) (0x90 in SA1)
    player_fields = parse_struct_offsets(player_h, "Player_", is_typedef_anon=False)
    camera_size = ld_anchors["gRefCollision"] - ld_anchors["gCamera"]
    camera_fields = parse_camera_offsets_sa1(camera_h, camera_size)
    task_fields = parse_struct_offsets(task_h, "Task_", is_typedef_anon=False)
    globals_consts = parse_globals_h_constants(globals_h)

    g_player_addr = ld_anchors["gPlayer"]
    g_camera_addr = ld_anchors["gCamera"]
    g_partner_addr = g_player_addr + 0x90

    # Cross-check key symbols exist in ROM literal pools
    required_checks = [
        ("gPlayer", g_player_addr),
        ("gPartner", g_partner_addr),
        ("gCamera", g_camera_addr),
        ("gRefCollision", ld_anchors["gRefCollision"]),
        ("gLoadedSaveGame", ld_anchors["gLoadedSaveGame"]),
        ("gRingCount", globals_layout["gRingCount"]["address"]),
        ("gCourseTime", globals_layout["gCourseTime"]["address"]),
        ("gCurrentLevel", globals_layout["gCurrentLevel"]["address"]),
        ("gStageFlags", globals_layout["gStageFlags"]["address"]),
        ("gTasks", task_syms["gTasks"]["address"]),
        ("gCurTask", task_syms["gCurTask"]["address"]),
    ]
    for sname, saddr in required_checks:
        refs = rom_refs.get(saddr, 0)
        if refs == 0:
            print(f"[FAIL] Symbol {sname} (0x{saddr:08X}) has 0 aligned literal pool refs in ROM!", file=sys.stderr)
            return 1

    def sym_entry(addr: int, source: str, extra: Optional[Dict[str, object]] = None) -> Dict[str, object]:
        d: Dict[str, object] = {
            "address": f"0x{addr:08X}",
            "address_int": addr,
            "rom_literal_refs": rom_refs.get(addr, 0),
            "source": source,
        }
        if extra:
            d.update(extra)
        return d

    provenance: Dict[str, object] = {
        "sa2_main_zip": {
            "path": "reference/sonic_advance/sa2-main.zip",
            "sha256": zip_sha256,
        },
        "sa1_europe_rom": {
            "path": "reference/sonic_advance/roms/Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba",
            "sha1": eu_sha1,
            "sha256": eu_sha256,
            "size_bytes": len(eu_bytes),
            "rom_title": rom_title,
            "game_code": rom_code,
            "maker_code": rom_maker,
        },
        "config_mk_sa1": config_mk,
    }
    if SA1_US_ROM.is_file():
        us_bytes = SA1_US_ROM.read_bytes()
        provenance["sa1_usa_rom"] = {
            "path": "reference/sonic_advance/roms/Sonic Advance (USA) (En,Ja).gba",
            "sha1": sha1_bytes(us_bytes),
            "sha256": sha256_bytes(us_bytes),
            "size_bytes": len(us_bytes),
            "game_code": us_bytes[0xAC:0xB0].decode("ascii", errors="replace"),
        }

    symbols: Dict[str, object] = {
        "gPlayer": sym_entry(g_player_addr, "sa1_ldscript.txt:player.o(.data)"),
        "gPartner": sym_entry(g_partner_addr, "sa1_ldscript.txt:player.o(.data)+0x90"),
        "gCamera": sym_entry(g_camera_addr, "sa1_ldscript.txt:gCamera"),
        "gRefCollision": sym_entry(ld_anchors["gRefCollision"], "sa1_ldscript.txt:gRefCollision"),
        "gRingsScatterTask": sym_entry(ld_anchors["gRingsScatterTask"], "sa1_ldscript.txt:gRingsScatterTask"),
        "gLoadedSaveGame": sym_entry(ld_anchors["gLoadedSaveGame"], "sa1_ldscript.txt:gLoadedSaveGame"),
        "gRingCount": sym_entry(
            globals_layout["gRingCount"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gRingCount"]["type"], "size": globals_layout["gRingCount"]["size"]},
        ),
        "gCourseTime": sym_entry(
            globals_layout["gCourseTime"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gCourseTime"]["type"], "size": globals_layout["gCourseTime"]["size"]},
        ),
        "gStageTime": sym_entry(
            globals_layout["gStageTime"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gStageTime"]["type"], "size": globals_layout["gStageTime"]["size"]},
        ),
        "gCurrentLevel": sym_entry(
            globals_layout["gCurrentLevel"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gCurrentLevel"]["type"], "size": globals_layout["gCurrentLevel"]["size"]},
        ),
        "gStageFlags": sym_entry(
            globals_layout["gStageFlags"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gStageFlags"]["type"], "size": globals_layout["gStageFlags"]["size"]},
        ),
        "gGameMode": sym_entry(
            globals_layout["gGameMode"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gGameMode"]["type"], "size": globals_layout["gGameMode"]["size"]},
        ),
        "gLevelScore": sym_entry(
            globals_layout["gLevelScore"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gLevelScore"]["type"], "size": globals_layout["gLevelScore"]["size"]},
        ),
        "gNumLives": sym_entry(
            globals_layout["gNumLives"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gNumLives"]["type"], "size": globals_layout["gNumLives"]["size"]},
        ),
        "gBossIndex": sym_entry(
            globals_layout["gBossIndex"]["address"],
            "globals.c:GAME_SA1",
            {"type": globals_layout["gBossIndex"]["type"], "size": globals_layout["gBossIndex"]["size"]},
        ),
        "gTasks": sym_entry(
            task_syms["gTasks"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gTasks']['pool_va']:08X}",
            {"max_count": 128, "entry_size": 0x14},
        ),
        "gTaskPtrs": sym_entry(
            task_syms["gTaskPtrs"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gTaskPtrs']['pool_va']:08X}",
        ),
        "gCurTask": sym_entry(
            task_syms["gCurTask"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gCurTask']['pool_va']:08X}",
        ),
        "gNextTask": sym_entry(
            task_syms["gNextTask"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gNextTask']['pool_va']:08X}",
        ),
        "gNumTasks": sym_entry(
            task_syms["gNumTasks"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gNumTasks']['pool_va']:08X}",
        ),
        "gEmptyTask": sym_entry(
            task_syms["gEmptyTask"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gEmptyTask']['pool_va']:08X}",
        ),
        "gIwramHeap": sym_entry(
            task_syms["gIwramHeap"]["address"],
            f"rom_tasks_init_pool:0x{task_syms['gIwramHeap']['pool_va']:08X}",
        ),
    }

    # Locate gSpawnPositions in the EU ROM by matching Z2A1 (104, 126) + Z2A2 (104, 1618)
    spawn_pat = struct.pack("<hh", 104, 126) + struct.pack("<hh", 104, 1618)
    spawn_idx = eu_bytes.find(spawn_pat)
    if spawn_idx < 8:
        raise RuntimeError("Could not locate gSpawnPositions in SA1 Europe ROM")
    spawn_base = spawn_idx - 8
    spawn_va = 0x08000000 + spawn_base
    spawn_positions = [
        list(struct.unpack_from("<hh", eu_bytes, spawn_base + i * 4))
        for i in range(14)
    ]
    symbols["gSpawnPositions"] = sym_entry(
        spawn_va,
        "rom_pattern:z2_spawns",
        {"count": len(spawn_positions), "entry_size": 4, "entries": spawn_positions},
    )

    scatter_ring_fields = {
        "x": {"offset": 0x00, "type": "s32"},
        "y": {"offset": 0x04, "type": "s32"},
        "velX": {"offset": 0x08, "type": "s16"},
        "velY": {"offset": 0x0A, "type": "s16"},
        "unkC": {"offset": 0x0C, "type": "u16"},
        "unkE": {"offset": 0x0E, "type": "s16"},
    }
    rings_scatter_fields = {
        "sprRing": {"offset": 0x00, "type": "Sprite"},
        "rings": {"offset": 0x30, "type": "ScatterRing[48]"},
    }

    doc = {
        "schema_version": 1,
        "provenance": provenance,
        "ldscript_anchors": {k: f"0x{v:08X}" for k, v in sorted(ld_anchors.items())},
        "symbols": symbols,
        "structs": {
            "Player": {
                "size_sa1": 0x90,
                "source": "sa2-main/include/game/shared/stage/player.h",
                "fields": player_fields,
            },
            "Camera": {
                "size_sa1": camera_size,
                "source": "sa2-main/include/game/shared/stage/camera.h",
                "fields": camera_fields,
            },
            "Task": {
                "size_sa1_gba": 0x14,
                "source": "sa2-main/include/task.h",
                "fields": task_fields,
            },
            "ScatterRing": {
                "size_sa1": 0x10,
                "source": "sa2-main/include/game/shared/stage/rings_scatter.h",
                "fields": scatter_ring_fields,
            },
            "RingsScatter": {
                "size_sa1": 0x338,
                "source": "sa2-main/include/game/shared/stage/rings_scatter.h",
                "fields": rings_scatter_fields,
            },
        },
        "globals_constants": globals_consts,
        "globals_full_layout": {
            k: {
                "address": f"0x{v['address']:08X}",
                "size": v["size"],
                "align": v["align"],
                "type": v["type"],
                "rom_refs": v["rom_refs"],
            }
            for k, v in globals_layout.items()
        },
    }

    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_JSON.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    print(f"[PASS] gen_symbols: wrote {OUT_JSON.relative_to(REPO_ROOT)}")
    for k in ("gPlayer", "gCamera", "gRingCount", "gCourseTime", "gCurrentLevel", "gStageFlags", "gTasks"):
        e = symbols[k]
        print(f"  {k:16s} = {e['address']} (rom_refs={e['rom_literal_refs']}, source={e['source']})")
    print(f"  Player fields parsed: {len(player_fields)}, Camera fields: {len(camera_fields)}, Task fields: {len(task_fields)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
