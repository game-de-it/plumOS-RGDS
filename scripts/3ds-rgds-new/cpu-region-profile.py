#!/usr/bin/env python3
"""Add a validated run-to-run region selection profile to the ARM11 overlay."""

import argparse
import importlib.util
from pathlib import Path


region_script = Path(__file__).with_name("cpu-region.py")
spec = importlib.util.spec_from_file_location("region_overlay", region_script)
region_overlay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(region_overlay)
HEADER = "rgds_cpu_region_profile.h"


def install(root: Path) -> None:
    edit = region_overlay.edit
    edit(root, "emit_arm64.h", (
        "struct EmitConfig {",
        "class RgdsRegionProfile;\n\nstruct EmitConfig {",
    ), (
        "    RgdsRegionCounters* rgds_region_counters = nullptr;",
        "    RgdsRegionCounters* rgds_region_counters = nullptr;\n"
        "    RgdsRegionProfile* rgds_region_profile = nullptr;",
    ))
    edit(root, "a32_address_space.h", (
        "    bool rgds_region_enabled;",
        "    bool rgds_region_enabled;\n"
        "    std::unique_ptr<RgdsRegionProfile> rgds_region_profile;",
    ))
    edit(root, "a32_address_space.cpp", (
        '#include "dynarmic/backend/arm64/rgds_cpu_region.h"',
        '#include "dynarmic/backend/arm64/rgds_cpu_region.h"\n'
        f'#include "dynarmic/backend/arm64/{HEADER}"',
    ), (
        '                              conf.HasOptimization(OptimizationFlag::GetSetElimination)) {',
        '                              conf.HasOptimization(OptimizationFlag::GetSetElimination))\n'
        '        , rgds_region_profile(rgds_region_enabled ? RgdsRegionProfile::Create(this->conf) : nullptr) {',
    ), (
        '        .rgds_region_counters = rgds_region_counters.get(),',
        '        .rgds_region_counters = rgds_region_counters.get(),\n'
        '        .rgds_region_profile = rgds_region_profile.get(),',
    ))
    edit(root, "emit_arm64.cpp", (
        '#include "dynarmic/backend/arm64/emit_arm64.h"',
        '#include "dynarmic/backend/arm64/emit_arm64.h"\n'
        f'#include "dynarmic/backend/arm64/{HEADER}"',
    ), (
        '    auto region = conf.rgds_build_region ? conf.rgds_build_region(block, conf.rgds_region_config, block_count) : nullptr;',
        '''    auto* profile = conf.rgds_region_profile;
    auto region = conf.rgds_build_region && (!profile || profile->CanBuild(block.Location()))
                    ? conf.rgds_build_region(block, conf.rgds_region_config, block_count)
                    : nullptr;
    if (region && profile && !profile->Accept(region->Location(), static_cast<u32>(region->EndLocation().Value()))) {
        region.reset();
    }''',
    ), (
        '        ebi.rgds_region_end = static_cast<u32>(region->EndLocation().Value());',
        '''        ebi.rgds_region_end = static_cast<u32>(region->EndLocation().Value());
        if (profile) {
            if (auto* hits = profile->Record(region->Location(), ebi.rgds_region_end)) {
                AddRegionCounter(code, hits, 1);
            }
        }''',
    ))
    header = root / region_overlay.BACKEND / HEADER
    header.write_bytes(Path(__file__).with_name("cpu-region-profile.h").read_bytes())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    parser.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.created:
        print(region_overlay.BACKEND / HEADER)
    elif args.source is None:
        parser.error("pass the Azahar source directory")
    else:
        install(args.source)


if __name__ == "__main__":
    main()
