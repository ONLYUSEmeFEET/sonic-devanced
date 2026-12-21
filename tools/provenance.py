#!/usr/bin/env python3
"""
provenance.py - Shared SHA-256 source verification, header stamping, and audit tool.

Every generated .c/.h asset file in build/gen_assets/ and script-generated table in
src/core/ must carry a standardized PROVENANCE header recording the generator script
and exact SHA-256 hashes of all input source files.

Library API:
  verify(path, manifest) -> str              # verify SHA-256 against manifest, return hex
  verify_and_read(path, manifest) -> (bytes, str)
  sha256_file(path) -> str                   # cached SHA-256 of any repo-relative/abs file
  format_header(generator, sources, notes=None) -> str
  stamp(generated_file, sources, *, generator=None, notes=None) -> None

CLI:
  python tools/provenance.py --audit
"""

from __future__ import annotations

import argparse
import hashlib
import pathlib
import re
import sys
from typing import Dict, Iterable, List, Optional, Sequence, Tuple, Union

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent

MANIFEST_ALIASES: Dict[str, Tuple[pathlib.Path, pathlib.Path]] = {
    "sonicn": (
        REPO_ROOT / "manifests" / "canonical_sonicn_v1.0.14.sha256",
        REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14",
    ),
    "sa1": (
        REPO_ROOT / "manifests" / "canonical_sa1_europe.sha256",
        REPO_ROOT / "reference" / "sonic_advance" / "roms",
    ),
    "bps": (
        REPO_ROOT / "manifests" / "bps_base.sha256",
        REPO_ROOT / "reference" / "ngpc" / "roms",
    ),
}

# Script-generated C/H files tracked under src/core/ in addition to all build/gen_assets/*.{c,h}
TRACKED_GENERATED_FILES: Tuple[str, ...] = (
    "src/core/sn_math.h",
    "src/core/sn_math.c",
    "src/core/sn_player_tables.h",
    "src/core/sn_entity_tables.h",
    "src/core/sn_time_bonus_table.h",
)

PROVENANCE_BEGIN = "/* === PROVENANCE_BEGIN ==="
PROVENANCE_END = " * === PROVENANCE_END === */"

_SOURCE_LINE_RE = re.compile(r"^\s*\*\s*source:\s*(.+?)\s+sha256=([0-9a-fA-F]{64})\s*$")
_GENERATOR_LINE_RE = re.compile(r"^\s*\*\s*generator:\s*(\S+)\s*$")

_SHA_CACHE: Dict[pathlib.Path, str] = {}
_SHA_LF_CACHE: Dict[pathlib.Path, str] = {}
_MANIFEST_CACHE: Dict[pathlib.Path, Dict[str, str]] = {}

# Non-canonical repo text sources whose git checkout line endings (LF vs CRLF)
# may differ between environments; canonical retail binaries are NEVER normalized.
_TEXT_SOURCE_EXTS = frozenset({".json", ".py", ".c", ".h", ".txt", ".csv", ".asm", ".s", ".md"})


def _to_path(p: Union[str, pathlib.Path]) -> pathlib.Path:
    pp = pathlib.Path(p)
    if not pp.is_absolute():
        pp = (REPO_ROOT / pp).resolve()
    else:
        pp = pp.resolve()
    return pp


def repo_rel(p: Union[str, pathlib.Path]) -> str:
    pp = _to_path(p)
    try:
        return pp.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        return pp.as_posix()


def sha256_file(path: Union[str, pathlib.Path]) -> str:
    pp = _to_path(path)
    if pp in _SHA_CACHE:
        return _SHA_CACHE[pp]
    if not pp.is_file():
        raise FileNotFoundError(f"Source file not found for SHA-256: {pp}")
    h = hashlib.sha256()
    with pp.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    digest = h.hexdigest().lower()
    _SHA_CACHE[pp] = digest
    return digest


def sha256_file_lf(path: Union[str, pathlib.Path]) -> str:
    """SHA-256 of a text source file with CRLF normalized to LF (non-canonical text only)."""
    pp = _to_path(path)
    if pp in _SHA_LF_CACHE:
        return _SHA_LF_CACHE[pp]
    if not pp.is_file():
        raise FileNotFoundError(f"Source file not found for SHA-256: {pp}")
    raw = pp.read_bytes().replace(b"\r\n", b"\n")
    digest = hashlib.sha256(raw).hexdigest().lower()
    _SHA_LF_CACHE[pp] = digest
    return digest


def load_manifest(manifest: Union[str, pathlib.Path]) -> Tuple[Dict[str, str], Optional[pathlib.Path]]:
    """Load a .sha256 manifest file (or alias 'sonicn'/'sa1'/'bps'). Returns (rel_map, base_dir)."""
    base_dir: Optional[pathlib.Path] = None
    if isinstance(manifest, str) and manifest in MANIFEST_ALIASES:
        mpath, base_dir = MANIFEST_ALIASES[manifest]
    else:
        mpath = _to_path(manifest)
        for _alias, (mp, bd) in MANIFEST_ALIASES.items():
            if mp.resolve() == mpath:
                base_dir = bd
                break

    if mpath not in _MANIFEST_CACHE:
        if not mpath.is_file():
            raise FileNotFoundError(f"Manifest not found: {mpath}")
        entries: Dict[str, str] = {}
        for line in mpath.read_text(encoding="utf-8").splitlines():
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            parts = s.split(None, 1)
            if len(parts) == 2:
                entries[parts[1].strip().replace("\\", "/")] = parts[0].lower()
        _MANIFEST_CACHE[mpath] = entries
    return _MANIFEST_CACHE[mpath], base_dir


def verify(path: Union[str, pathlib.Path], manifest: Union[str, pathlib.Path]) -> str:
    """
    Verify that `path` exists and its SHA-256 matches `manifest`.
    `manifest` may be 'sa1', 'sonicn', 'bps', or a path to a .sha256 manifest.
    Returns the verified lowercase SHA-256 hex digest.
    """
    pp = _to_path(path)
    if not pp.is_file():
        raise FileNotFoundError(f"Canonical source file missing: {pp}")
    entries, base_dir = load_manifest(manifest)

    rel_key: Optional[str] = None
    if base_dir is not None:
        try:
            cand = pp.relative_to(base_dir.resolve()).as_posix()
            if cand in entries:
                rel_key = cand
        except ValueError:
            pass
    if rel_key is None:
        rel_repo = repo_rel(pp)
        if rel_repo in entries:
            rel_key = rel_repo
        elif pp.name in entries:
            rel_key = pp.name

    if rel_key is None:
        raise KeyError(f"Path '{repo_rel(pp)}' not found in manifest '{manifest}'")

    actual = sha256_file(pp)
    expected = entries[rel_key]
    if actual != expected:
        raise ValueError(
            f"SHA-256 mismatch for {repo_rel(pp)} against {manifest}: "
            f"got {actual}, expected {expected}"
        )
    return actual


def verify_and_read(path: Union[str, pathlib.Path], manifest: Union[str, pathlib.Path]) -> Tuple[bytes, str]:
    """Verify `path` against `manifest` and return (raw_bytes, sha256_hex)."""
    digest = verify(path, manifest)
    return _to_path(path).read_bytes(), digest


def normalize_sources(
    sources: Sequence[Union[str, pathlib.Path, Tuple[Union[str, pathlib.Path], Optional[str]]]]
) -> List[Tuple[str, str]]:
    """Normalize a list of source paths or (path, sha256) pairs into [(repo_rel_path, sha256)]."""
    seen = set()
    out: List[Tuple[str, str]] = []
    for item in sources:
        if isinstance(item, tuple):
            p, digest = item
            rel = repo_rel(p)
            sha = digest.lower() if digest else sha256_file(p)
        else:
            rel = repo_rel(item)
            sha = sha256_file(item)
        if not re.fullmatch(r"[0-9a-f]{64}", sha):
            raise ValueError(f"Invalid SHA-256 '{sha}' for source '{rel}'")
        if (rel, sha) not in seen:
            seen.add((rel, sha))
            out.append((rel, sha))
    return out


def format_header(
    generator: str,
    sources: Sequence[Union[str, pathlib.Path, Tuple[Union[str, pathlib.Path], Optional[str]]]],
    notes: Optional[Sequence[str]] = None,
) -> str:
    """Format a standardized C comment block with source SHA-256 provenance."""
    norm = normalize_sources(sources)
    if not norm:
        raise ValueError("Provenance header requires at least one source file")
    lines = [
        PROVENANCE_BEGIN,
        f" * generator: {generator}",
    ]
    for rel, sha in norm:
        lines.append(f" * source: {rel} sha256={sha}")
    if notes:
        for note in notes:
            lines.append(f" * note: {note}")
    lines.append(PROVENANCE_END)
    return "\n".join(lines) + "\n"


def _strip_existing_provenance(text: str) -> str:
    if text.startswith(PROVENANCE_BEGIN):
        end_idx = text.find(PROVENANCE_END)
        if end_idx != -1:
            after = end_idx + len(PROVENANCE_END)
            while after < len(text) and text[after] in ("\r", "\n"):
                after += 1
            return text[after:]
    return text


def stamp(
    generated_file: Union[str, pathlib.Path],
    sources: Sequence[Union[str, pathlib.Path, Tuple[Union[str, pathlib.Path], Optional[str]]]],
    *,
    generator: Optional[str] = None,
    notes: Optional[Sequence[str]] = None,
) -> None:
    """
    Prepend (or replace) a verified PROVENANCE header block on an existing generated .c/.h file.
    """
    gpath = _to_path(generated_file)
    if not gpath.is_file():
        raise FileNotFoundError(f"Cannot stamp missing generated file: {gpath}")
    gen_name = generator
    if gen_name is None:
        argv0 = pathlib.Path(sys.argv[0]).resolve() if sys.argv and sys.argv[0] else None
        gen_name = repo_rel(argv0) if (argv0 and argv0.is_file()) else "unknown"
    hdr = format_header(gen_name, sources, notes=notes)
    body = _strip_existing_provenance(gpath.read_text(encoding="utf-8"))
    gpath.write_text(hdr + body, encoding="utf-8", newline="\n")


def _all_canonical_index() -> Dict[str, Tuple[str, str]]:
    """Map repo-relative POSIX path -> (manifest_alias, expected_sha256) for all 3 manifests."""
    idx: Dict[str, Tuple[str, str]] = {}
    for alias, (mpath, base_dir) in MANIFEST_ALIASES.items():
        if not mpath.is_file():
            continue
        entries, _ = load_manifest(alias)
        for rel, sha in entries.items():
            full = (base_dir / rel).resolve()
            idx[repo_rel(full)] = (alias, sha)
    return idx


def parse_provenance(path: pathlib.Path) -> Tuple[Optional[str], List[Tuple[str, str]]]:
    text = path.read_text(encoding="utf-8", errors="replace")
    if not text.startswith(PROVENANCE_BEGIN):
        return None, []
    end_idx = text.find(PROVENANCE_END)
    if end_idx == -1:
        return None, []
    block = text[:end_idx]
    generator: Optional[str] = None
    sources: List[Tuple[str, str]] = []
    for line in block.splitlines():
        gm = _GENERATOR_LINE_RE.match(line)
        if gm:
            generator = gm.group(1)
            continue
        sm = _SOURCE_LINE_RE.match(line)
        if sm:
            sources.append((sm.group(1).strip(), sm.group(2).lower()))
    return generator, sources


def iter_audit_targets() -> List[pathlib.Path]:
    targets: List[pathlib.Path] = []
    gen_dir = REPO_ROOT / "build" / "gen_assets"
    if gen_dir.is_dir():
        for p in sorted(gen_dir.iterdir()):
            if p.is_file() and p.suffix.lower() in (".c", ".h"):
                targets.append(p)
    for rel in TRACKED_GENERATED_FILES:
        p = REPO_ROOT / rel
        if p.is_file():
            targets.append(p)
    return targets


def run_audit(extra_paths: Optional[Iterable[pathlib.Path]] = None) -> int:
    targets = list(extra_paths) if extra_paths else iter_audit_targets()
    if not targets:
        print("[FAIL] provenance audit: no generated .c/.h files found to audit.", file=sys.stderr)
        return 1

    canonical = _all_canonical_index()
    failures: List[str] = []
    verified_sources = set()

    for fpath in targets:
        rel_f = repo_rel(fpath)
        gen, sources = parse_provenance(fpath)
        if gen is None:
            failures.append(f"{rel_f}: missing PROVENANCE header block")
            continue
        if not sources:
            failures.append(f"{rel_f}: PROVENANCE header has 0 source SHA-256 entries")
            continue
        for src_rel, stamped_sha in sources:
            src_path = REPO_ROOT / src_rel
            if not src_path.is_file():
                failures.append(f"{rel_f}: missing source file '{src_rel}'")
                continue
            actual_sha = sha256_file(src_path)
            if actual_sha != stamped_sha:
                # Non-canonical tracked text files may be checked out with CRLF on Windows
                # while stamped with LF (or vice versa). Canonical binaries require exact bytes.
                lf_ok = (
                    src_rel not in canonical
                    and src_path.suffix.lower() in _TEXT_SOURCE_EXTS
                    and sha256_file_lf(src_path) == stamped_sha
                )
                if not lf_ok:
                    failures.append(
                        f"{rel_f}: SHA-256 mismatch for '{src_rel}' "
                        f"(stamped {stamped_sha[:12]}..., disk {actual_sha[:12]}...)"
                    )
                    continue
            if src_rel in canonical:
                alias, exp_sha = canonical[src_rel]
                if stamped_sha != exp_sha:
                    failures.append(
                        f"{rel_f}: source '{src_rel}' does not match canonical manifest '{alias}'"
                    )
                    continue
            verified_sources.add(src_rel)

    if failures:
        for msg in failures:
            print(f"[FAIL] {msg}", file=sys.stderr)
        print(
            f"\n[FAIL] provenance audit: {len(failures)} error(s) across {len(targets)} file(s).",
            file=sys.stderr,
        )
        return 1

    print(
        f"[PASS] provenance audit: {len(targets)}/{len(targets)} generated files verified "
        f"({len(verified_sources)} unique source files SHA-256 matched)."
    )
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify source SHA-256 provenance of generated C/H assets.")
    ap.add_argument("--audit", action="store_true", help="Audit all generated .c/.h asset files")
    ap.add_argument("--paths", nargs="*", type=pathlib.Path, default=None, help="Optional subset of files to audit")
    args = ap.parse_args()

    if args.audit or args.paths:
        return run_audit(args.paths)

    ap.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
