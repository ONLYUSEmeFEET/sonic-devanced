#!/usr/bin/env python3
"""
retail_manifest.py - Generate or verify SHA-256 manifest for canonical SonicN v1.0.14 files.

Usage:
  python tools/retail_manifest.py               # verify against manifests/canonical_sonicn_v1.0.14.sha256
  python tools/retail_manifest.py --generate    # regenerate manifest from reference/sonicn/retail_v1.0.14
"""

import argparse
import hashlib
import os
import sys


REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_BASE = os.path.join(REPO_ROOT, "reference", "sonicn", "retail_v1.0.14")
DEFAULT_MANIFEST = os.path.join(REPO_ROOT, "manifests", "canonical_sonicn_v1.0.14.sha256")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def generate_manifest(base_dir, manifest_path):
    if not os.path.isdir(base_dir):
        print(f"ERROR: retail directory not found: {base_dir}", file=sys.stderr)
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
        f.write("# Canonical SonicN (Nokia N-Gage Retail v1.0.14) SHA-256 Manifest\n")
        f.write("# Format: <sha256>  <relative_path>\n")
        for digest, _size, rel in entries:
            f.write(f"{digest}  {rel}\n")
    print(f"Wrote {len(entries)} entries to {manifest_path}")
    return 0


def verify_manifest(base_dir, manifest_path):
    if not os.path.isfile(manifest_path):
        print(f"ERROR: manifest not found: {manifest_path}", file=sys.stderr)
        return 2
    if not os.path.isdir(base_dir):
        print(f"ERROR: retail directory not found: {base_dir}", file=sys.stderr)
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
                print(f"MISSING : {rel}")
                missing += 1
                continue
            actual = sha256_file(full)
            if actual != expected:
                print(f"MISMATCH: {rel} (expected {expected[:16]}..., got {actual[:16]}...)")
                bad += 1
            else:
                ok += 1
    total = ok + bad + missing
    print(f"Manifest verify: {ok}/{total} OK, {bad} mismatched, {missing} missing")
    return 0 if (bad == 0 and missing == 0 and total > 0) else 1


def main():
    ap = argparse.ArgumentParser(description="SonicN v1.0.14 canonical SHA-256 manifest tool")
    ap.add_argument("--base", default=DEFAULT_BASE, help="Path to retail_v1.0.14 directory")
    ap.add_argument("--manifest", default=DEFAULT_MANIFEST, help="Path to .sha256 manifest file")
    ap.add_argument("--generate", action="store_true", help="Generate manifest instead of verifying")
    args = ap.parse_args()
    if args.generate:
        return generate_manifest(args.base, args.manifest)
    return verify_manifest(args.base, args.manifest)


if __name__ == "__main__":
    sys.exit(main())
