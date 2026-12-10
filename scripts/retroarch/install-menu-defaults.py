#!/usr/bin/env python3
"""Apply the shared RetroArch menu defaults to the staged RGDS factory config."""

from pathlib import Path
import sys


factory = Path(sys.argv[1]) / "factory-defaults/retroarch/retroarch-rgds.cfg"
defaults = Path(__file__).with_name("menu-defaults.cfg").read_text()
managed_keys = {line.split("=", 1)[0].strip() for line in defaults.splitlines()
                if "=" in line and not line.lstrip().startswith("#")}
lines = [line for line in factory.read_text().splitlines()
         if line.split("=", 1)[0].strip() not in managed_keys]
lines = [line for line in lines if line != defaults.splitlines()[0]]
factory.write_text("\n".join(lines).rstrip() + "\n\n" + defaults)
