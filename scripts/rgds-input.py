#!/usr/bin/env python3
"""Map the GPIO codes from the stock RG DS DTB to plumOS actions."""
from pathlib import Path
import re
import sys

root = Path(sys.argv[1])
p = root / "plat_linux.c"
source = p.read_text()
start = source.index("static const struct in_default_bind in_v90s_evdev_defbinds[]")
end = source.index("static const struct in_pdata in_v90s_evdev_platform_data", start)
mapping = {
    "BTN_EAST": "BTN_SOUTH", "BTN_SOUTH": "BTN_EAST",
    "BTN_NORTH": "BTN_NORTH", "BTN_WEST": "BTN_C",
    "BTN_TL": "BTN_WEST", "BTN_TR": "BTN_Z",
    "BTN_TL2": "BTN_SELECT", "BTN_TR2": "BTN_START",
    "BTN_SELECT": "BTN_TL", "BTN_START": "BTN_TR",
    "BTN_THUMBL": "BTN_TR2", "BTN_THUMBR": "BTN_MODE",
    "BTN_MODE": "BTN_TL2",
}
section = re.sub(r"/\* Bubble labels:[^\n]+\*/", "/* Anbernic RG DS GPIO buttons. */", source[start:end])
section = re.sub(
    r"(\{\s*)(BTN_[A-Z0-9_]+)(?=,)",
    lambda match: match[1] + mapping.get(match[2], match[2]),
    section,
)
p.write_text(source[:start] + section + source[end:])
