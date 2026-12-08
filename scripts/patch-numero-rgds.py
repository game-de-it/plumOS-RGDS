#!/usr/bin/env python3
"""Keep an uninitialized TI-83 from entering Numero's save-state routines."""
from pathlib import Path
import sys

path = Path(sys.argv[1]) / "libnumero/libretro/libretronew.cpp"
source = path.read_text()
repairs = (
    ('        bool loaded = rom_load(&mycalc, fullpath.c_str());',
     '''        if (!rom_load(&mycalc, fullpath.c_str()))
        {
            log_cb(RETRO_LOG_ERROR, "Unable to load TI firmware: %s.\\n", fullpath.c_str());
            return;
        }'''),
    ('bool retro_serialize(void* data, size_t size)\n{\n    saveState(false);',
     'bool retro_serialize(void* data, size_t size)\n{\n    if (!hasBios)\n        return false;\n    saveState(false);'),
    ('bool retro_unserialize(const void* data, size_t size)\n{\n    const char*',
     'bool retro_unserialize(const void* data, size_t size)\n{\n    if (!hasBios)\n        return false;\n    const char*'),
    ('    saveState(true);\n    calc_slot_free(&mycalc);',
     '    if (hasBios)\n        saveState(true);\n    calc_slot_free(&mycalc);'),
)
for old, new in repairs:
    if source.count(old) != 1:
        raise ValueError(f"Reference Numero code changed: {old!r}")
    source = source.replace(old, new, 1)
path.write_text(source)
