#!/usr/bin/env python3
"""Apply the current melonDS launch block to a cached RGDS runtime."""

from pathlib import Path
import re
import sys

launcher = Path(sys.argv[1])
block = Path(__file__).with_name("melonds-launch.inc").read_text()
text = launcher.read_text()
pattern = re.compile(r"^" + re.escape(block.splitlines()[0]) + r"\n.*?^fi\n", re.MULTILINE | re.DOTALL)
text, count = pattern.subn(lambda _: block, text)
if count != 1:
    raise SystemExit("Expected one RGDS melonDS launch block")
launcher.write_text(text)
