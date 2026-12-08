#!/usr/bin/env python3
"""Apply diagnostic Vulkan draw cutoffs after the other RGDS overlays."""

import argparse
from pathlib import Path


HEADER = '#include "video_core/rgds_fps_probe.h"'


def apply(source: Path) -> None:
    path = source / 'video_core/renderer_vulkan/vk_rasterizer.cpp'
    contents = path.read_text()
    if HEADER in contents:
        return

    def replace(before: str, after: str) -> None:
        nonlocal contents
        count = contents.count(before)
        if count != 1:
            raise ValueError(f'{path}: expected one FPS probe anchor, found {count}: {before!r}')
        contents = contents.replace(before, after, 1)

    replace('#include "video_core/pica/pica_core.h"',
            HEADER + '\n#include "video_core/pica/pica_core.h"')
    replace('''struct DrawParams {
''', '''bool ProbeDropsDraw(bool (*drop)(), auto& requested, auto& skipped) {
    if (!RgdsFpsProbe::Enabled()) {
        return false;
    }
    ++requested;
    const bool omit = drop();
    skipped += omit;
    return omit;
}

bool ProbeDropsRaster() {
    return ProbeDropsDraw(RgdsFpsProbe::DropRaster, RgdsFpsProbe::counters.raster_requested,
                          RgdsFpsProbe::counters.raster_skipped);
}

bool ProbeDropsSubmission() {
    return ProbeDropsDraw(RgdsFpsProbe::DropSubmit, RgdsFpsProbe::counters.submit_requested,
                          RgdsFpsProbe::counters.submit_skipped);
}

struct DrawParams {
''')

    replace('''    if (!SetupGeometryShader()) {
        return false;
    }

    return Draw(true, is_indexed);''', '''    if (!SetupGeometryShader()) {
        return false;
    }

    // Keep vertex validation and shader eligibility checks so any PICA software fallback
    // still runs. Discard only a draw that has committed to the hardware path.
    if (vertex_batch.empty() && ProbeDropsRaster()) {
        return true;
    }
    return Draw(true, is_indexed);''')
    replace('''void RasterizerVulkan::DrawTriangles() {
    if (vertex_batch.empty()) {
        return;
    }

    pipeline_info.state.rasterization.topology''', '''void RasterizerVulkan::DrawTriangles() {
    if (vertex_batch.empty()) {
        return;
    }

    // The PICA software vertex and geometry stages already ran. Consume only their
    // Vulkan-side batch, without carrying its triangles into a later VBlank.
    if (ProbeDropsRaster()) {
        vertex_batch.clear();
        return;
    }

    pipeline_info.state.rasterization.topology''')

    # The visibility overlay already captures its own omission flag at these two draw sites.
    # Match the exact existing capture in either combination and keep its semantics.
    has_visibility = 'bool RasterizerVulkan::AccelerateDrawBatchInternal(bool is_indexed, ' in contents
    visibility_capture = ', suppress_draw' if has_visibility else ''
    eligible_submission = '!suppress_draw && ' if has_visibility else ''
    for indent, captured in (('    ', 'this, params'),
                             ('        ', 'this, offset = offset, vertex_count')):
        capture = f'{indent}scheduler.Record([{captured}{visibility_capture}]'
        replace(capture, f'{indent}const bool probe_omit = {eligible_submission}'
                         f'ProbeDropsSubmission();\n'
                         f'{indent}scheduler.Record([{captured}{visibility_capture}, probe_omit]')

    # The captured decision belongs to the guest frame that queued the command, even when the
    # Vulkan scheduler records it later. Pipeline and buffer bindings still run on that thread.
    replace('''        if (params.is_indexed) {
            cmdbuf.drawIndexed''', '''        if (probe_omit) {
            return;
        }
        if (params.is_indexed) {
            cmdbuf.drawIndexed''')
    software_draw = '''            if (!suppress_draw)
                cmdbuf.draw(vertex_count, 1, 0, 0);''' if has_visibility else '''            cmdbuf.draw(vertex_count, 1, 0, 0);'''
    condition = '!suppress_draw && !probe_omit' if has_visibility else '!probe_omit'
    replace(software_draw, f'''            if ({condition}) {{
                cmdbuf.draw(vertex_count, 1, 0, 0);
            }}''')
    path.write_text(contents)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='Azahar src directory')
    apply(parser.parse_args().source)
