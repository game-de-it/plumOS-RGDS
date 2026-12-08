#!/usr/bin/env python3
"""Apply the RGDS Vulkan lighting quality option to the pinned Azahar tree."""
import argparse
from pathlib import Path
from textwrap import indent

FILES = (
    "citra_rgds.cpp",
    "rgds-controls.h",
    "video_core/renderer_vulkan/vk_shader_disk_cache.cpp",
    "video_core/shader/generator/pica_fs_config.h",
    "video_core/shader/generator/spv_fs_shader_gen.cpp",
)


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Expected one low-quality anchor: {old!r}")
    return text.replace(old, new, 1)


def guarded(text, start, end):
    first = text.index(start)
    last = text.index(end, first)
    return (text[:first] + "        if (!low_quality) {\n" +
            indent(text[first:last].rstrip(), "    ") + "\n        }\n\n" + text[last:])


def apply(root, controls):
    (root / FILES[1]).write_bytes(controls.read_bytes())
    main = root / FILES[0]
    text = replace(main.read_text(), "        fps_visible = !ReadPreference(RGDS_AZAHAR_HIDE_FPS);",
                   """        fps_visible = !ReadPreference(RGDS_AZAHAR_HIDE_FPS);
        SetLowQuality(ReadPreference(RGDS_AZAHAR_LOW_QUALITY));""")
    text = replace(text, "            case RGDS_INTEGER_SCALING_ON:",
                   """            case RGDS_LOW_QUALITY_ON:
            case RGDS_LOW_QUALITY_OFF:
                SetLowQuality(command == RGDS_LOW_QUALITY_ON);
                SavePreference(RGDS_AZAHAR_LOW_QUALITY_MARKER, RgdsGraphics::low_quality.load());
                break;
            case RGDS_INTEGER_SCALING_ON:""")
    text = replace(text, "void RequestStop(int) {", """void SetLowQuality(bool enabled) {
    RgdsGraphics::low_quality.store(enabled, std::memory_order_relaxed);
    std::fprintf(stderr, "RGDS LIGHTING QUALITY %s\\n", enabled ? "low" : "normal");
}

void RequestStop(int) {""")
    main.write_text(text)

    cache = root / FILES[2]
    text = replace(cache.read_text(), '#include "common/common_paths.h"',
                   '#include "rgds-controls.h"\n#include "common/common_paths.h"\n#include <cstdio>')
    text = replace(text, "    const auto fs_config_hash = fs_config.Hash();", """
    // Preserve coverage for alpha-tested geometry and keep shadow passes exact.
    const bool low_quality = RgdsGraphics::low_quality.load(std::memory_order_relaxed) &&
                             parent.profile.vk_use_spirv_generator &&
                             !fs_config.UsesSpirvIncompatibleConfig() && fs_config.lighting.enable &&
                             !fs_config.framebuffer.shadow_rendering &&
                             fs_config.framebuffer.alpha_test_func == Pica::FramebufferRegs::CompareFunc::Always;
    fs_config.lighting.rgds_low_quality.Assign(low_quality);
    if (low_quality) {
        static thread_local unsigned low_quality_draws = 0;
        if (++low_quality_draws % 4096 == 1) {
            std::fprintf(stderr, "RGDS LIGHTING LOW DRAWS %u\\n", low_quality_draws);
        }
    }
    const auto fs_config_hash = fs_config.Hash();""")
    cache.write_text(text)

    config = root / FILES[3]
    text = replace(config.read_text(), "        BitField<28, 1, u32> skip_constant_distribution_fetch;",
                   "        BitField<28, 1, u32> skip_constant_distribution_fetch;\n"
                   "        BitField<29, 1, u32> rgds_low_quality;")
    text = replace(text, "            FIELD_HASH(simplify_lut_address), FIELD_HASH(skip_constant_distribution_fetch),",
                   "            FIELD_HASH(simplify_lut_address), FIELD_HASH(skip_constant_distribution_fetch),\n"
                   "            FIELD_HASH(rgds_low_quality),")
    config.write_text(text)

    shader = root / FILES[4]
    text = replace(shader.read_text(), "    const auto& lighting = config.lighting;",
                   "    const auto& lighting = config.lighting;\n    const bool low_quality = lighting.rgds_low_quality;")
    text = replace(text, "        if (light_config.spot_atten_enable &&",
                   "        if (!low_quality && light_config.spot_atten_enable &&")
    first = text.index("        if (light_config.geometric_factor_0 || light_config.geometric_factor_1) {")
    last = text.index("        // Fresnel", first)
    high_quality = text[first:last].rstrip()
    high_quality = replace(high_quality, "Id specular_0{", "specular_0 = Id{")
    high_quality = replace(high_quality, "Id specular_1{", "specular_1 = Id{")
    text = (text[:first] + "        Id specular_0{}, specular_1{};\n"
            "        if (!low_quality) {\n" + indent(high_quality, "    ") +
            "\n        }\n\n" + text[last:])
    text = replace(text, "        const Id specular_sum_rgba{PadVectorF32(specular_sum_rgb, vec_ids.Get(4), 0.f)};\n", "")
    text = replace(text, "        specular_sum = OpFAdd(vec_ids.Get(4), specular_sum, specular_sum_rgba);\n", "")
    text = replace(text, "        // Accumulate the fragment colors",
                   "        specular_sum = OpFAdd(vec_ids.Get(4), specular_sum,\n"
                   "                             PadVectorF32(specular_sum_rgb, vec_ids.Get(4), 0.f));\n\n"
                   "        // Accumulate the fragment colors")
    text = guarded(text, "        // Compute secondary fragment color", "        // Accumulate the fragment colors")
    shader.write_text(text)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, nargs="?")
    parser.add_argument("--controls", type=Path, default=Path("/scripts/rgds-controls.h"))
    parser.add_argument("--files", action="store_true")
    parser.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*(f"src/{path}" for path in FILES), sep="\n")
    elif not args.created:
        apply(args.root / "src", args.controls)
