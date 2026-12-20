# Sonic Devanced Divergence Register

This document is the public record of every intentional difference between Sonic Devanced on Neo Geo Pocket Color (NGPC) and the primary simulation oracle, unmodified GBA **Sonic Advance (Europe) (En,Ja,Fr,De,Es)** (`ASOP`, SHA-1 `eb00f101af23d728075ac2117e27ecd8a4b4c3e9`).

## Tiers

- **Tier A:** GBA Sonic Advance (Europe `ASOP`) retail oracle. Simulation matches frame for frame.
- **Tier B:** `sa2-main` decompilation specification.
- **Tier C:** Original design (opt-in or explicitly approved for NGPC).

## Split Rule

Simulation stays tied to the GBA SA1 oracle. Presentation may be lightened to fit NGPC hardware limits (screen size, tile budget, 3-color palettes, and T6W28 PSG audio), and every reduction is logged in this register.

## Register

| ID | Feature | Tier | Sim source | Presentation reductions | Status | Verified by |
|---|---|---|---|---|---|---|
| DV-001 | Special stages replaced by act-end ring check: >= 50 rings at the goal post, non-boss acts only, max one emerald per act, awarded in sequence. SA1 special-stage entry objects removed from layouts | C | Original design | n/a | Planned | Unit test plus device trace |
| DV-002 | Display: 160x120 LetterBox window derived from virtual 240x160 camera | C | GBA camera (Tier A) | View cropped to 160x120 | Implemented | Trace diff (camera) |
| DV-003 | Menus: SonicN flow, NGPC-drawn | B/C | SonicN flow | Lightened layout and font | Planned | Flow test |
| DV-004 | Tiny Chao Garden via `tcg_ngpc` module | A (TCG GBA) | `tcg_ngpc` | Owned by `tcg_ngpc` | Deferred P5 | `tcg_ngpc` gates |
| DV-005 | Character Select: Tails/Knuckles/Amy locked | C | n/a | Locked slots | Planned | Flow test |
| DV-006 | Audio: T6W28 arrangements of SA1 songs | A data / C mix | Hashed m4a extraction | 3 squares + noise | Planned | Hash plus mix JSON |
| DV-007 | Palettes: K2GE 3-color conversion | A data / C overrides | Hashed palettes | Overrides JSON | Planned | Converter output hash |
| DV-008+ | One row per cutscene and set piece, added when built | A sim | GBA trace | Frame and layer counts logged | Future | Trace diff |
| DV-009 | English-only text extracted from the multi-language Europe ROM | C | n/a | 4 languages omitted | Planned | Extractor manifest |
