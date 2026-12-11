#!/usr/bin/env python3
"""Keep the user's RetroArch hotkey modifier and menu bindings at launch."""

from pathlib import Path
import re
import sys


launcher = Path(sys.argv[1]) / "bin/plumos-retroarch-launch"
text = launcher.read_text()
block = re.compile(r"(?m)^cat >>\"\$append_config\" <<'RGDS_INPUT'\n(.*?)^RGDS_INPUT$", re.S)
managed = {"input_enable_hotkey", "input_enable_hotkey_btn", "input_menu_toggle_btn"}


def preserve_hotkeys(match):
    old = match.group(1)
    new = "".join(line for line in old.splitlines(keepends=True)
                  if line.split("=", 1)[0].strip() not in managed)
    return match.group().replace(old, new, 1)


text, count = block.subn(preserve_hotkeys, text)
if count != 1:
    raise ValueError(f"Expected one RG DS session input block in {launcher}")
launcher.write_text(text)
