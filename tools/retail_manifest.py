#!/usr/bin/env python3
"""
retail_manifest.py - Generate or verify SHA-256 manifests for canonical reference files.

Manifests verified by default (no --base/--manifest overrides):
  sonicn : SonicN (Nokia N-Gage Retail v1.0.14) in reference/sonicn/retail_v1.0.14
  sa1    : Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba in reference/sonic_advance/roms
  bps    : Sonic The Hedgehog - Pocket Adventure (World).ngc in reference/ngpc/roms

Usage:
  python tools/retail_manifest.py                 # verify all 3 canonical manifests
  python tools/retail_manifest.py --require sa1   # verify all 3, fail with SA1 instructions if missing/mismatched
  python tools/retail_manifest.py --generate --base DIR --manifest FILE
"""

import argparse
import hashlib
import os
import sys


REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_BASE = os.path.join(REPO_ROOT, "reference", "sonicn", "retail_v1.0.14")
DEFAULT_MANIFEST = os.path.join(REPO_ROOT, "manifests", "canonical_sonicn_v1.0.14.sha256")

SA1_EXPECTED_REL = "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
SA1_EXPECTED_SHA1 = "eb00f101af23d728075ac2117e27ecd8a4b4c3e9"
SA1_EXPECTED_SHA256 = "a57c8c1a3e19a65baadc4a2fb4aa669e5ef462153ae9536634adbe6e03154b08"

MANIFESTS = (
    {
        "key": "sonicn",
        "label": "SonicN v1.0.14",
        "base": os.path.join(REPO_ROOT, "reference", "sonicn", "retail_v1.0.14"),
        "manifest": os.path.join(REPO_ROOT, "manifests", "canonical_sonicn_v1.0.14.sha256"),
        "sha1_checks": {},
    },
    {
        "key": "sa1",
        "label": "Sonic Advance (Europe) GBA",
        "base": os.path.join(REPO_ROOT, "reference", "sonic_advance", "roms"),
        "manifest": os.path.join(REPO_ROOT, "manifests", "canonical_sa1_europe.sha256"),
        "sha1_checks": {SA1_EXPECTED_REL: SA1_EXPECTED_SHA1},
    },
    {
        "key": "bps",
        "label": "Pocket Adventure BPS Base",
        "base": os.path.join(REPO_ROOT, "reference", "ngpc", "roms"),
        "manifest": os.path.join(REPO_ROOT, "manifests", "bps_base.sha256"),
        "sha1_checks": {},
    },
)


def hash_file(path, algo):
    h = hashlib.new(algo)
    with open(path, "rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def sha256_file(path):
    return hash_file(path, "sha256")


def print_sa1_instructions(base_dir):
    expected_path = os.path.join(base_dir, SA1_EXPECTED_REL)
    print(
        "\nSA1 Oracle ROM required:\n"
        f"  Path   : {expected_path}\n"
        "  Header : SONIC ADVANC / ASOP (8,388,608 bytes)\n"
        f"  SHA-1  : {SA1_EXPECTED_SHA1} (matches sa2-main/sa1.sha1)\n"
        f"  SHA-256: {SA1_EXPECTED_SHA256}\n"
        "Supply the matching Europe ROM dump locally (never commit ROMs to git).",
        file=sys.stderr,
    )


def generate_manifest(base_dir, manifest_path):
    if not os.path.isdir(base_dir):
        print(f"ERROR: directory not found: {base_dir}", file=sys.stderr)
        return 2
    entries = []
    for root, dirs, files in os.walk(base_dir):
        dirs.sort()
        for fn in sorted(files):
            full = os.path.join(root, fn)
            rel = os.path.relpath(full, base_dir).replace("\\", "/")
            digest = sha256_file(full)
            size = os.path.getsize(full)
            entries.append((digest, size, rel))
    os.makedirs(os.path.dirname(manifest_path), exist_ok=True)
    with open(manifest_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Canonical SHA-256 Manifest\n")
        f.write("# Format: <sha256>  <relative_path>\n")
        for digest, _size, rel in entries:
            f.write(f"{digest}  {rel}\n")
    print(f"Wrote {len(entries)} entries to {manifest_path}")
    return 0


def verify_manifest(base_dir, manifest_path, label=None, sha1_checks=None):
    prefix = f"[{label}] " if label else ""
    if not os.path.isfile(manifest_path):
        print(f"{prefix}ERROR: manifest not found: {manifest_path}", file=sys.stderr)
        return 2
    if not os.path.isdir(base_dir):
        print(f"{prefix}ERROR: directory not found: {base_dir}", file=sys.stderr)
        return 2
    ok = 0
    bad = 0
    missing = 0
    with open(manifest_path, "r", encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            parts = s.split(None, 1)
            if len(parts) != 2:
                continue
            expected, rel = parts[0].lower(), parts[1].strip()
            full = os.path.join(base_dir, rel.replace("/", os.sep))
            if not os.path.isfile(full):
                print(f"{prefix}MISSING : {rel}")
                missing += 1
                continue
            actual = sha256_file(full)
            if actual != expected:
                print(f"{prefix}MISMATCH: {rel} (expected {expected[:16]}..., got {actual[:16]}...)")
                bad += 1
                continue
            if sha1_checks and rel in sha1_checks:
                expected_sha1 = sha1_checks[rel].lower()
                actual_sha1 = hash_file(full, "sha1")
                if actual_sha1 != expected_sha1:
                    print(f"{prefix}SHA1 MISMATCH: {rel} (expected {expected_sha1}, got {actual_sha1})")
                    bad += 1
                    continue
            ok += 1
    total = ok + bad + missing
    print(f"{prefix}Manifest verify: {ok}/{total} OK, {bad} mismatched, {missing} missing")
    return 0 if (bad == 0 and missing == 0 and total > 0) else 1


def main():
    ap = argparse.ArgumentParser(description="Canonical SHA-256 manifest verifier for Sonic Devanced")
    ap.add_argument("--base", default=None, help="Override base directory (single-manifest mode)")
    ap.add_argument("--manifest", default=None, help="Override .sha256 manifest path (single-manifest mode)")
    ap.add_argument(
        "--require",
        choices=["sonicn", "sa1", "bps", "all"],
        default="all",
        help="Require specific manifest(s) with detailed remediation on failure (default: verify all 3)",
    )
    ap.add_argument("--generate", action="store_true", help="Generate manifest instead of verifying")
    args = ap.parse_args()

    if args.generate:
        base_dir = args.base if args.base is not None else DEFAULT_BASE
        manifest_path = args.manifest if args.manifest is not None else DEFAULT_MANIFEST
        return generate_manifest(base_dir, manifest_path)

    if args.base is not None or args.manifest is not None:
        base_dir = args.base if args.base is not None else DEFAULT_BASE
        manifest_path = args.manifest if args.manifest is not None else DEFAULT_MANIFEST
        return verify_manifest(base_dir, manifest_path)

    passed = 0
    total = len(MANIFESTS)
    sa1_failed = False
    for entry in MANIFESTS:
        rc = verify_manifest(
            entry["base"],
            entry["manifest"],
            label=entry["label"],
            sha1_checks=entry["sha1_checks"],
        )
        if rc == 0:
            passed += 1
        elif entry["key"] == "sa1":
            sa1_failed = True

    if sa1_failed and args.require in ("sa1", "all"):
        for entry in MANIFESTS:
            if entry["key"] == "sa1":
                print_sa1_instructions(entry["base"])

    print(f"Manifests summary: {passed}/{total} OK")
    return 0 if passed == total else 1


if __name__ == "__main__":
    sys.exit(main())
