#!/usr/bin/env python3
"""Retain depth and coverage for native logic NO_OP draws, with no color calculation."""

from pathlib import Path
import re
import sys


src = Path(sys.argv[1])


def change(relative, before, after):
    path = src / relative
    source = path.read_text()
    if source.count(before) != 1:
        raise ValueError(f'{relative}: expected one anchor {before!r}')
    path.write_text(source.replace(before, after, 1))


def include(relative, anchor):
    change(relative, anchor, anchor + '\n#include "video_core/rgds_visibility.h"')


framebuffer = (src / 'video_core/shader/generator/pica_fs_config.h').read_text().split(
    'struct FramebufferConfig {', 1)[1].split('BlendConfig requested_rgb_blend', 1)[0]
bits = [tuple(map(int, item)) for item in re.findall(r'BitField<(\d+), (\d+),', framebuffer)]
if not bits or any(start <= 13 < start + width for start, width in bits):
    raise ValueError('FramebufferConfig bit 13 is unavailable for the shader cache key')

disk = 'video_core/renderer_vulkan/vk_shader_disk_cache.cpp'
include(disk, '#include "video_core/renderer_vulkan/vk_shader_disk_cache.h"')
change(disk, '    const auto fs_config_hash = fs_config.Hash();', '''    using Pica::FramebufferRegs;
    const bool native_color_noop = RgdsVisibility::simplify_native_color_noop &&
                                  parent.profile.has_logic_op &&
                                  parent.profile.vk_use_spirv_generator &&
                                  !fs_config.UsesSpirvIncompatibleConfig() &&
                                  !fs_config.framebuffer.alphablend_enable &&
                                  !fs_config.framebuffer.shadow_rendering &&
                                  fs_config.framebuffer.requested_logic_op ==
                                      FramebufferRegs::LogicOp::NoOp &&
                                  fs_config.framebuffer.alpha_test_func ==
                                      FramebufferRegs::CompareFunc::Always;
    if (native_color_noop) {
        fs_config.framebuffer.raw |= RgdsVisibility::NativeColorNoOp;
        ++RgdsVisibility::stencil_shader_requests;
    }
    const auto fs_config_hash = fs_config.Hash();''')

shader = 'video_core/shader/generator/spv_fs_shader_gen.cpp'
include(shader, '#include "video_core/shader/generator/spv_fs_shader_gen.h"')
change(shader, '''void FragmentModule::Generate() {
    AddLabel(OpLabel());
''', '''void FragmentModule::Generate() {
    AddLabel(OpLabel());
    if (config.framebuffer.raw & RgdsVisibility::NativeColorNoOp) {
        // Keep the original fragment depth and scissor so depth/stencil tests
        // still update the shared D24S8 image exactly as in the full program.
        // Native Vulkan NO_OP preserves the destination independently of this value.
        WriteDepth();
        WriteScissor();
        OpStore(color_id, ConstF32(0.f, 0.f, 0.f, 0.f));
        OpReturn();
        OpFunctionEnd();
        return;
    }
''')

scheduler = 'video_core/rgds_frame_scheduler.h'
change(scheduler, '    std::fprintf(stderr, "RGDS NEW GPU ', '''    if (RgdsVisibility::simplify_native_color_noop) {
        std::fprintf(stderr, "RGDS NEW STENCIL %llu %llu\\n", counters.vblanks,
                     RgdsVisibility::stencil_shader_requests);
    }
    std::fprintf(stderr, "RGDS NEW GPU ''')
