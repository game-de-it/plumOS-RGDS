#!/usr/bin/env python3
"""Expose a 2DS display profile with PLUMOS_RGDS_MONO_CAPABILITY=1 at startup.

Keep the configured hardware generation. The model exposed by CFG is the 2DS
on old hardware and the New 2DS XL on New hardware. The legacy model probe is
specific to original 2DS, as documented at https://docs.mikage.app/CfgGetModelNintendo2DS/.
"""

from pathlib import Path
import sys


HEADER = "core/hle/rgds_mono_capability.h"
SOURCE_FILES = (
    "core/hle/service/cfg/cfg.cpp",
    "core/hle/service/hid/hid.cpp",
    "core/hle/kernel/shared_page.cpp",
)


def apply(source: Path) -> None:
    changes: dict[Path, str] = {}

    def replace(filename: str, before: str, after: str) -> None:
        path = source / filename
        content = changes[path] if path in changes else path.read_text()
        if content.count(before) != 1:
            raise ValueError(f"{filename}: expected one anchor {before!r}")
        changes[path] = content.replace(before, after, 1)

    cfg, hid, shared = SOURCE_FILES
    for filename, anchor in (
        (cfg, '#include "core/hle/result.h"'),
        (hid, '#include "core/hle/kernel/shared_page.h"'),
        (shared, '#include "core/hle/kernel/shared_page.h"'),
    ):
        replace(filename, anchor, f'{anchor}\n#include "{HEADER}"')

    replace(cfg, '''    ConsoleModelInfo model;
    std::memcpy(&model, &data, 4);''', '''    if (RgdsMonoCapability::Enabled()) {
        rb.Push<u8>(data & 0xFF);
        return;
    }

    ConsoleModelInfo model;
    std::memcpy(&model, &data, 4);''')
    replace(cfg, '''        std::memcpy(output, pointer, size);

        return ResultSuccess;''', '''        std::memcpy(output, pointer, size);
        if (block_id == ConsoleModelBlockID && size == sizeof(ConsoleModelInfo)) {
            auto* const model = static_cast<u8*>(output);
            if (RgdsMonoCapability::Enabled()) {
                // Only replace the model byte in the service response.
                *model = Settings::values.is_new_3ds ? NEW_NINTENDO_2DS_XL : NINTENDO_2DS;
            }
            if (RgdsMonoCapability::Trace()) {
                std::fprintf(stderr, "RGDS MONO MODEL %u\\n", static_cast<unsigned>(*model));
            }
        }

        return ResultSuccess;''')

    replace(hid, '''    mem->pad.sliderstate_3d = (Settings::values.factor_3d.GetValue() / 100.0f);
    system.Kernel().GetSharedPageHandler().Set3DSlider(Settings::values.factor_3d.GetValue() /
                                                       100.0f);''', '''    const float depth = RgdsMonoCapability::Enabled()
                            ? 0.0f
                            : Settings::values.factor_3d.GetValue() / 100.0f;
    mem->pad.sliderstate_3d = depth;
    system.Kernel().GetSharedPageHandler().Set3DSlider(depth);''')
    replace(hid, '''    ar & circle_pad_old_y;
    // Update events are set in the constructor''', '''    ar & circle_pad_old_y;
    if constexpr (Archive::is_loading::value) {
        if (RgdsMonoCapability::Enabled() && shared_mem) {
            auto* const mem = reinterpret_cast<SharedMem*>(shared_mem->GetPointer());
            mem->pad.sliderstate_3d = 0.0f;
        }
    }
    // Update events are set in the constructor''')

    replace(shared, '''    float slidestate = Settings::values.factor_3d.GetValue() / 100.0f;
    shared_page.sliderstate_3d = static_cast<float_le>(slidestate);''', '''    Set3DSlider(Settings::values.factor_3d.GetValue() / 100.0f);
    if (RgdsMonoCapability::Enabled()) {
        Set3DLed(1);
    }''')
    replace(shared, '    shared_page.ledstate_3d = state;',
            '    shared_page.ledstate_3d = RgdsMonoCapability::Enabled() ? u8{1} : state;')
    replace(shared, '    shared_page.sliderstate_3d = static_cast<float_le>(slidestate);',
            '''    shared_page.sliderstate_3d = static_cast<float_le>(
        RgdsMonoCapability::Enabled() ? 0.0f : slidestate);''')
    replace(shared, '    ar& boost::serialization::make_binary_object(&shared_page, sizeof(shared_page));',
            '''    ar& boost::serialization::make_binary_object(&shared_page, sizeof(shared_page));
    if constexpr (Archive::is_loading::value) {
        if (RgdsMonoCapability::Enabled()) {
            Set3DSlider(0.0f);
            Set3DLed(1);
        }
    }''')

    for path, content in changes.items():
        path.write_text(content)
    (source / HEADER).write_text('''#pragma once

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace RgdsMonoCapability {

inline bool Enabled() {
    static const bool enabled = [] {
        const char* value = std::getenv("PLUMOS_RGDS_MONO_CAPABILITY");
        return value && std::string_view(value) == "1";
    }();
    return enabled;
}

inline bool Trace() {
    static const bool trace = [] {
        const char* value = std::getenv("PLUMOS_RGDS_MONO_TRACE");
        return value && std::string_view(value) == "1";
    }();
    return trace;
}

} // namespace RgdsMonoCapability
''')


if __name__ == "__main__":
    apply(Path(sys.argv[1]))
