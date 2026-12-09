#!/usr/bin/env python3
"""Match the localized System Update help to the RGDS package layout."""

from pathlib import Path
import re
import sys


lang_dir = Path(sys.argv[1]) / "share/frontend/lang"
pattern = re.compile(r"^settings\.item\.system_update\.help[12]=.*$", re.MULTILINE)


def update_help(match):
    return (match[0].replace("RK3566", "RGDS")
            .replace("/storage/user/updates", "/storage/user/Updates"))


files = sorted(lang_dir.glob("*.lang"))
if not files:
    raise SystemExit(f"No frontend language files in {lang_dir}")
for path in files:
    original = path.read_text()
    updated, count = pattern.subn(update_help, original)
    if count != 2:
        raise SystemExit(f"Expected two System Update help entries in {path.name}, found {count}")
    if updated != original:
        path.write_text(updated)
