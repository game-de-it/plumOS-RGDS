#!/usr/bin/env python3
"""Install the RGDS ARM11 region experiment into the pinned Dynarmic backend."""

import argparse
from pathlib import Path

BACKEND = Path('externals/dynarmic/src/dynarmic/backend/arm64')
CHANGED = ('a32_address_space.cpp', 'a32_address_space.h', 'a32_core.h',
           'emit_arm64.cpp', 'emit_arm64.h')
CREATED = 'rgds_cpu_region.h'


def replace(source, before, after):
    if source.count(before) != 1:
        raise ValueError(f'Expected one Dynarmic anchor: {before!r}')
    return source.replace(before, after)


def edit(root, filename, *changes):
    path = root / BACKEND / filename
    contents = path.read_text()
    for before, after in changes:
        contents = replace(contents, before, after)
    path.write_text(contents)


def install(root):
    edit(root, 'emit_arm64.h', (
        '    CodePtr entry_point;\n    size_t size;',
        '    CodePtr entry_point;\n    size_t size;\n    u32 rgds_region_end = 0;'
    ), (
        'struct EmitConfig {',
        '''struct RgdsRegionCounters {
    u64 compiled = 0;
    u64 blocks = 0;
    u64 executed = 0;
    u64 fallback = 0;
    u64 guest_ticks = 0;
};

struct EmitConfig {'''
    ), (
        '    bool very_verbose_debugging_output;\n};',
        '''    bool very_verbose_debugging_output;

    std::unique_ptr<IR::Block> (*rgds_build_region)(const IR::Block&, const void*, size_t&) = nullptr;
    const void* rgds_region_config = nullptr;
    RgdsRegionCounters* rgds_region_counters = nullptr;
};'''
    ))
    edit(root, 'a32_address_space.h', (
        '#include "dynarmic/backend/arm64/address_space.h"',
        '''#include <chrono>

#include "dynarmic/backend/arm64/address_space.h"'''
    ), (
        '    BlockRangeInformation<u32> block_ranges;',
        '''    BlockRangeInformation<u32> block_ranges;
    std::unique_ptr<struct RgdsRegionCounters> rgds_region_counters;
    bool rgds_region_enabled;
    size_t rgds_runs_since_report = 0;
    std::chrono::steady_clock::time_point rgds_last_report{};
    void ReportRgdsRegion(bool force = false);

public:
    ~A32AddressSpace() override;'''
    ))
    edit(root, 'a32_address_space.cpp', (
        '#include "dynarmic/backend/arm64/a32_address_space.h"',
        '''#include "dynarmic/backend/arm64/a32_address_space.h"

#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <string_view>'''
    ), (
        '#include "dynarmic/backend/arm64/stack_layout.h"',
        '''#include "dynarmic/backend/arm64/stack_layout.h"
#include "dynarmic/backend/arm64/rgds_cpu_region.h"'''
    ), (
        '''A32AddressSpace::A32AddressSpace(const A32::UserConfig& conf)
        : AddressSpace(conf.code_cache_size)
        , conf(conf) {
    EmitPrelude();
}''',
        '''static bool RgdsOption(const char* name) {
    const auto* value = std::getenv(name);
    return value && std::string_view{value} == "1";
}

A32AddressSpace::A32AddressSpace(const A32::UserConfig& conf)
        : AddressSpace(conf.code_cache_size)
        , conf(conf)
        , rgds_region_counters(RgdsOption("RGDS_CPU_REGION_STATS") ? std::make_unique<RgdsRegionCounters>() : nullptr)
        , rgds_region_enabled(RgdsOption("RGDS_CPU_REGION") && conf.enable_cycle_counting &&
                              conf.HasOptimization(OptimizationFlag::BlockLinking) &&
                              conf.HasOptimization(OptimizationFlag::GetSetElimination)) {
    EmitPrelude();
}

A32AddressSpace::~A32AddressSpace() {
    if (rgds_region_counters) {
        ReportRgdsRegion(true);
    }
}

void A32AddressSpace::ReportRgdsRegion(bool force) {
    if (!force && ++rgds_runs_since_report % 64 != 1) {
        return;
    }
    using namespace std::chrono_literals;
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - rgds_last_report < 250ms) {
        return;
    }
    rgds_last_report = now;
    const auto& c = *rgds_region_counters;
    const auto stamp = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
    std::fprintf(stderr,
                 "RGDS_CPU_REGION ts_ns=%" PRId64 " cpu=%zu space=%p enabled=%d compiled=%" PRIu64
                 " blocks=%" PRIu64 " executed=%" PRIu64 " fallback=%" PRIu64 " guest_ticks=%" PRIu64 "\\n",
                 static_cast<int64_t>(stamp), conf.processor_id, static_cast<void*>(this),
                 rgds_region_enabled, c.compiled, c.blocks, c.executed, c.fallback, c.guest_ticks);
}'''
    ), (
        '        .very_verbose_debugging_output = conf.very_verbose_debugging_output,',
        '''        .very_verbose_debugging_output = conf.very_verbose_debugging_output,
        .rgds_build_region = rgds_region_enabled ? RgdsRegion::Build : nullptr,
        .rgds_region_config = &conf,
        .rgds_region_counters = rgds_region_counters.get(),'''
    ), (
        '''void A32AddressSpace::RegisterNewBasicBlock(const IR::Block& block, const EmittedBlockInfo&) {
    const A32::LocationDescriptor descriptor{block.Location()};
    const A32::LocationDescriptor end_location{block.EndLocation()};
    const auto range = boost::icl::discrete_interval<u32>::closed(descriptor.PC(), end_location.PC() - 1);''',
        '''void A32AddressSpace::RegisterNewBasicBlock(const IR::Block& block, const EmittedBlockInfo& info) {
    const A32::LocationDescriptor descriptor{block.Location()};
    const A32::LocationDescriptor end_location{block.EndLocation()};
    // Every constituent has an increasing PC on the same page. Include any
    // gaps conservatively so writing any region instruction unlinks the head.
    const u32 end = std::max(end_location.PC(), info.rgds_region_end);
    const auto range = boost::icl::discrete_interval<u32>::closed(descriptor.PC(), end - 1);'''
    ))
    edit(root, 'a32_core.h', (
        '        return process.prelude_info.run_code(entry_point, &thread_ctx, halt_reason);',
        '''        const auto result = process.prelude_info.run_code(entry_point, &thread_ctx, halt_reason);
        if (process.rgds_region_counters) {
            process.ReportRgdsRegion();
        }
        return result;'''
    ))
    edit(root, 'emit_arm64.cpp', (
        'EmittedBlockInfo EmitArm64(oaknut::CodeGenerator& code, IR::Block block, const EmitConfig& conf, FastmemManager& fastmem_manager) {',
        '''static void EmitBody(oaknut::CodeGenerator& code, IR::Block& block, const EmitConfig& conf,
                     FastmemManager& fastmem_manager, EmittedBlockInfo& ebi) {'''
    ), (
        '''    EmittedBlockInfo ebi;

    FpsrManager''',
        '    FpsrManager'
    ), (
        '    ebi.entry_point = code.xptr<CodePtr>();\n\n',
        ''
    ), (
        '''    ebi.size = code.xptr<CodePtr>() - ebi.entry_point;
    return ebi;
}''',
        '''}

static void AddRegionCounter(oaknut::CodeGenerator& code, u64* counter, size_t amount) {
    code.MOV(Xscratch0, reinterpret_cast<u64>(counter));
    code.LDR(Xscratch1, Xscratch0);
    code.ADD(Xscratch1, Xscratch1, amount);
    code.STR(Xscratch1, Xscratch0);
}

EmittedBlockInfo EmitArm64(oaknut::CodeGenerator& code, IR::Block block, const EmitConfig& conf,
                           FastmemManager& fastmem_manager) {
    EmittedBlockInfo ebi;
    ebi.entry_point = code.xptr<CodePtr>();

    size_t block_count = 0;
    auto region = conf.rgds_build_region ? conf.rgds_build_region(block, conf.rgds_region_config, block_count) : nullptr;
    if (region) {
        oaknut::Label fallback;
        code.LDAR(Wscratch0, Xhalt);
        code.CBNZ(Wscratch0, fallback);
        code.CMP(Xticks, region->CycleCount());
        code.B(LE, fallback);
        auto* counters = conf.rgds_region_counters;
        if (counters) {
            ++counters->compiled;
            counters->blocks += block_count;
            AddRegionCounter(code, &counters->executed, 1);
            AddRegionCounter(code, &counters->guest_ticks, region->CycleCount());
        }
        ebi.rgds_region_end = static_cast<u32>(region->EndLocation().Value());
        EmitBody(code, *region, conf, fastmem_manager, ebi);
        code.l(fallback);
        if (counters) {
            AddRegionCounter(code, &counters->fallback, 1);
        }
    }
    EmitBody(code, block, conf, fastmem_manager, ebi);
    ebi.size = code.xptr<CodePtr>() - ebi.entry_point;
    return ebi;
}'''
    ))
    (root / BACKEND / CREATED).write_bytes(Path(__file__).with_name('cpu-region.h').read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, nargs='?')
    files = parser.add_mutually_exclusive_group()
    files.add_argument('--files', action='store_true')
    files.add_argument('--created', action='store_true')
    args = parser.parse_args()
    if args.files or args.created:
        print(*(BACKEND / name for name in (CHANGED if args.files else (CREATED,))), sep='\n')
    elif args.source is None:
        parser.error('pass the Azahar source directory')
    else:
        install(args.source)


if __name__ == '__main__':
    main()
