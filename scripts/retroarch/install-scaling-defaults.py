#!/usr/bin/env python3
"""Use RK3566's OpenGL ES default for RG DS software-rendered games."""

from pathlib import Path
import sys


runtime = Path(sys.argv[1])
launcher = runtime / "bin/plumos-retroarch-launch"
text = launcher.read_text()
software_profiles = "    ?*:*:*|*:*:xmb|*:*:ozone|"
if software_profiles in text:
    start = text.index(software_profiles)
    gles = text.index("        {\n", start)
    drm = text.index("    *)\n", gles)
    end = text.index("\nesac\n", drm) + 1
    if "video_driver = \"drm\"" not in text[drm:end]:
        raise ValueError("RetroArch software DRM branch changed")
    text = text[:start] + "    *)\n" + text[gles:drm] + text[end:]
    launcher.write_text(text)
elif '    *)\n        {\n            printf \'%s\\n\' \'video_driver = "gl"\'' not in text:
    raise ValueError("RetroArch software renderer default not found")
