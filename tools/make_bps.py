#!/usr/bin/env python3
"""
make_bps.py - Pure-Python stdlib BPS v1 patch encoder and verifier.

Verifies the canonical base ROM against manifests/bps_base.sha256, builds
build/sonic_devanced.bps from the base ROM to build/sonic_devanced.ngc (4 MB),
and optionally (--verify) decodes and asserts exact SHA-256 round-trip match.
"""

from __future__ import annotations

import argparse
import hashlib
import pathlib
import struct
import sys
import zlib
from typing import Tuple


REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_BASE_ROM = REPO_ROOT / "reference" / "ngpc" / "roms" / "Sonic The Hedgehog - Pocket Adventure (World).ngc"
DEFAULT_MANIFEST = REPO_ROOT / "manifests" / "bps_base.sha256"
DEFAULT_TARGET_ROM = REPO_ROOT / "build" / "sonic_devanced.ngc"
DEFAULT_PATCH_PATH = REPO_ROOT / "build" / "sonic_devanced.bps"

BPS_MAGIC = b"BPS1"
ACT_SOURCE_READ = 0
ACT_TARGET_READ = 1
ACT_SOURCE_COPY = 2
ACT_TARGET_COPY = 3


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def crc32_u32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def read_manifest_sha256(manifest_path: pathlib.Path, filename: str) -> str:
    for line in manifest_path.read_text(encoding="utf-8").splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        parts = s.split(None, 1)
        if len(parts) == 2 and parts[1].strip() == filename:
            return parts[0].strip().lower()
    raise ValueError(f"Entry for {filename!r} not found in {manifest_path}")


def vlq_encode(value: int, out: bytearray) -> None:
    if value < 0:
        raise ValueError("VLQ value must be non-negative")
    while True:
        x = value & 0x7F
        value >>= 7
        if value == 0:
            out.append(0x80 | x)
            return
        out.append(x)
        value -= 1


def vlq_decode(data: bytes, pos: int) -> Tuple[int, int]:
    result = 0
    shift = 1
    end = len(data)
    while True:
        if pos >= end:
            raise ValueError("Truncated VLQ in BPS patch")
        x = data[pos]
        pos += 1
        result += (x & 0x7F) * shift
        if x & 0x80:
            return result, pos
        shift <<= 7
        result += shift


def _encode_action(cmd: int, length: int, out: bytearray) -> None:
    vlq_encode(((length - 1) << 2) | cmd, out)


def _encode_signed_delta(delta: int, out: bytearray) -> None:
    neg = 1 if delta < 0 else 0
    mag = -delta if neg else delta
    vlq_encode((mag << 1) | neg, out)


def bps_encode(source: bytes, target: bytes, metadata: bytes = b"") -> bytes:
    """Encode a BPS v1 patch using SourceRead, TargetRead, and RLE TargetCopy."""
    src_len = len(source)
    tgt_len = len(target)
    out = bytearray(BPS_MAGIC)
    vlq_encode(src_len, out)
    vlq_encode(tgt_len, out)
    vlq_encode(len(metadata), out)
    if metadata:
        out.extend(metadata)

    tgt_rel_offset = 0
    lit_buf = bytearray()

    def flush_literals() -> None:
        if lit_buf:
            _encode_action(ACT_TARGET_READ, len(lit_buf), out)
            out.extend(lit_buf)
            lit_buf.clear()

    pos = 0
    min_rle = 8
    while pos < tgt_len:
        # 1. SourceRead run (identical byte at same offset)
        if pos < src_len and source[pos] == target[pos]:
            run = 1
            limit = min(src_len, tgt_len)
            while pos + run < limit and source[pos + run] == target[pos + run]:
                run += 1
            # Prefer SourceRead over literals
            flush_literals()
            _encode_action(ACT_SOURCE_READ, run, out)
            pos += run
            continue

        # 2. Repeated-byte TargetCopy RLE run (collapses large 0xFF/0x00 pads to a few bytes)
        b = target[pos]
        if pos > 0 and target[pos - 1] == b:
            run = 1
            while pos + run < tgt_len and target[pos + run] == b:
                run += 1
            if run >= min_rle:
                flush_literals()
                src_pos = pos - 1
                delta = src_pos - tgt_rel_offset
                _encode_action(ACT_TARGET_COPY, run, out)
                _encode_signed_delta(delta, out)
                tgt_rel_offset = src_pos + run
                pos += run
                continue

        # 3. Literal byte buffered into TargetRead
        lit_buf.append(b)
        pos += 1

    flush_literals()

    src_crc = crc32_u32(source)
    tgt_crc = crc32_u32(target)
    out.extend(struct.pack("<II", src_crc, tgt_crc))
    patch_crc = crc32_u32(out)
    out.extend(struct.pack("<I", patch_crc))
    return bytes(out)


def bps_decode(source: bytes, patch: bytes) -> bytes:
    """Decode and verify a BPS v1 patch against source bytes."""
    if len(patch) < 16 or patch[:4] != BPS_MAGIC:
        raise ValueError("Invalid BPS1 header")

    expected_patch_crc = struct.unpack_from("<I", patch, len(patch) - 4)[0]
    actual_patch_crc = crc32_u32(patch[:-4])
    if actual_patch_crc != expected_patch_crc:
        raise ValueError(
            f"Patch CRC32 mismatch: got 0x{actual_patch_crc:08X}, expected 0x{expected_patch_crc:08X}"
        )

    src_crc_exp, tgt_crc_exp = struct.unpack_from("<II", patch, len(patch) - 12)
    src_crc_act = crc32_u32(source)
    if src_crc_act != src_crc_exp:
        raise ValueError(
            f"Source CRC32 mismatch: got 0x{src_crc_act:08X}, expected 0x{src_crc_exp:08X}"
        )

    action_end = len(patch) - 12
    pos = 4
    src_size, pos = vlq_decode(patch, pos)
    tgt_size, pos = vlq_decode(patch, pos)
    meta_size, pos = vlq_decode(patch, pos)
    if src_size != len(source):
        raise ValueError(f"Source size mismatch: got {len(source)}, patch expects {src_size}")
    pos += meta_size
    if pos > action_end:
        raise ValueError("Truncated BPS metadata")

    target = bytearray(tgt_size)
    out_off = 0
    src_rel = 0
    tgt_rel = 0

    while pos < action_end:
        data, pos = vlq_decode(patch, pos)
        cmd = data & 3
        length = (data >> 2) + 1
        if out_off + length > tgt_size:
            raise ValueError("BPS action writes past target end")

        if cmd == ACT_SOURCE_READ:
            if out_off + length > src_size:
                raise ValueError("SourceRead exceeds source length")
            target[out_off : out_off + length] = source[out_off : out_off + length]
            out_off += length
        elif cmd == ACT_TARGET_READ:
            if pos + length > action_end:
                raise ValueError("TargetRead exceeds patch stream")
            target[out_off : out_off + length] = patch[pos : pos + length]
            pos += length
            out_off += length
        elif cmd == ACT_SOURCE_COPY:
            d, pos = vlq_decode(patch, pos)
            delta = (d >> 1) * (-1 if (d & 1) else 1)
            src_rel += delta
            if src_rel < 0 or src_rel + length > src_size:
                raise ValueError("SourceCopy out of bounds")
            target[out_off : out_off + length] = source[src_rel : src_rel + length]
            src_rel += length
            out_off += length
        elif cmd == ACT_TARGET_COPY:
            d, pos = vlq_decode(patch, pos)
            delta = (d >> 1) * (-1 if (d & 1) else 1)
            tgt_rel += delta
            if tgt_rel < 0 or tgt_rel >= out_off:
                raise ValueError("TargetCopy out of bounds")
            for _ in range(length):
                target[out_off] = target[tgt_rel]
                out_off += 1
                tgt_rel += 1

    if out_off != tgt_size:
        raise ValueError(f"Decoded target truncated: wrote {out_off}, expected {tgt_size}")

    tgt_bytes = bytes(target)
    tgt_crc_act = crc32_u32(tgt_bytes)
    if tgt_crc_act != tgt_crc_exp:
        raise ValueError(
            f"Target CRC32 mismatch: got 0x{tgt_crc_act:08X}, expected 0x{tgt_crc_exp:08X}"
        )
    return tgt_bytes


def main() -> int:
    ap = argparse.ArgumentParser(description="Create and verify BPS v1 patch for Sonic Devanced.")
    ap.add_argument("--base", type=pathlib.Path, default=DEFAULT_BASE_ROM, help="Canonical base ROM path")
    ap.add_argument("--manifest", type=pathlib.Path, default=DEFAULT_MANIFEST, help="Base ROM SHA-256 manifest")
    ap.add_argument("--target", type=pathlib.Path, default=DEFAULT_TARGET_ROM, help="Target built ROM path")
    ap.add_argument("--out", type=pathlib.Path, default=DEFAULT_PATCH_PATH, help="Output .bps path")
    ap.add_argument("--verify", action="store_true", help="Decode patch and verify target SHA-256 round-trip")
    args = ap.parse_args()

    if not args.base.is_file():
        print(f"[FAIL] Base ROM not found: {args.base}", file=sys.stderr)
        return 1
    if not args.manifest.is_file():
        print(f"[FAIL] Manifest not found: {args.manifest}", file=sys.stderr)
        return 1
    if not args.target.is_file():
        print(f"[FAIL] Target ROM not found: {args.target}", file=sys.stderr)
        return 1

    expected_base_sha = read_manifest_sha256(args.manifest, args.base.name)
    base_bytes = args.base.read_bytes()
    actual_base_sha = sha256_hex(base_bytes)
    if actual_base_sha != expected_base_sha:
        print(
            f"[FAIL] Base ROM SHA-256 mismatch: got {actual_base_sha}, expected {expected_base_sha}",
            file=sys.stderr,
        )
        return 1

    target_bytes = args.target.read_bytes()
    target_sha = sha256_hex(target_bytes)

    patch_bytes = bps_encode(base_bytes, target_bytes)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(patch_bytes)

    print(f"[OK] Base ROM verified: {args.base.name} ({len(base_bytes):,d} B, SHA-256 {actual_base_sha})")
    print(f"[OK] Target ROM:        {args.target} ({len(target_bytes):,d} B, SHA-256 {target_sha})")
    print(f"[OK] Wrote BPS patch:   {args.out} ({len(patch_bytes):,d} B)")

    if args.verify:
        roundtrip_bytes = bps_decode(base_bytes, args.out.read_bytes())
        roundtrip_sha = sha256_hex(roundtrip_bytes)
        if roundtrip_sha != target_sha:
            print(
                f"[FAIL] BPS round-trip SHA-256 mismatch: got {roundtrip_sha}, expected {target_sha}",
                file=sys.stderr,
            )
            return 1
        print(f"[PASS] BPS v1 verify OK: round-trip SHA-256 matches target ({roundtrip_sha})")

    return 0


if __name__ == "__main__":
    sys.exit(main())
