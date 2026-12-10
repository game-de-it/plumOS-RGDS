#!/usr/bin/env python3
"""Remove RG DS benchmark controls from an RG DS Pocket Native source tree."""

from pathlib import Path
import sys


def remove_region(text, start, end):
    first = text.index(start)
    last = text.index(end, first)
    return text[:first] + text[last:]


source = Path(sys.argv[1]) / "frontend/src"
frontend = source / "lib.rs"
text = frontend.read_text()
text = remove_region(text, '    let measured = std::env::var_os("POCKET_NATIVE_STATS")',
                     "    let mut busy")
text = remove_region(text, "        // Temporary RGDS test control.", "        let behind")
text = remove_region(text, "        if measured && measured_at.", "        if counted == 300")
frontend.write_text(text)

audio = source / "sound.rs"
text = audio.read_text()
text = remove_region(text, "pub(crate) fn stats_time_us()", "/// where the sound goes")
text = remove_region(text, '        let measure = std::env::var_os("POCKET_NATIVE_STATS")',
                     "        loop {")
text = remove_region(text, "            if measure {", "            if since_log.elapsed()")
text = text.replace("                dropped_base += dropped;\n", "")
audio.write_text(text)
