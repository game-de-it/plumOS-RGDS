#!/usr/bin/env python3
"""Select the two-panel ARMHF DraStic runner for the RGDS runtime."""
from pathlib import Path
import sys

launcher = Path(sys.argv[1]) / "bin/plumos-standalone-launch"
text = launcher.read_text()
anchors = {
    'runner="$runtime/runner"': (2, 'runner="$runtime/runner-rgds"'),
    '    runtime="$drastic_scratch/root"\n': (1, '''    runtime="$drastic_scratch/root"
    # Layout 4 makes the NDS driver publish both source surfaces.
    # The runner places them on DSI-1 and DSI-2.
    printf '%s\\n' '{"layout_sel_mode":4,"layout_alt_mode":4,"pen_speed":10,"auto_savestate":0,"fast_forward":6}' \\
        >"$runtime/res/nds.cfg"
'''),
}
for original, (count, updated) in anchors.items():
    if text.count(original) != count:
        raise ValueError(f"Missing ARMHF DraStic anchor: {original!r}")
    text = text.replace(original, updated)
launcher.write_text(text)
