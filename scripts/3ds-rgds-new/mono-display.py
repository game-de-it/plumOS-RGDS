#!/usr/bin/env python3
"""Use a mono Vulkan presentation path on RGDS and report the guest's L/R buffers."""

from pathlib import Path
import shutil
import sys


src = Path(sys.argv[1])
header = 'video_core/rgds_mono_display.h'
shutil.copyfile(Path(__file__).with_name('mono-display.h'), src / header)


def change(relative, before, after):
    path = src / relative
    contents = path.read_text()
    if contents.count(before) != 1:
        raise ValueError(f'{relative}: expected one anchor: {before!r}')
    path.write_text(contents.replace(before, after, 1))


def include(relative, anchor):
    change(relative, anchor, anchor + f'\n#include "{header}"')


native = 'citra_rgds.cpp'
include(native, '#include "video_core/renderer_base.h"')
change(native, '    cfg.layout_option = Settings::LayoutOption::Default;', '''    cfg.layout_option = Settings::LayoutOption::Default;
    if (RgdsMonoDisplay::enabled) {
        cfg.render_3d = Settings::StereoRenderOption::Off;
        cfg.factor_3d = 0;
    }''')

renderer = 'video_core/renderer_vulkan/renderer_vulkan.cpp'
include(renderer, '#include "video_core/renderer_vulkan/renderer_vulkan.h"')
change(renderer, '''    present_shaders[1] = Compile(HostShaders::VULKAN_PRESENT_ANAGLYPH_FRAG,
                                 vk::ShaderStageFlagBits::eFragment, device, preamble);
    present_shaders[2] = Compile(HostShaders::VULKAN_PRESENT_INTERLACED_FRAG,
                                 vk::ShaderStageFlagBits::eFragment, device, preamble);''', '''    if (!RgdsMonoDisplay::enabled) {
        present_shaders[1] = Compile(HostShaders::VULKAN_PRESENT_ANAGLYPH_FRAG,
                                     vk::ShaderStageFlagBits::eFragment, device, preamble);
        present_shaders[2] = Compile(HostShaders::VULKAN_PRESENT_INTERLACED_FRAG,
                                     vk::ShaderStageFlagBits::eFragment, device, preamble);
    }''')
change(renderer, '''    for (u32 i = 0; i < PRESENT_PIPELINES; i++) {
        const std::array shader_stages = {''', '''    const u32 pipeline_count = RgdsMonoDisplay::enabled ? 1 : PRESENT_PIPELINES;
    for (u32 i = 0; i < pipeline_count; i++) {
        const std::array shader_stages = {''')
change(renderer, '''void RendererVulkan::ReloadPipeline(Settings::StereoRenderOption render_3d) {
    switch''', '''void RendererVulkan::ReloadPipeline(Settings::StereoRenderOption render_3d) {
    if (RgdsMonoDisplay::enabled) {
        current_pipeline = 0;
        return;
    }
    switch''')
change(renderer, '''        if (RgdsFrameScheduler::enabled && i == 1 &&
            Settings::values.render_3d.GetValue() == Settings::StereoRenderOption::Off) {''', '''        if (i == 1 && RgdsMonoDisplay::enabled) {''')
change(renderer, '''        const u32 fb_id = i == 2 ? 1 : 0;
        const auto& framebuffer = framebuffer_config[fb_id];''', '''        if (RgdsMonoDisplay::trace) {
            ++(i == 0 ? RgdsMonoDisplay::presented_left_eye
                      : i == 1 ? RgdsMonoDisplay::presented_right_eye
                               : RgdsMonoDisplay::presented_bottom);
        }
        const u32 fb_id = i == 2 ? 1 : 0;
        const auto& framebuffer = framebuffer_config[fb_id];''')
change(renderer, '''    DrawCursor(layout);
    DrawFpsOverlay(layout);''', '''    if (!RgdsMonoDisplay::enabled) {
        DrawCursor(layout);
    }
    DrawFpsOverlay(layout);''')

gpu = 'video_core/gpu.cpp'
include(gpu, '#include "video_core/gpu.h"')
change(gpu, '''    if (screen_id == 0) {
        const bool stereoscopic = (info.format & 0x70) == 0x20;''', '''    PAddr observed_right = *phys_address_left;
    if (screen_id == 0) {
        const bool stereoscopic = (info.format & 0x70) == 0x20;''')
change(gpu, '''        if (info.active_fb == 0) {
            framebuffer.address_right1''', '''        observed_right = phys_address_right;
        if (info.active_fb == 0) {
            framebuffer.address_right1''')
change(gpu, '''    // Notify debugger about the buffer swap.''', '''    if (RgdsMonoDisplay::trace) {
        std::fprintf(stderr, "RGDS MONO SWAP %llu %u %u %u %u\\n",
                     RgdsFrameScheduler::counters.vblanks, screen_id, *phys_address_left,
                     observed_right, static_cast<u32>(info.format));
    }

    // Notify debugger about the buffer swap.''')
change(gpu, '''    MICROPROFILE_SCOPE(GPU_DisplayTransfer);
''', '''    MICROPROFILE_SCOPE(GPU_DisplayTransfer);
    if (RgdsMonoDisplay::trace) {
        const u32 width = config.output_width >> (config.scaling != config.NoScale ? 1 : 0);
        const u32 height = config.output_height >> (config.scaling == config.ScaleXY ? 1 : 0);
        const bool valid_format = config.output_format.Value() <= Pica::PixelFormat::RGBA4;
        const auto bytes = !config.is_texture_copy && valid_format
                               ? static_cast<u64>(width) * height * BytesPerPixel(config.output_format)
                               : 0;
        std::fprintf(stderr, "RGDS MONO COPY %llu %u %u %llu %u\\n",
                     RgdsFrameScheduler::counters.vblanks, config.GetPhysicalInputAddress(),
                     config.GetPhysicalOutputAddress(), static_cast<unsigned long long>(bytes),
                     static_cast<u32>(config.is_texture_copy.Value()));
    }
''')

telemetry = 'video_core/rgds_frame_scheduler.h'
include(telemetry, '#include <string_view>')
change(telemetry, '    std::fprintf(stderr, "RGDS NEW GPU ', '''    if (RgdsMonoDisplay::trace) {
        std::fprintf(stderr, "RGDS MONO HOST %llu %llu %llu %llu\\n", counters.vblanks,
                     RgdsMonoDisplay::presented_left_eye, RgdsMonoDisplay::presented_right_eye,
                     RgdsMonoDisplay::presented_bottom);
    }
    std::fprintf(stderr, "RGDS NEW GPU ''')
