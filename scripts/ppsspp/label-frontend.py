#!/usr/bin/env python3
"""Keep the PSP version and renderer visible in the FE core selector."""

from pathlib import Path
import sys

source = Path(sys.argv[1])
old = '''    if (strcmp(value, "ppsspp") == 0) value = "PPSSPP-MALISX2";
    if (strcmp(value, "ppsspp-gles") == 0) value = "PPSSPP-OpenGL ES";'''
new = '''    if (strcmp(value, "ppsspp20") == 0) value = "PPSSPP 2.0 MaliSX2";
    if (strcmp(value, "ppsspp20-gles") == 0) value = "PPSSPP 2.0 OpenGL ES";
    if (strcmp(value, "ppsspp") == 0) value = "PPSSPP 1.20.4 MaliSX2";
    if (strcmp(value, "ppsspp-gles") == 0) value = "PPSSPP 1.20.4 OpenGL ES";'''

for name in ("plumos_controller_ui.c", "plumos_text_ui.c"):
    path = source / name
    text = path.read_text()
    if new not in text:
        if text.count(old) != 1:
            raise SystemExit(f"Unexpected PSP label layout in {name}")
        path.write_text(text.replace(old, new, 1))
