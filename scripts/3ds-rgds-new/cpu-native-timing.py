#!/usr/bin/env python3
"""Instrument cache validation and installation after the native-cache overlay."""

import argparse
from pathlib import Path


SOURCE = Path("externals/dynarmic/src/dynarmic/backend/arm64/a32_address_space.cpp")
TIMING_HEADER = Path("src/common/rgds_fps_probe_timing.h")


def replace(contents: str, before: str, after: str) -> str:
    if contents.count(before) != 1:
        raise ValueError(f"Expected one native timing anchor: {before!r}")
    return contents.replace(before, after)


def install(source: Path) -> None:
    if not (source / TIMING_HEADER).is_file():
        raise ValueError("Apply the FPS timing overlay with --cpu before native timing")

    path = source / SOURCE
    contents = path.read_text()
    native_include = '#include "dynarmic/backend/arm64/rgds_native_cache.h"'
    relative_header = "../" * len(SOURCE.parent.parts) + TIMING_HEADER.as_posix()
    contents = replace(contents, native_include, f'{native_include}\n#include "{relative_header}"')
    contents = replace(contents, '''    const auto entry = rgds_native_cache->Find(descriptor);
    if (!entry) {
        return nullptr;
    }
    EmittedBlockInfo info{};''', '''    const auto entry = [&] {
        const RgdsFpsTiming::Scope lookup{RgdsFpsTiming::NativeLookup, RgdsFpsTiming::Detail::Native};
        return rgds_native_cache->Find(descriptor);
    }();
    if (!entry) {
        return nullptr;
    }
    const RgdsFpsTiming::Scope relink{RgdsFpsTiming::NativeRelink, RgdsFpsTiming::Detail::Native};
    EmittedBlockInfo info{};''')
    path.write_text(contents)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    install(cli.parse_args().source)
