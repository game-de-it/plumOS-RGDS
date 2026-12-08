#!/usr/bin/env python3
"""Reuse the last Vulkan fragment request when its PICA registers match exactly."""

from pathlib import Path
import shutil
import sys


src = Path(sys.argv[1])


def change(relative, before, after):
    path = src / relative
    source = path.read_text()
    if source.count(before) != 1:
        raise ValueError(f'{relative}: expected one anchor {before!r}')
    path.write_text(source.replace(before, after, 1))


fragment_header = 'video_core/rgds_handheld_render.h'
shutil.copyfile(Path(__file__).with_suffix('.h'), src / fragment_header)

cache_header = 'video_core/renderer_vulkan/vk_shader_disk_cache.h'
include = '#include "video_core/renderer_vulkan/vk_instance.h"'
change(cache_header, include, include + f'\n#include "{fragment_header}"')
change(cache_header, '    std::unordered_map<u64, Shader> fragment_shaders;', '''    std::unordered_map<u64, Shader> fragment_shaders;
    std::optional<RgdsHandheldRender::FragmentRequest> rgds_last_fragment_request;''')

cache = 'video_core/renderer_vulkan/vk_shader_disk_cache.cpp'
with_stencil = 'RgdsVisibility::NativeColorNoOp' in (src / cache).read_text()
stencil_hit = '''                if (rgds_last_fragment_request->IsStencilVariant()) {
                    ++RgdsVisibility::stencil_shader_requests;
                }
''' if with_stencil else ''
stencil_variant = '(fs_config.framebuffer.raw & RgdsVisibility::NativeColorNoOp) != 0' if with_stencil else 'false'

change(cache, '    FSConfig fs_config{regs};', '''    const RgdsHandheldRender::FragmentOptions rgds_options{
        user.raw, omit_frag_depth, use_scissor_rect, use_rgds_shader_fast_paths};
    if (RgdsHandheldRender::reuse_fragment_config) {
        ++RgdsHandheldRender::fragment_requests;
        if (rgds_last_fragment_request && rgds_last_fragment_request->Matches(regs, rgds_options)) {
            const auto cached = fragment_shaders.find(rgds_last_fragment_request->Hash());
            if (cached != fragment_shaders.end()) {
                ++RgdsHandheldRender::fragment_hits;
''' + stencil_hit + '''                return std::make_pair(cached->first, &cached->second);
            }
        }
    }

    FSConfig fs_config{regs};''')

cache_key = '''    const auto fs_config_hash = fs_config.Hash();
    const auto [it, new_shader] = fragment_shaders.try_emplace(fs_config_hash, parent.instance);'''
change(cache, cache_key, f'''    const auto fs_config_hash = fs_config.Hash();
    if (RgdsHandheldRender::reuse_fragment_config) {{
        rgds_last_fragment_request.emplace(regs, rgds_options, fs_config_hash,
                                           {stencil_variant});
    }}
    const auto [it, new_shader] = fragment_shaders.try_emplace(fs_config_hash, parent.instance);''')

scheduler = 'video_core/rgds_frame_scheduler.h'
include = '#include <string_view>'
change(scheduler, include, include + f'\n\n#include "{fragment_header}"')
change(scheduler, '    std::fprintf(stderr, "RGDS NEW GPU ', '''    if (RgdsHandheldRender::reuse_fragment_config) {
        std::fprintf(stderr, "RGDS NEW FRAGMENT_CACHE %llu %llu %llu\\n", counters.vblanks,
                     RgdsHandheldRender::fragment_requests, RgdsHandheldRender::fragment_hits);
    }
    std::fprintf(stderr, "RGDS NEW GPU ''')
