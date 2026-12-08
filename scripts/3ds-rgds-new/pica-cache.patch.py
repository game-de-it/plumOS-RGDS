#!/usr/bin/env python3
"""Install the RGDS ordinary-register command cache into an Azahar source tree."""

import argparse
from pathlib import Path
import shutil


def replace(path, before, after):
    source = path.read_text()
    if after in source:
        return
    matches = source.count(before)
    if matches != 1:
        raise ValueError(f'{path}: expected one anchor, found {matches}')
    path.write_text(source.replace(before, after, 1))


def apply(source):
    directory = source / 'src/video_core/pica'
    header = directory / 'pica_core.h'
    implementation = directory / 'pica_core.cpp'
    shutil.copyfile(Path(__file__).with_name('pica-command-cache.h'),
                    directory / 'rgds_command_cache.h')

    replace(header, 'class PicaCore {\n', '''namespace Rgds {
class CommandCache;
}

class PicaCore {
''')
    replace(header, '    void InitializeRegs();\n', '''    void InitializeRegs();
    bool TryRgdsCommandPlan();
    void ClearRgdsCommandCache();
''')
    replace(header, '            dirty_regs.SetAllDirty();\n', '''            dirty_regs.SetAllDirty();
            ClearRgdsCommandCache();
''')
    replace(header, '    CommandList cmd_list;\n', '''    CommandList cmd_list;
    std::unique_ptr<Rgds::CommandCache> rgds_command_cache;
''')

    replace(implementation, '#include "common/arch.h"\n', '''#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>

#include "common/arch.h"
''')
    replace(implementation, '#include "video_core/pica/pica_core.h"\n',
            '''#include "video_core/pica/pica_core.h"
#include "video_core/pica/rgds_command_cache.h"
''')
    replace(implementation, 'PicaCore::~PicaCore() = default;\n', '''PicaCore::~PicaCore() {
    if (rgds_command_cache && std::getenv("PLUMOS_RGDS_PICA_CACHE_STATS")) {
        const auto& stats = rgds_command_cache->Counters();
        std::fprintf(stderr, "RGDS PICA CACHE %llu %llu %llu %llu\\n",
                     static_cast<unsigned long long>(stats.hits),
                     static_cast<unsigned long long>(stats.builds),
                     static_cast<unsigned long long>(stats.input_writes),
                     static_cast<unsigned long long>(stats.output_writes));
    }
}

void PicaCore::ClearRgdsCommandCache() {
    rgds_command_cache.reset();
}
''')

    anchor = '/**\n * This is the main loop for processing GPU command lists.'
    replace(implementation, anchor, '''bool PicaCore::TryRgdsCommandPlan() {
    static const bool enabled = [] {
        const char* value = std::getenv("PLUMOS_RGDS_PICA_CACHE");
        return value && std::strcmp(value, "1") == 0;
    }();
    if (!enabled || !cmd_list.head || cmd_list.current_index >= cmd_list.length) {
        return false;
    }

    static_assert(RegsInternal::NUM_REGS == 0x300, "RGDS command cache register bound");
    const u32 index = cmd_list.current_index;
    const std::size_t remaining = cmd_list.length - index;
    const std::size_t inspected = std::min(remaining, Rgds::CommandCache::MaxWords);
    if (inspected < 4) {
        return false;
    }
    const u64 address = static_cast<u64>(cmd_list.addr) + index * static_cast<u64>(sizeof(u32));
    const u64 end = address + inspected * sizeof(u32) - 1;
    if (end > std::numeric_limits<PAddr>::max()) {
        return false;
    }

    const auto* head = memory.GetPhysicalPointer(static_cast<PAddr>(address));
    const auto* last = memory.GetPhysicalPointer(static_cast<PAddr>(end));
    const auto expected = reinterpret_cast<std::uintptr_t>(cmd_list.head) + index * sizeof(u32);
    if (!head || reinterpret_cast<std::uintptr_t>(head) != expected ||
        !last || reinterpret_cast<std::uintptr_t>(last) - reinterpret_cast<std::uintptr_t>(head) !=
                     inspected * sizeof(u32) - 1) {
        return false;
    }

    if (!rgds_command_cache) {
        rgds_command_cache = std::make_unique<Rgds::CommandCache>();
    }
    const auto* plan = rgds_command_cache->Find({reinterpret_cast<const u32*>(head), inspected},
        [](u32 id, u32 count) {
            return !reg_impl_flags_lut[id].NeedsSpecialHandling() &&
                   count <= reg_impl_flags_lut[id].RegsUntilSpecial();
        });
    if (!plan) {
        return false;
    }

    delay_generator.AddCommands(plan->command_count);
    for (const auto& write : plan->writes) {
        auto& value = regs.internal.reg_array[write.reg];
        value = (value & ~write.mask) | write.bits;
        dirty_regs.Set(write.reg);
    }
    cmd_list.current_index += static_cast<u32>(plan->word_count);
    return true;
}

''' + anchor)

    replace(implementation, '''        if (!debug_context) [[likely]] {
            if (!skip_fast_path) {
                constexpr u32 batch_size = 4;
''', '''        if (!debug_context) [[likely]] {
            if (!skip_fast_path && TryRgdsCommandPlan()) {
                // The next packet is handled by the original parser. In
                // particular, a chain or draw can change the live input.
                skip_fast_path = true;
                continue;
            }
            if (!skip_fast_path) {
                constexpr u32 batch_size = 4;
''')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    apply(parser.parse_args().source.resolve())
