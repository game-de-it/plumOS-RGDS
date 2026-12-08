#!/usr/bin/env python3
"""Record guest GPU command boundaries, transfer visibility and the run counters."""

from pathlib import Path
import shutil
import sys


src = Path(sys.argv[1])
header = 'video_core/rgds_visibility.h'
shutil.copyfile(Path(__file__).with_name('visibility.h'), src / header)


def change(filename, before, after):
    path = src / filename
    original = path.read_text()
    count = original.count(before)
    if count != 1:
        raise ValueError(f'{filename}: expected one anchor, got {count}: {before!r}')
    path.write_text(original.replace(before, after, 1))


def include(filename, anchor):
    change(filename, anchor, anchor + f'\n#include "{header}"')


gpu = 'video_core/gpu.cpp'
include(gpu, '#include "core/core_timing.h"')
change(gpu, '    // Present renderered frame.\n', '''    RgdsVisibility::FrameBoundary();
    // Present renderered frame.
''')
change(gpu, '''    case CommandId::RequestDma: {
        impl->system.Memory().RasterizerFlushVirtualRegion(''', '''    case CommandId::RequestDma: {
        if (RgdsVisibility::Recording()) {
            // CopyBlock follows the current process page table, which may have
            // aliases. The CPU block observer records the underlying ranges.
            const auto record_vram_alias = [](VAddr address, u32 size, bool writing) {
                if (address >= Memory::VRAM_VADDR && address < Memory::VRAM_VADDR_END) {
                    const PAddr physical = address - Memory::VRAM_VADDR + Memory::VRAM_PADDR;
                    if (writing) {
                        RgdsVisibility::Write(physical, size, 12);
                    } else {
                        RgdsVisibility::Read(physical, size, 12);
                    }
                }
            };
            record_vram_alias(command.dma_request.source_address, command.dma_request.size, false);
            record_vram_alias(command.dma_request.dest_address, command.dma_request.size, true);
        }
        impl->system.Memory().RasterizerFlushVirtualRegion(''')
change(gpu, '''    if (!impl->rasterizer->AccelerateFill(config)) {
        impl->sw_blitter->MemoryFill(config);
    }''', '''    if (!impl->rasterizer->AccelerateFill(config)) {
        if (RgdsVisibility::Recording() && config.GetEndAddress() > config.GetStartAddress() &&
            RgdsVisibility::TouchesVram(config.GetStartAddress(),
                                       config.GetEndAddress() - config.GetStartAddress())) {
            RgdsVisibility::Opaque(11);
        }
        impl->sw_blitter->MemoryFill(config);
    }''')
for call, source, depth in (('TextureCopy', 10, 12), ('DisplayTransfer', 9, 16)):
    indent = ' ' * depth
    context = indent + f'impl->sw_blitter->{call}(config);'
    change(gpu, context, '\n'.join((
        indent + 'if (RgdsVisibility::Recording() &&',
        indent + '    (config.IsInputVRAM() || config.IsOutputVRAM())) {',
        indent + f'    RgdsVisibility::Opaque({source});',
        indent + '}',
        context,
    )))

pica = 'video_core/pica/pica_core.cpp'
include(pica, '#include "video_core/pica/pica_core.h"')
change(pica, '''    cmd_list.Reset(list, head, size);

    bool stop_requested''', '''    RgdsVisibility::Read(list, size, 8);
    cmd_list.Reset(list, head, size);

    bool stop_requested''')
change(pica, '''    cmd_list.Reset(list, head, size);

    auto process_write''', '''    RgdsVisibility::Read(list, size, 8);
    cmd_list.Reset(list, head, size);

    auto process_write''')
change(pica, '''        cmd_list.Reset(addr, head, size);
        break;''', '''        RgdsVisibility::Read(addr, size, 8);
        cmd_list.Reset(addr, head, size);
        break;''')
change(pica, '''            if (head != nullptr) {
                cmd_list.Reset(addr, head, size);''', '''            if (head != nullptr) {
                RgdsVisibility::Read(addr, size, 8);
                cmd_list.Reset(addr, head, size);''')
change(pica, 'void PicaCore::DrawImmediate() {', '''void PicaCore::DrawImmediate() {
    const RgdsVisibility::Draw visibility_draw;
    RgdsVisibility::Opaque(14);''')
change(pica, '''    // Attempt to use hardware vertex shaders if possible.
    if (accelerate_draw''', '''    const RgdsVisibility::Draw visibility_draw;
    // Attempt to use hardware vertex shaders if possible.
    if (accelerate_draw''')
change(pica, '    LoadVertices(is_indexed);', '''    RgdsVisibility::Opaque(14);
    LoadVertices(is_indexed);''')

cache = 'video_core/rasterizer_cache/rasterizer_cache.h'
include(cache, '#include "video_core/rasterizer_cache/rasterizer_cache_base.h"')
change(cache, '''    runtime.CopyTextures(src_surface, dst_surface, texture_copy);

    InvalidateRegion(dst_params.addr, dst_params.size, dst_surface_id);''', '''    if (RgdsVisibility::Recording()) {
        // The input hull includes gaps. A gapped destination can preserve its
        // original bytes and must not kill dependencies on those bytes.
        RgdsVisibility::Read(src_params.addr, src_params.size, 10);
        RgdsVisibility::Write(dst_params.addr, dst_params.size, 10);
    }
    runtime.CopyTextures(src_surface, dst_surface, texture_copy);

    InvalidateRegion(dst_params.addr, dst_params.size, dst_surface_id);''')
change(cache, '''    runtime.BlitTextures(src_surface, dst_surface, texture_blit);

    InvalidateRegion(dst_params.addr, dst_params.size, dst_surface_id);''', '''    if (RgdsVisibility::Recording()) {
        // The source parameters describe the sampled rectangle and its stride.
        // Log the selected surface too, conservatively covering alignment and aliasing.
        RgdsVisibility::Read(src_surface.addr, src_surface.size, 9);
        RgdsVisibility::Write(dst_params.addr, dst_params.size, 9);
    }
    runtime.BlitTextures(src_surface, dst_surface, texture_blit);

    InvalidateRegion(dst_params.addr, dst_params.size, dst_surface_id);''')
change(cache, '''    RegisterSurface(fill_surface_id);
    InvalidateRegion(fill_surface.addr, fill_surface.size, fill_surface_id);''', '''    RegisterSurface(fill_surface_id);
    if (fill_surface.end > fill_surface.addr) {
        RgdsVisibility::Overwrite(fill_surface.addr, fill_surface.size, 11);
    }
    InvalidateRegion(fill_surface.addr, fill_surface.size, fill_surface_id);''')

scheduler = 'video_core/rgds_frame_scheduler.h'
include(scheduler, '#include <string_view>')
change(scheduler, '''    std::fprintf(stderr, "RGDS NEW FRAME %llu %llu %llu %llu %llu 0\\n", MonotonicUs(),
                 counters.vblanks, counters.upper_swaps, counters.lower_swaps, counters.draws);''',
       '''    std::fprintf(stderr, "RGDS NEW FRAME %llu %llu %llu %llu %llu %llu\\n", MonotonicUs(),
                 counters.vblanks, counters.upper_swaps, counters.lower_swaps, counters.draws,
                 RgdsVisibility::skipped_draws);''')
