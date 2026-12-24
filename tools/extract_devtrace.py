#!/usr/bin/env python3
"""
extract_devtrace.py - Extract SNTR v1 device traces (.devtrace) from a 4 MB
NGPC emulator flash save (.sav / .ngf / .fla) written by SN_TRACE_BUILD.

Chip 1 trace buffer starts at file offset 0x330000 (mapped at 0x930000 on NGPC,
above Zone 7 f_const2 data at 0x800000..0x8CA700).
Header at TRACE_CHIP1_BASE + 0x00:
  0x00..0x03 : "SNTD"
  0x04..0x05 : version (u16 LE, 1=fixed 120B records, 2=compact variable-slot records)
  0x06..0x07 : case_count (u16 LE)
  0x08..0x0B : total_bytes (u32 LE)
  0x0C..0x0F : "DONE"
Directory entries at Chip 1 + 0x10 + i * 32:
  0x00..0x17 : name (ASCII, NUL-padded)
  0x18..0x1B : flash_off (u32 LE, relative to Chip 1)
  0x1C..0x1F : byte_len (u32 LE)
"""

from __future__ import annotations

import argparse
import pathlib
import struct
import sys

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools" / "gba_oracle"))
import trace_format as tf  # noqa: E402

CHIP1_FILE_OFF = 0x330000
HDR_SIZE = 24
FIXED_BYTES = 46
MAX_OBJ_SLOTS = 8
REC_SIZE = tf.RECORD_SIZE
HASH_OFF = tf.HASH_OFFSET


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= (b << 8) & 0xFFFF
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def main() -> int:
    ap = argparse.ArgumentParser(description="Extract .devtrace SNTR v1 files from a 4 MB NGPC flash save.")
    ap.add_argument("--sav", required=True, type=pathlib.Path, help="Path to 4 MB emulator .sav / .ngf / .fla file")
    ap.add_argument("--out", required=True, type=pathlib.Path, help="Output directory for .devtrace files")
    ap.add_argument("--keep-existing", action="store_true", help="Keep existing .devtrace files (used by multi-batch runs)")
    args = ap.parse_args()

    if not args.sav.is_file():
        print(f"[FAIL] Save file not found: {args.sav}", file=sys.stderr)
        return 2

    data = args.sav.read_bytes()
    if len(data) < CHIP1_FILE_OFF + 4096:
        print(f"[FAIL] Save file too small ({len(data)} B); expected >= 4 MB dual-chip image", file=sys.stderr)
        return 2

    c1 = data[CHIP1_FILE_OFF:]
    magic = c1[0:4]
    if magic != b"SNTD":
        print(f"[FAIL] Missing SNTD header at Chip 1 offset 0x{CHIP1_FILE_OFF:X} (got {magic!r})", file=sys.stderr)
        return 3

    ver, case_count, total_bytes = struct.unpack_from("<HHI", c1, 4)
    marker = c1[12:16]
    if ver not in (1, 2) or marker != b"DONE":
        print(f"[FAIL] SNTD incomplete/bad header: ver={ver}, cases={case_count}, marker={marker!r}", file=sys.stderr)
        return 3

    args.out.mkdir(parents=True, exist_ok=True)
    # Remove stale .devtrace files on batch 0 / single-batch runs so corpus counts stay honest
    if not args.keep_existing:
        for stale in args.out.glob("*.devtrace"):
            stale.unlink()

    extracted = 0
    bad_tags = 0
    bad_hashes = 0
    for i in range(case_count):
        eo = 16 + i * 32
        raw_name = c1[eo : eo + 24].split(b"\x00", 1)[0]
        name = raw_name.decode("ascii", errors="replace")
        off, length = struct.unpack_from("<II", c1, eo + 24)
        if not name or off < 4096 or off + length > len(c1):
            print(f"[FAIL] Invalid dir entry {i}: name={name!r} off=0x{off:X} len={length}", file=sys.stderr)
            return 1
        raw_blob = c1[off : off + length]
        if len(raw_blob) < HDR_SIZE:
            print(f"[FAIL] Invalid trace size for {name}: {len(raw_blob)} B", file=sys.stderr)
            return 1

        if ver == 1:
            if (len(raw_blob) - HDR_SIZE) % REC_SIZE != 0:
                print(f"[FAIL] Invalid SNTD v1 trace size for {name}: {len(raw_blob)} B", file=sys.stderr)
                return 1
            blob = bytearray(raw_blob)
            frame_count = (len(blob) - HDR_SIZE) // REC_SIZE
            for fi in range(frame_count):
                ro = HDR_SIZE + fi * REC_SIZE
                payload = bytes(blob[ro : ro + HASH_OFF])
                tag = bytes(blob[ro + HASH_OFF : ro + REC_SIZE])
                rec_frame = struct.unpack_from("<I", payload, 0)[0] & 0xFFFF
                exp_crc = crc16_ccitt(payload)
                got_m0 = tag[0:2]
                got_crc, got_frame = struct.unpack_from("<HH", tag, 2)
                got_m1 = tag[6:8]
                if got_m0 != b"DV" or got_m1 != b"OK" or got_crc != exp_crc or got_frame != rec_frame:
                    print(
                        f"[FAIL] Device integrity tag mismatch in {name} frame {fi}: "
                        f"m0={got_m0!r} m1={got_m1!r} crc=0x{got_crc:04X}(exp 0x{exp_crc:04X}) "
                        f"fr={got_frame}(exp {rec_frame})",
                        file=sys.stderr,
                    )
                    bad_tags += 1
                else:
                    struct.pack_into("<Q", blob, ro + HASH_OFF, tf.fnv1a_64(payload))
        else:
            # SNTD v2: compact variable-slot records expanded to canonical 120B SNTR v1
            frame_count = struct.unpack_from("<I", raw_blob, 12)[0]
            blob = bytearray(raw_blob[:HDR_SIZE])
            pos = HDR_SIZE
            for fi in range(frame_count):
                if pos + FIXED_BYTES + 8 > len(raw_blob):
                    print(f"[FAIL] Truncated SNTD v2 record in {name} frame {fi}", file=sys.stderr)
                    return 1
                fixed = raw_blob[pos : pos + FIXED_BYTES]
                active_objs = struct.unpack_from("<H", fixed, 38)[0]
                stored = min(active_objs, MAX_OBJ_SLOTS)
                slot_bytes = stored * 8
                if pos + FIXED_BYTES + slot_bytes + 8 > len(raw_blob):
                    print(f"[FAIL] Truncated SNTD v2 slots in {name} frame {fi}", file=sys.stderr)
                    return 1
                slots = raw_blob[pos + FIXED_BYTES : pos + FIXED_BYTES + slot_bytes]
                tag = raw_blob[pos + FIXED_BYTES + slot_bytes : pos + FIXED_BYTES + slot_bytes + 8]
                pos += FIXED_BYTES + slot_bytes + 8
                payload = fixed + slots + (b"\x00" * (HASH_OFF - FIXED_BYTES - slot_bytes))
                rec_frame = struct.unpack_from("<I", payload, 0)[0] & 0xFFFF
                exp_crc = crc16_ccitt(payload)
                got_m0 = tag[0:2]
                got_crc, got_frame = struct.unpack_from("<HH", tag, 2)
                got_m1 = tag[6:8]
                if got_m0 != b"DV" or got_m1 != b"OK" or got_crc != exp_crc or got_frame != rec_frame:
                    print(
                        f"[FAIL] Device integrity tag mismatch in {name} frame {fi}: "
                        f"m0={got_m0!r} m1={got_m1!r} crc=0x{got_crc:04X}(exp 0x{exp_crc:04X}) "
                        f"fr={got_frame}(exp {rec_frame})",
                        file=sys.stderr,
                    )
                    bad_tags += 1
                    blob.extend(payload)
                    blob.extend(b"\x00" * 8)
                else:
                    blob.extend(payload)
                    blob.extend(struct.pack("<Q", tf.fnv1a_64(payload)))
            if pos != len(raw_blob):
                print(
                    f"[FAIL] Trailing bytes in SNTD v2 trace {name}: consumed {pos}, len {len(raw_blob)}",
                    file=sys.stderr,
                )
                return 1

        out_path = args.out / f"{name}.devtrace"
        out_path.write_bytes(blob)

        # Validate SNTR header and every record's canonical 64-bit FNV-1a hash
        tf_obj, bad_idx = tf.read_trace(out_path)
        if bad_idx:
            for bf in bad_idx:
                print(f"[FAIL] Hash mismatch in {out_path.name} frame {bf}", file=sys.stderr)
            bad_hashes += len(bad_idx)
        print(f"[OK] Extracted {out_path.name}: act={tf_obj.act_id} frames={len(tf_obj.frames)} src={tf_obj.source_name}")
        extracted += 1

    print(
        f"[extract_devtrace] {extracted}/{case_count} traces extracted ({total_bytes:,d} B), "
        f"bad_tags={bad_tags}, bad_hashes={bad_hashes}"
    )
    return 1 if (bad_tags > 0 or bad_hashes > 0 or extracted != case_count) else 0


if __name__ == "__main__":
    raise SystemExit(main())
