#!/usr/bin/env python3
"""Connect the new ARM11 CPU to the existing 3DS test harness."""

import argparse
from pathlib import Path


CORE = Path("src/core")
DYNARMIC = CORE / "arm/dynarmic/arm_dynarmic.cpp"
CMAKE = CORE / "CMakeLists.txt"
FILES = (DYNARMIC, CMAKE)
DIRECTORY = CORE / "arm/rgds_arm11"
PROJECT = Path(__file__).resolve().parent


def source_files():
    return sorted(path.name for path in PROJECT.iterdir() if path.name in (
        "cpu.h", "harness.h", "fallback-profile.h", "interpreter.cpp", "thumb.cpp",
        "jit.h", "jit.cpp", "jit-vfp.h", "vfp.cpp", "exclusive.h", "exclusive.cpp",
    ))


def replace(contents, old, new):
    if contents.count(old) != 1:
        raise ValueError(f"Expected one ARM11 harness anchor: {old!r}")
    return contents.replace(old, new, 1)


def install(source):
    files = source_files()
    expected = {"cpu.h", "harness.h", "interpreter.cpp", "jit.h", "jit.cpp"}
    if not expected.issubset(files):
        raise ValueError(f"Missing ARM11 files: {sorted(expected.difference(files))}")

    dynarmic = replace((source / DYNARMIC).read_text(), '#include "core/memory.h"',
                       '#include "core/memory.h"\n#include "core/arm/rgds_arm11/harness.h"')
    dynarmic = replace(dynarmic, '    jit->Run();\n', '''    if (RgdsArm11Harness::Active()) [[unlikely]] {
        RgdsArm11Harness::Run(*this, system, *jit, current_page_table);
        return;
    }
    jit->Run();
''')
    native_sources = ''.join(f'    arm/rgds_arm11/{name}\n' for name in files if name.endswith('.cpp'))
    cmake = replace((source / CMAKE).read_text(), '    arm/arm_interface.h\n',
                    '    arm/arm_interface.h\n' + native_sources)
    (source / DIRECTORY).mkdir(parents=True, exist_ok=True)
    for file in files:
        (source / DIRECTORY / file).write_bytes((PROJECT / file).read_bytes())
    (source / CMAKE).write_text(cmake)
    (source / DYNARMIC).write_text(dynarmic)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        print(*(DIRECTORY / file for file in source_files()), sep="\n")
    elif args.source is None:
        parser.error("pass an Azahar source directory")
    else:
        install(args.source)


if __name__ == "__main__":
    main()
