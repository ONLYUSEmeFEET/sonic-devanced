#!/usr/bin/env python3
"""
e32_inspect_lift.py - Symbian OS 6.1 (EKA1) E32-to-ELF lifter & ordinal resolver

Parses an uncompressed Symbian OS 6.1 / Nokia S60 1.2 (N-Gage) E32 binary,
resolves DLL import ordinals directly from the Symbian 6.1 ARMI .lib import
archives, demangles GCC 2.9 (arm-epoc-pe) C++ symbols, and emits:
  1. A Ghidra-ready ARMv4T ELF32 with named IAT slots, ARM thunks, extern stubs,
     and E32 exports.
  2. A detailed .e32map.json mapping every import, ordinal, symbol, and thunk.
  3. Optional comparison report against a second E32 binary (e.g., prototype vs retail).
"""

import argparse
import json
import os
import re
import struct
import sys


# ---------------------------------------------------------------------------
# GCC 2.9 (arm-epoc-pe / CFront) C++ symbol demangler (best-effort)
# ---------------------------------------------------------------------------
_PRIM_TYPES = {
    "v": "void",
    "b": "bool",
    "c": "char",
    "s": "short",
    "i": "int",
    "l": "long",
    "x": "long long",
    "f": "float",
    "d": "double",
    "r": "long double",
    "w": "wchar_t",
    "e": "...",
}

_OP_NAMES = {
    "__ct": "<ctor>",
    "__dt": "<dtor>",
    "__nw": "operator new",
    "__vn": "operator new[]",
    "__dl": "operator delete",
    "__vd": "operator delete[]",
    "__as": "operator=",
    "__eq": "operator==",
    "__ne": "operator!=",
    "__lt": "operator<",
    "__le": "operator<=",
    "__gt": "operator>",
    "__ge": "operator>=",
    "__vc": "operator[]",
    "__cl": "operator()",
    "__pl": "operator+",
    "__mi": "operator-",
    "__ml": "operator*",
    "__dv": "operator/",
    "__pp": "operator++",
    "__mm": "operator--",
    "__apl": "operator+=",
    "__ami": "operator-=",
}


def _parse_len_name(s, pos):
    m = re.match(r"(\d+)", s[pos:])
    if not m:
        return None, pos
    n = int(m.group(1))
    start = pos + len(m.group(1))
    return s[start : start + n], start + n


def _parse_qual_name(s, pos):
    if pos < len(s) and s[pos] == "Q":
        pos += 1
        if pos < len(s) and s[pos].isdigit():
            cnt = int(s[pos])
            pos += 1
            parts = []
            for _ in range(cnt):
                part, pos = _parse_len_name(s, pos)
                if part is None:
                    break
                parts.append(part)
            return "::".join(parts), pos
    return _parse_len_name(s, pos)


def _parse_type(s, pos):
    if pos >= len(s):
        return "", pos
    prefix = ""
    suffix = ""
    while pos < len(s):
        ch = s[pos]
        if ch == "C":
            prefix += "const "
            pos += 1
        elif ch == "U":
            prefix += "unsigned "
            pos += 1
        elif ch == "S":
            prefix += "signed "
            pos += 1
        elif ch == "V":
            prefix += "volatile "
            pos += 1
        elif ch == "G":
            pos += 1
        elif ch == "P":
            suffix = "*" + suffix
            pos += 1
        elif ch == "R":
            suffix = "&" + suffix
            pos += 1
        else:
            break
    if pos >= len(s):
        return (prefix + suffix).strip(), pos
    ch = s[pos]
    if ch in _PRIM_TYPES:
        return f"{prefix}{_PRIM_TYPES[ch]}{suffix}".strip(), pos + 1
    if ch == "Q" or ch.isdigit():
        name, pos = _parse_qual_name(s, pos)
        if name is not None:
            return f"{prefix}{name}{suffix}".strip(), pos
    if ch == "T" and pos + 1 < len(s) and s[pos + 1].isdigit():
        return f"{prefix}T{s[pos + 1]}{suffix}".strip(), pos + 2
    if ch == "N" and pos + 2 < len(s) and s[pos + 1].isdigit() and s[pos + 2].isdigit():
        return f"{prefix}N{s[pos + 1]}{s[pos + 2]}{suffix}".strip(), pos + 3
    return s[pos:], len(s)


def demangle_gcc29(sym):
    """Best-effort demangler for Symbian 6.1 GCC 2.9 C++ mangled names."""
    if sym.startswith("_vt."):
        rest = sym[4:]
        cls, _ = _parse_qual_name(rest, 0)
        return f"vtable({cls or rest})"
    if sym.startswith("__tf"):
        cls, _ = _parse_qual_name(sym, 4)
        return f"typeinfo({cls or sym[4:]})"
    if sym.startswith("__ti"):
        cls, _ = _parse_qual_name(sym, 4)
        return f"typeinfo_node({cls or sym[4:]})"
    # Destructor: _._<len><Class>
    if sym.startswith("_._"):
        cls, _ = _parse_qual_name(sym, 3)
        if cls:
            short = cls.split("::")[-1]
            return f"{cls}::~{short}()"
    if "__" not in sym:
        return sym

    # Constructor: __<len><Class><args>
    if sym.startswith("__") and len(sym) > 2 and (sym[2].isdigit() or sym[2] == "Q"):
        cls, pos = _parse_qual_name(sym, 2)
        if cls:
            args = []
            while pos < len(sym):
                t, new_pos = _parse_type(sym, pos)
                if new_pos == pos:
                    break
                if t and t != "void":
                    args.append(t)
                pos = new_pos
            short = cls.split("::")[-1]
            return f"{cls}::{short}({', '.join(args)})"

    # Operator or method: <func>__[C]<Class><args> or <func>__F<args>
    # Find the rightmost "__" that precedes a valid class/function encoding
    idx = sym.find("__", 1)
    if sym.startswith("__") and sym[:4] in _OP_NAMES:
        func = _OP_NAMES[sym[:4]]
        idx = sym.find("__", 4)
        if idx == -1:
            return sym
    else:
        if idx == -1:
            return sym
        func = sym[:idx]

    rest = sym[idx + 2 :]
    if not rest:
        return sym

    pos = 0
    is_const_method = False
    cls = None
    if rest.startswith("F"):
        pos = 1
    else:
        if rest.startswith("C"):
            is_const_method = True
            pos = 1
        cls, pos = _parse_qual_name(rest, pos)
        if cls is None:
            return sym
        if pos < len(rest) and rest[pos] == "C":
            is_const_method = True
            pos += 1

    args = []
    while pos < len(rest):
        t, new_pos = _parse_type(rest, pos)
        if new_pos == pos:
            break
        if t and t != "void":
            args.append(t)
        pos = new_pos

    qual = f"{cls}::{func}" if cls else func
    const_s = " const" if is_const_method else ""
    return f"{qual}({', '.join(args)}){const_s}"


def sanitize_symbol(name):
    """Create a Ghidra/ELF-friendly identifier from a demangled C++ name."""
    s = name.split("(")[0].strip()
    s = s.replace("::", "_").replace("~", "dtor_").replace(" ", "_")
    s = re.sub(r"[^A-Za-z0-9_]", "_", s)
    s = re.sub(r"_+", "_", s).strip("_")
    return s[:64] if s else "sym"


# ---------------------------------------------------------------------------
# Symbian 6.1 ARMI .lib COFF import archive ordinal parser
# ---------------------------------------------------------------------------
def parse_symbian_lib_ordinals(lib_path):
    """Parse a GNU dlltool Symbian 6.1 .lib archive -> {ordinal: mangled_sym}."""
    data = open(lib_path, "rb").read()
    if not data.startswith(b"!<arch>\n"):
        return {}
    mapping = {}
    pos = 8
    nlen = len(data)
    while pos + 60 <= nlen:
        hdr = data[pos : pos + 60]
        mname = hdr[:16].decode("ascii", "replace").strip()
        try:
            msz = int(hdr[48:58].decode("ascii", "replace").strip())
        except ValueError:
            break
        body_start = pos + 60
        body = data[body_start : body_start + msz]
        pos = body_start + msz + (msz & 1)

        # Import stub members are named dsXXXXX.o/ (or similar COFF objects)
        if mname in ("/", "//") or not mname.endswith(".o/"):
            continue
        if len(body) < 20:
            continue
        mach, nsec, _ts, symoff, nsyms, opthdr, _chars = struct.unpack_from("<HHIIIHH", body, 0)
        if nsec == 0 or symoff == 0 or symoff + nsyms * 18 > len(body):
            continue

        # Locate .idata$5 (contains 0x80000000 | ordinal)
        ordinal = None
        sec_off = 20 + opthdr
        for s in range(nsec):
            if sec_off + (s + 1) * 40 > len(body):
                break
            sname, _vsz, _va, rsz, rptr = struct.unpack_from("<8sIIII", body, sec_off + s * 40)
            sn = sname.rstrip(b"\x00").decode("ascii", "replace")
            if sn == ".idata$5" and rsz >= 4 and rptr + 4 <= len(body):
                val = struct.unpack_from("<I", body, rptr)[0]
                if val & 0x80000000:
                    ordinal = val & 0x7FFFFFFF
                break
        if ordinal is None:
            continue

        # Extract the primary exported stub symbol (scnum == 1, sclass == 2)
        strtab_off = symoff + nsyms * 18
        chosen = None
        i = 0
        while i < nsyms:
            so = symoff + i * 18
            e_name = body[so : so + 8]
            _val, scnum, _stype, sclass, naux = struct.unpack_from("<IHHBB", body, so + 8)
            i += 1 + naux
            if sclass != 2 or scnum != 1:
                continue
            if e_name[:4] == b"\x00\x00\x00\x00":
                soff = struct.unpack_from("<I", e_name, 4)[0]
                end = body.find(b"\x00", strtab_off + soff)
                sym = body[strtab_off + soff : end].decode("ascii", "replace")
            else:
                sym = e_name.rstrip(b"\x00").decode("ascii", "replace")
            if sym.startswith((".", "__imp_", "_imp__", "_head_")):
                continue
            chosen = sym
            break
        if chosen is not None:
            mapping[ordinal] = chosen
    return mapping


def load_sdk_ordinal_db(sdk_lib_dir, dll_stems):
    """Load ordinal -> mangled symbol maps for each requested DLL stem."""
    db = {}
    if not sdk_lib_dir or not os.path.isdir(sdk_lib_dir):
        return db
    files = {f.lower(): os.path.join(sdk_lib_dir, f) for f in os.listdir(sdk_lib_dir)}
    for stem in sorted(set(dll_stems)):
        cand = files.get(stem.lower() + ".lib")
        if cand:
            db[stem.upper()] = parse_symbian_lib_ordinals(cand)
    return db


# ---------------------------------------------------------------------------
# E32 (Symbian OS 6.1 / EKA1 PE-style) parser
# ---------------------------------------------------------------------------
def parse_e32(path, sdk_lib_dir=None):
    data = open(path, "rb").read()
    if len(data) < 0x7C or data[0x10:0x14] != b"EPOC":
        raise ValueError(f"{path}: not a valid EPOC E32 image")

    hdr_vals = struct.unpack_from("<31I", data, 0)
    header = {
        "uid1": hdr_vals[0],
        "uid2": hdr_vals[1],
        "uid3": hdr_vals[2],
        "uid_checksum": hdr_vals[3],
        "signature": "EPOC",
        "cpu": hdr_vals[5],
        "code_checksum": hdr_vals[6],
        "compression_type": hdr_vals[7],
        "tools_version": hdr_vals[8],
        "time_lo": hdr_vals[9],
        "time_hi": hdr_vals[10],
        "flags": hdr_vals[11],
        "code_sz": hdr_vals[12],
        "data_sz": hdr_vals[13],
        "heap_min": hdr_vals[14],
        "heap_max": hdr_vals[15],
        "stack_sz": hdr_vals[16],
        "bss_sz": hdr_vals[17],
        "entry": hdr_vals[18],
        "code_base": hdr_vals[19],
        "data_base": hdr_vals[20],
        "dll_ref_cnt": hdr_vals[21],
        "export_off": hdr_vals[22],
        "export_cnt": hdr_vals[23],
        "text_sz": hdr_vals[24],
        "code_off": hdr_vals[25],
        "data_off": hdr_vals[26],
        "import_off": hdr_vals[27],
        "code_reloc": hdr_vals[28],
        "data_reloc": hdr_vals[29],
        "process_priority": hdr_vals[30],
    }
    if header["compression_type"] != 0:
        raise ValueError(f"{path}: compressed E32 (type=0x{header['compression_type']:X}) not supported")

    code_base = header["code_base"]
    code_off = header["code_off"]
    code_sz = header["code_sz"]
    text_sz = header["text_sz"]
    code_bytes = bytearray(data[code_off : code_off + code_sz])

    # Parse exports
    exports = []
    if header["export_cnt"] > 0 and header["export_off"] > 0:
        exp_rvas = struct.unpack_from(f"<{header['export_cnt']}I", data, header["export_off"])
        for idx, val in enumerate(exp_rvas, start=1):
            va = val if val >= code_base else code_base + val
            exports.append({"ordinal": idx, "rva": va - code_base, "va": va})

    # Parse PE-style E32 import table
    raw_blocks = []
    dll_stems = []
    imp_off = header["import_off"]
    if header["dll_ref_cnt"] > 0 and imp_off > 0:
        pos = imp_off + 4  # skip total import section size u32
        for _ in range(header["dll_ref_cnt"]):
            name_off, count = struct.unpack_from("<II", data, pos)
            pos += 8
            nend = data.find(b"\x00", imp_off + name_off)
            dll = data[imp_off + name_off : nend].decode("ascii", "replace")
            stem = dll.split("[")[0].split(".")[0].upper()
            dll_stems.append(stem)
            ords = list(struct.unpack_from(f"<{count}I", data, pos))
            pos += 4 * count
            raw_blocks.append((dll, stem, ords))

    ord_db = load_sdk_ordinal_db(sdk_lib_dir, dll_stems)

    # Correlate sequentially with IAT at code_base + text_sz
    imports = []
    iat_by_va = {}
    extern_base = 0x20000000
    iat_index = 0
    for dll, stem, ords in raw_blocks:
        dll_map = ord_db.get(stem, {})
        for ord_num in ords:
            iat_rva = text_sz + iat_index * 4
            iat_va = code_base + iat_rva
            iat_word = struct.unpack_from("<I", code_bytes, iat_rva)[0]
            if iat_word != ord_num:
                raise ValueError(
                    f"IAT mismatch at index {iat_index} (VA 0x{iat_va:08X}): "
                    f"expected ordinal {ord_num}, found 0x{iat_word:X}"
                )
            mangled = dll_map.get(ord_num)
            demangled = demangle_gcc29(mangled) if mangled else None
            if demangled:
                sym = f"{stem}__ord_{ord_num}__{sanitize_symbol(demangled)}"
            else:
                sym = f"{stem}__ord_{ord_num}"
            extern_va = extern_base + iat_index * 4
            rec = {
                "iat_index": iat_index,
                "iat_va": iat_va,
                "dll": dll,
                "dll_stem": stem,
                "ordinal": ord_num,
                "mangled": mangled,
                "demangled": demangled,
                "symbol": sym,
                "extern_va": extern_va,
            }
            imports.append(rec)
            iat_by_va[iat_va] = rec
            iat_index += 1

    # Scan .text for 16-byte Symbian ARMI import thunks:
    #   E59FC004 (ldr ip, [pc, #4])
    #   E59CC000 (ldr ip, [ip])
    #   E12FFF1C (bx  ip)
    #   <iat_va>
    thunks = []
    for off in range(0, text_sz - 12, 4):
        w0, w1, w2, w3 = struct.unpack_from("<4I", code_bytes, off)
        if w0 == 0xE59FC004 and w1 == 0xE59CC000 and w2 == 0xE12FFF1C and w3 in iat_by_va:
            imp = iat_by_va[w3]
            thunks.append({
                "va": code_base + off,
                "rva": off,
                "iat_va": w3,
                "symbol": f"thunk__{imp['symbol']}",
                "target": imp["symbol"],
                "demangled": imp["demangled"],
            })

    return {
        "source_e32": os.path.abspath(path),
        "file_size": len(data),
        "header": header,
        "va_to_e32_file_offset_formula": f"file_off = 0x{code_off:X} + (va - 0x{code_base:08X})",
        "exports": exports,
        "imports": imports,
        "thunks": thunks,
        "code_bytes": code_bytes,
    }


# ---------------------------------------------------------------------------
# Minimal Ghidra-ready ELF32 (ARM little-endian) writer
# ---------------------------------------------------------------------------
def write_elf32(parsed, out_elf_path):
    hdr = parsed["header"]
    code_base = hdr["code_base"]
    text_sz = hdr["text_sz"]
    code_bytes = bytearray(parsed["code_bytes"])
    imports = parsed["imports"]
    exports = parsed["exports"]
    thunks = parsed["thunks"]

    # Patch each IAT slot in the ELF image to point to its synthetic extern stub
    for imp in imports:
        iat_rva = imp["iat_va"] - code_base
        struct.pack_into("<I", code_bytes, iat_rva, imp["extern_va"])

    # Synthetic .extern section at 0x20000000: one `bx lr` (0xE12FFF1E) per import
    extern_base = 0x20000000
    extern_bytes = struct.pack(f"<{len(imports)}I", *([0xE12FFF1E] * len(imports))) if imports else b""

    # Build .strtab and .symtab
    strtab = bytearray(b"\x00")
    def add_str(s):
        off = len(strtab)
        strtab.extend(s.encode("ascii", "replace") + b"\x00")
        return off

    # ELF32_Sym: st_name(I), st_value(I), st_size(I), st_info(B), st_other(B), st_shndx(H)
    # Section indices:
    #   0: NULL, 1: .text, 2: .extern, 3: .symtab, 4: .strtab, 5: .shstrtab
    syms = [struct.pack("<IIIBBH", 0, 0, 0, 0, 0, 0)]
    seen_names = set()

    def add_sym(name, va, size, st_type, shndx):
        # Ensure unique symbol names in case of duplicate thunks
        uniq = name
        n = 2
        while uniq in seen_names:
            uniq = f"{name}_{n}"
            n += 1
        seen_names.add(uniq)
        st_info = (1 << 4) | (st_type & 0xF)  # STB_GLOBAL | type
        syms.append(struct.pack("<IIIBBH", add_str(uniq), va, size, st_info, 0, shndx))

    for exp in exports:
        add_sym(f"export_ord_{exp['ordinal']}", exp["va"], 0, 2, 1)  # STT_FUNC
    for imp in imports:
        add_sym(imp["symbol"], imp["extern_va"], 4, 2, 2)            # STT_FUNC in .extern
        add_sym(f"IAT__{imp['symbol']}", imp["iat_va"], 4, 1, 1)     # STT_OBJECT in .text
    for th in thunks:
        add_sym(th["symbol"], th["va"], 16, 2, 1)                    # STT_FUNC in .text

    symtab_bytes = b"".join(syms)

    shstrtab = bytearray(b"\x00")
    def add_shstr(s):
        off = len(shstrtab)
        shstrtab.extend(s.encode("ascii") + b"\x00")
        return off

    sh_name_text = add_shstr(".text")
    sh_name_ext = add_shstr(".extern")
    sh_name_sym = add_shstr(".symtab")
    sh_name_str = add_shstr(".strtab")
    sh_name_shstr = add_shstr(".shstrtab")

    # Layout:
    #   0x0000: ELF32_Ehdr (52 bytes)
    #   0x0034: 2 x ELF32_Phdr (64 bytes) -> end 0x0074
    #   0x1000: .text (code_bytes)
    #   next 16-byte aligned: .extern
    #   next 4-byte aligned:  .symtab, .strtab, .shstrtab
    #   next 4-byte aligned:  6 x ELF32_Shdr
    def align(v, a):
        return (v + a - 1) & ~(a - 1)

    off_text = 0x1000
    off_ext = align(off_text + len(code_bytes), 0x10)
    off_sym = align(off_ext + len(extern_bytes), 4)
    off_str = align(off_sym + len(symtab_bytes), 4)
    off_shstr = align(off_str + len(strtab), 4)
    off_shdr = align(off_shstr + len(shstrtab), 4)

    entry_va = exports[0]["va"] if exports else (code_base + hdr["entry"])

    # ELF32_Ehdr
    e_ident = b"\x7fELF\x01\x01\x01" + b"\x00" * 9
    ehdr = struct.pack(
        "<16sHHIIIIIHHHHHH",
        e_ident,
        2,          # ET_EXEC
        40,         # EM_ARM
        1,          # EV_CURRENT
        entry_va,
        52,         # e_phoff
        off_shdr,   # e_shoff
        0x05000000, # EF_ARM_EABI_VER5
        52,         # e_ehsize
        32,         # e_phentsize
        2,          # e_phnum
        40,         # e_shentsize
        6,          # e_shnum
        5,          # e_shstrndx
    )

    # Program headers: PT_LOAD for .text (R|X|W for IAT) and .extern (R|X)
    phdr_text = struct.pack("<8I", 1, off_text, code_base, code_base, len(code_bytes), len(code_bytes), 7, 0x1000)
    phdr_ext = struct.pack("<8I", 1, off_ext, extern_base, extern_base, len(extern_bytes), len(extern_bytes), 5, 0x1000)

    # Section headers
    shdrs = [
        struct.pack("<10I", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
        struct.pack("<10I", sh_name_text, 1, 7, code_base, off_text, len(code_bytes), 0, 0, 4, 0),
        struct.pack("<10I", sh_name_ext, 1, 6, extern_base, off_ext, len(extern_bytes), 0, 0, 4, 0),
        struct.pack("<10I", sh_name_sym, 2, 0, 0, off_sym, len(symtab_bytes), 4, 1, 4, 16),
        struct.pack("<10I", sh_name_str, 3, 0, 0, off_str, len(strtab), 0, 0, 1, 0),
        struct.pack("<10I", sh_name_shstr, 3, 0, 0, off_shstr, len(shstrtab), 0, 0, 1, 0),
    ]

    out = bytearray(off_shdr + len(shdrs) * 40)
    out[0:52] = ehdr
    out[52:84] = phdr_text
    out[84:116] = phdr_ext
    out[off_text : off_text + len(code_bytes)] = code_bytes
    out[off_ext : off_ext + len(extern_bytes)] = extern_bytes
    out[off_sym : off_sym + len(symtab_bytes)] = symtab_bytes
    out[off_str : off_str + len(strtab)] = strtab
    out[off_shstr : off_shstr + len(shstrtab)] = shstrtab
    for idx, sh in enumerate(shdrs):
        out[off_shdr + idx * 40 : off_shdr + (idx + 1) * 40] = sh

    os.makedirs(os.path.dirname(os.path.abspath(out_elf_path)), exist_ok=True)
    with open(out_elf_path, "wb") as f:
        f.write(out)


def print_summary(parsed):
    h = parsed["header"]
    imps = parsed["imports"]
    resolved = sum(1 for x in imps if x["mangled"])
    print(f"=== E32 SUMMARY: {os.path.basename(parsed['source_e32'])} ({parsed['file_size']} bytes) ===")
    print(f"  UIDs     : 0x{h['uid1']:08X} / 0x{h['uid2']:08X} / 0x{h['uid3']:08X}")
    print(f"  CPU/Flags: cpu=0x{h['cpu']:04X}, flags=0x{h['flags']:08X}, tools=0x{h['tools_version']:08X}")
    print(f"  Code/Text: code_sz=0x{h['code_sz']:X}, text_sz=0x{h['text_sz']:X}, base=0x{h['code_base']:08X}")
    print(f"  Exports  : {len(parsed['exports'])} -> " + ", ".join(f"ord {e['ordinal']} @ 0x{e['va']:08X}" for e in parsed["exports"]))
    print(f"  Imports  : {len(imps)} total across {h['dll_ref_cnt']} DLL blocks ({resolved}/{len(imps)} resolved via Symbian 6.1 SDK)")
    print(f"  Thunks   : {len(parsed['thunks'])} ARM IAT thunks matched")

    by_dll = {}
    for imp in imps:
        by_dll.setdefault(imp["dll"], []).append(imp)
    for dll, items in by_dll.items():
        res_c = sum(1 for x in items if x["mangled"])
        print(f"    {dll:36s}: {len(items):3d} imports ({res_c:3d} resolved)")


def print_comparison(a, b):
    print(f"\n=== COMPARISON: {os.path.basename(a['source_e32'])} vs {os.path.basename(b['source_e32'])} ===")
    ha, hb = a["header"], b["header"]
    print(f"  File size: {a['file_size']} vs {b['file_size']} (delta {a['file_size'] - b['file_size']:+d} bytes)")
    print(f"  Code size: 0x{ha['code_sz']:X} vs 0x{hb['code_sz']:X} (delta {ha['code_sz'] - hb['code_sz']:+d} bytes)")
    print(f"  Text size: 0x{ha['text_sz']:X} vs 0x{hb['text_sz']:X} (delta {ha['text_sz'] - hb['text_sz']:+d} bytes)")
    print(f"  Imports  : {len(a['imports'])} vs {len(b['imports'])}")

    set_a = {(i["dll_stem"], i["ordinal"]): i for i in a["imports"]}
    set_b = {(i["dll_stem"], i["ordinal"]): i for i in b["imports"]}

    only_a = sorted(set(set_a) - set(set_b))
    only_b = sorted(set(set_b) - set(set_a))
    if only_a:
        print(f"\n  Only in {os.path.basename(a['source_e32'])} ({len(only_a)}):")
        for k in only_a:
            i = set_a[k]
            print(f"    + {i['dll_stem']} ord {i['ordinal']:4d}: {i['demangled'] or i['mangled'] or '(unresolved)'}")
    if only_b:
        print(f"\n  Only in {os.path.basename(b['source_e32'])} ({len(only_b)}):")
        for k in only_b:
            i = set_b[k]
            print(f"    - {i['dll_stem']} ord {i['ordinal']:4d}: {i['demangled'] or i['mangled'] or '(unresolved)'}")


def main():
    ap = argparse.ArgumentParser(description="Symbian OS 6.1 E32-to-ELF lifter and ordinal resolver")
    ap.add_argument("e32", help="Path to input E32 file (e.g. sonicn.app)")
    ap.add_argument("--sdk-libs", default=None, help="Path to Symbian 6.1 ARMI .lib directory")
    ap.add_argument("-o", "--out-elf", default=None, help="Output Ghidra-ready ELF path")
    ap.add_argument("--out-map", default=None, help="Output .e32map.json path (default: <out-elf>.e32map.json)")
    ap.add_argument("--compare", default=None, help="Optional second E32 file to diff against")
    ap.add_argument("--dump-imports", action="store_true", help="Print all resolved imports to stdout")
    args = ap.parse_args()

    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sdk_libs = args.sdk_libs or os.path.join(
        repo_root,
        "reference", "ngage_platform", "sdk", "symbian61_s60_12",
        "6.1", "Series60", "Epoc32", "Release", "armi", "urel",
    )

    parsed = parse_e32(args.e32, sdk_libs)
    print_summary(parsed)

    if args.dump_imports:
        print("\n=== ALL IMPORTS ===")
        for imp in parsed["imports"]:
            label = imp["demangled"] or imp["mangled"] or "(unresolved)"
            print(f"  [{imp['iat_index']:3d}] 0x{imp['iat_va']:08X} {imp['dll_stem']:22s} ord {imp['ordinal']:4d} -> {label}")

    if args.out_elf:
        write_elf32(parsed, args.out_elf)
        map_path = args.out_map or (args.out_elf + ".e32map.json")
        out_map = {
            "source_e32": parsed["source_e32"],
            "output_elf": os.path.abspath(args.out_elf),
            "sdk_lib_dir": os.path.abspath(sdk_libs) if os.path.isdir(sdk_libs) else None,
            "header": parsed["header"],
            "va_to_e32_file_offset_formula": parsed["va_to_e32_file_offset_formula"],
            "exports": parsed["exports"],
            "imports": parsed["imports"],
            "thunks": parsed["thunks"],
        }
        with open(map_path, "w", encoding="utf-8") as f:
            json.dump(out_map, f, indent=2)
        print(f"\nWrote ELF : {args.out_elf} ({os.path.getsize(args.out_elf)} bytes)")
        print(f"Wrote map : {map_path} ({os.path.getsize(map_path)} bytes)")

    if args.compare:
        other = parse_e32(args.compare, sdk_libs)
        print_comparison(parsed, other)


if __name__ == "__main__":
    main()
