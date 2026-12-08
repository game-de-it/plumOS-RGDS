#!/usr/bin/env python3
"""Record GPU resource visibility in a pinned Azahar source tree."""

import argparse
from pathlib import Path
import shutil


def replace(path, before, after):
    text = path.read_text()
    if after in text:
        return
    matches = text.count(before)
    if matches != 1:
        raise ValueError(f'{path}: expected one visibility anchor, found {matches}')
    path.write_text(text.replace(before, after, 1))


def include(path, anchor):
    replace(path, anchor, anchor + '#include "video_core/rgds_visibility_ranges.h"\n')


def apply(source):
    video = source / 'src/video_core'
    shutil.copyfile(Path(__file__).with_name('visibility-gpu-ranges.h'),
                    video / 'rgds_visibility_ranges.h')

    vulkan = video / 'renderer_vulkan/vk_rasterizer.cpp'
    include(vulkan, '#include "video_core/renderer_vulkan/vk_scheduler.h"\n')
    replace(vulkan, '''        const MemoryRef src_ref = memory.GetPhysicalRef(data_addr);
        if (src_ref.GetSize() < data_size) {''', '''        const MemoryRef src_ref = memory.GetPhysicalRef(data_addr);
        if (RgdsVisibility::Recording()) {
            namespace Trace = RgdsVisibility::GpuMemory;
            const u64 expected_addr = static_cast<u64>(base_address) + loader.data_offset +
                                      static_cast<u64>(vs_input_index_min) * loader.byte_count;
            const u64 expected_size = static_cast<u64>(loader.byte_count) * vertex_num;
            if (expected_addr != data_addr || expected_size != data_size ||
                src_ref.GetSize() < data_size) {
                RgdsVisibility::Opaque(Trace::Vertex);
            } else {
                Trace::ReadSpan(data_addr, data_size, Trace::Vertex);
            }
        }
        if (src_ref.GetSize() < data_size) {''')
    replace(vulkan, '''    // Draw the vertex batch
    bool succeeded = true;
''', '''    const bool writes_stencil = has_stencil && pipeline_info.state.depth_stencil.stencil_test_enable &&
                                pipeline_info.dynamic_info.stencil_write_mask != 0;
    const bool side_effect_free_shaders =
        !shadow_rendering && regs.pipeline.use_gs == Pica::PipelineRegs::UseGS::No;
    u32 invisible_reason = 0;
    if (side_effect_free_shaders) {
        if (!using_color_fb && !write_depth_fb && !writes_stencil) {
            invisible_reason = 1;
        } else if (scissor.left >= scissor.right || scissor.bottom >= scissor.top) {
            invisible_reason = 2;
        }
    }

    if (RgdsVisibility::Recording()) {
        namespace Trace = RgdsVisibility::GpuMemory;
        if (!accelerate) {
            // Software vertex fetch and immediate-mode transformations can
            // predate this draw. The framebuffer interval stays useful, but
            // the GPU-only dependency graph cannot prove these draws unused.
            RgdsVisibility::Opaque(Trace::Vertex);
        }
        const auto unscaled = draw_rect / framebuffer->Scale();
        const auto attachment = [&](VideoCore::SurfaceId id, u32 level, bool needed, bool writes,
                                    u32 source) {
            if (!id) {
                if (needed)
                    RgdsVisibility::Opaque(source);
                return;
            }
            const auto& surface = res_cache.GetSurface(id);
            const auto area = surface.GetSubRectInterval(unscaled, level);
            if (area.upper() <= area.lower() || area.lower() < surface.addr ||
                area.upper() > surface.end) {
                RgdsVisibility::Opaque(source);
                return;
            }
            const u64 size = static_cast<u64>(area.upper()) - area.lower();
            // Attachments preserve uncovered pixels. Depth/stencil and
            // blend/logic operations can also consume the existing value.
            Trace::ReadSpan(area.lower(), size, source);
            if (writes)
                Trace::MayWriteSpan(area.lower(), size, source);
        };
        attachment(framebuffer->color_id, framebuffer->color_level, using_color_fb,
                   write_color_fb && invisible_reason == 0, Trace::Color);
        attachment(framebuffer->depth_id, framebuffer->depth_level, using_depth_fb,
                   (write_depth_fb || writes_stencil) && invisible_reason == 0, Trace::Depth);
    }

    // Draw the vertex batch
    bool succeeded = true;
''')
    header = video / 'renderer_vulkan/vk_rasterizer.h'
    replace(header, 'bool AccelerateDrawBatchInternal(bool is_indexed);',
            'bool AccelerateDrawBatchInternal(bool is_indexed, u32 invisible_reason);')
    replace(vulkan, 'bool RasterizerVulkan::AccelerateDrawBatchInternal(bool is_indexed) {',
            'bool RasterizerVulkan::AccelerateDrawBatchInternal(bool is_indexed, u32 invisible_reason) {')
    replace(vulkan, '''    scheduler.Record([this, params](vk::CommandBuffer cmdbuf) {
        std::array<vk::DeviceSize, 16> offsets;''', '''    const bool suppress_draw = invisible_reason && RgdsVisibility::NoWriteDraw(invisible_reason);
    scheduler.Record([this, params, suppress_draw](vk::CommandBuffer cmdbuf) {
        std::array<vk::DeviceSize, 16> offsets;''')
    replace(vulkan, '''        cmdbuf.bindVertexBuffers(0, params.binding_count, vertex_buffers.data(), offsets.data());
        if (params.is_indexed) {''', '''        cmdbuf.bindVertexBuffers(0, params.binding_count, vertex_buffers.data(), offsets.data());
        if (suppress_draw)
            return;
        if (params.is_indexed) {''')
    replace(vulkan, '        succeeded = AccelerateDrawBatchInternal(is_indexed);',
            '        succeeded = AccelerateDrawBatchInternal(is_indexed, invisible_reason);')
    replace(vulkan, '''        scheduler.Record([this, offset = offset, vertex_count](vk::CommandBuffer cmdbuf) {
            cmdbuf.bindVertexBuffers(0, stream_buffer.Handle(), offset);
            cmdbuf.draw(vertex_count, 1, 0, 0);
        });''', '''        const bool suppress_draw = invisible_reason && RgdsVisibility::NoWriteDraw(invisible_reason);
        scheduler.Record([this, offset = offset, vertex_count, suppress_draw](vk::CommandBuffer cmdbuf) {
            cmdbuf.bindVertexBuffers(0, stream_buffer.Handle(), offset);
            if (!suppress_draw)
                cmdbuf.draw(vertex_count, 1, 0, 0);
        });''')
    replace(vulkan, '''        Surface& color_surface = res_cache.GetSurface(framebuffer->color_id);
        update_queue.AddImageSampler(texture_set, 3, 0, color_surface.CopyImageView(),
''', '''        Surface& color_surface = res_cache.GetSurface(framebuffer->color_id);
        RgdsVisibility::GpuMemory::ReadSpan(color_surface.addr, color_surface.size,
                                           RgdsVisibility::GpuMemory::Color);
        update_queue.AddImageSampler(texture_set, 3, 0, color_surface.CopyImageView(),
''')
    replace(vulkan, '''    src_params.pixel_format = VideoCore::PixelFormatFromGPUPixelFormat(config.color_format);
    src_params.UpdateParams();

    const auto [src_surface_id, src_rect] =
''', '''    src_params.pixel_format = VideoCore::PixelFormatFromGPUPixelFormat(config.color_format);
    src_params.UpdateParams();
    if (RgdsVisibility::Recording()) {
        namespace Trace = RgdsVisibility::GpuMemory;
        if (!src_params.size || src_params.end <= src_params.addr) {
            RgdsVisibility::Opaque(Trace::Lcd);
        } else {
            Trace::ReadSpan(src_params.addr, src_params.size, Trace::Lcd);
        }
    }

    const auto [src_surface_id, src_rect] =
''')

    vertices = video / 'rasterizer_accelerated.cpp'
    include(vertices, '#include "video_core/rasterizer_accelerated.h"\n')
    replace(vertices, '''        const u32 size = count * index_size;
        FlushRegion(address, size);''', '''        const u32 size = count * index_size;
        if (RgdsVisibility::Recording()) {
            namespace Trace = RgdsVisibility::GpuMemory;
            const u64 expected_address = static_cast<u64>(vertex_attributes.GetPhysicalBaseAddress()) +
                                         index_info.offset;
            if (expected_address != address || static_cast<u64>(count) * index_size != size ||
                memory.GetPhysicalRef(address).GetSize() < size) {
                RgdsVisibility::Opaque(Trace::Vertex);
            } else {
                Trace::ReadSpan(address, size, Trace::Vertex);
            }
        }
        FlushRegion(address, size);''')

    cache = video / 'rasterizer_cache/rasterizer_cache.h'
    include(cache, '#include "video_core/renderer_base.h"\n')
    replace(cache, '''    params.UpdateParams();

    const u32 min_width = info.width >> max_level;
''', '''    params.UpdateParams();
    if (RgdsVisibility::Recording() && RgdsVisibility::InDraw()) {
        namespace Trace = RgdsVisibility::GpuMemory;
        if (!params.size || params.end <= params.addr) {
            RgdsVisibility::Opaque(Trace::Texture);
        } else {
            Trace::ReadSpan(params.addr, params.size, Trace::Texture);
        }
    }

    const u32 min_width = info.width >> max_level;
''')
    replace(cache, '''        Surface& surface = slot_surfaces[face_id];
        if (cube.ticks[i] == surface.modification_tick) {''', '''        Surface& surface = slot_surfaces[face_id];
        if (RgdsVisibility::Recording() && RgdsVisibility::InDraw()) {
            namespace Trace = RgdsVisibility::GpuMemory;
            // A cached cube still depends on all its active faces, even in
            // frames where no face has to be copied into the Vulkan cube.
            if (!surface.size || surface.end <= surface.addr || surface.addr != addresses[i]) {
                RgdsVisibility::Opaque(Trace::Texture);
            } else {
                Trace::ReadSpan(surface.addr, surface.size, Trace::Texture);
            }
        }
        if (cube.ticks[i] == surface.modification_tick) {''')
    replace(cache, '''void RasterizerCache<T>::ClearAll(bool flush) {
    const auto flush_interval''', '''void RasterizerCache<T>::ClearAll(bool flush) {
    if (RgdsVisibility::Recording()) {
        RgdsVisibility::Opaque(RgdsVisibility::GpuMemory::CacheReset);
    }
    const auto flush_interval''')
    replace(cache, '''        const auto interval = size <= 8 ? region : region & flush_interval;
        Surface& surface = slot_surfaces[surface_id];''', '''        const auto interval = size <= 8 ? region : region & flush_interval;
        if (RgdsVisibility::Recording() && interval.upper() > interval.lower()) {
            namespace Trace = RgdsVisibility::GpuMemory;
            // Small CPU accesses can trigger download of the whole dirty
            // interval, not just the bytes requested by the access.
            Trace::ReadSpan(interval.lower(), static_cast<u64>(interval.upper()) - interval.lower(),
                            Trace::CpuVisibility);
        }
        Surface& surface = slot_surfaces[surface_id];''')
    replace(cache, '''    const SurfaceInterval invalid_interval(addr, addr + size);

    if (region_owner_id) {''', '''    const SurfaceInterval invalid_interval(addr, addr + size);
    if (!region_owner_id && RgdsVisibility::Recording()) {
        namespace Trace = RgdsVisibility::GpuMemory;
        // An ownerless invalidation is usually before a CPU/DMA write.
        // Treat it as a possible write, never as a guaranteed overwrite.
        Trace::MayWriteSpan(addr, size, Trace::CpuInvalidate);
    }

    if (region_owner_id) {''')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    apply(parser.parse_args().source.resolve())
