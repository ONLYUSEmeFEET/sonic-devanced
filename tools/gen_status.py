#!/usr/bin/env python3
"""
gen_status.py - Generate docs/REIMPL_STATUS.md from @va / @status tags in src/reimpl/*.c
"""

import os
import re
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REIMPL_DIR = os.path.join(REPO_ROOT, "src", "reimpl")
OUT_PATH = os.path.join(REPO_ROOT, "docs", "REIMPL_STATUS.md")


def main():
    entries = []
    if os.path.isdir(REIMPL_DIR):
        for fn in sorted(os.listdir(REIMPL_DIR)):
            if not fn.endswith(".c"):
                continue
            path = os.path.join(REIMPL_DIR, fn)
            txt = open(path, "r", encoding="utf-8").read()
            for m in re.finditer(
                r"@va\s+(0x[0-9A-Fa-f]+)\s*\n\s*\*\s*@name\s+(\S+)\s*\n\s*\*\s*@status\s+([^\n]+)",
                txt,
            ):
                entries.append((int(m.group(1), 16), m.group(1), m.group(2), fn, m.group(3).strip()))
    entries.sort(key=lambda x: x[0])

    lines = [
        "# SonicN Retail v1.0.14 Reimplementation Status",
        "",
        "Generated strictly by `tools/gen_status.py` from `@va` / `@name` / `@status` annotations in `src/reimpl/*.c`.",
        "",
        f"Total registered lifted functions: **{len(entries)}**",
        "",
        "| Retail VA | Function | Module | Verification Status |",
        "|---|---|---|---|",
    ]
    for _v, va_s, name, mod, st in entries:
        lines.append(f"| `{va_s}` | `{name}` | `src/reimpl/{mod}` | `{st}` |")
    lines.append("")

    with open(OUT_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"Wrote {OUT_PATH} ({len(entries)} functions)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
