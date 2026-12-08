#!/usr/bin/env python3
"""Record the PICA's actual vertex/index inputs and decoded draw-state packets."""

import argparse
from pathlib import Path


VIDEO = Path("src/video_core")
VULKAN = VIDEO / "renderer_vulkan/vk_rasterizer.cpp"
ACCELERATED = VIDEO / "rasterizer_accelerated.cpp"
PICA = VIDEO / "pica/pica_core.cpp"
SOFTWARE = VIDEO / "pica/vertex_loader.cpp"
FILES = (VULKAN, ACCELERATED, PICA, SOFTWARE)
HEADER = VIDEO / "rgds_prep_pica.h"


def install(root: Path) -> None:
    updates = {name: (root / name).read_text() for name in FILES}

    def replace(name, before, after):
        matches = updates[name].count(before)
        if matches != 1:
            raise ValueError(f"{name}: expected one PICA tracing anchor, found {matches}: {before!r}")
        updates[name] = updates[name].replace(before, after, 1)

    for name, include in (
        (VULKAN, '#include "video_core/renderer_vulkan/vk_scheduler.h"'),
        (ACCELERATED, '#include "video_core/rasterizer_accelerated.h"'),
        (PICA, '#include "video_core/pica/vertex_loader.h"'),
        (SOFTWARE, '#include "video_core/pica/vertex_loader.h"'),
    ):
        replace(name, include, include + '\n#include "video_core/rgds_prep_pica.h"')

    replace(VULKAN, "        const u8* src_ptr = src_ref.GetPtr();", """\
        const u8* src_ptr = src_ref.GetPtr();
        if (RgdsPrepPica::Recording()) [[unlikely]] {
            const u64 expected_addr = static_cast<u64>(base_address) + loader.data_offset +
                                      static_cast<u64>(vs_input_index_min) * loader.byte_count;
            const u64 expected_size = static_cast<u64>(loader.byte_count) * vertex_num;
            if (expected_addr == data_addr && expected_size == data_size &&
                src_ref.GetSize() >= data_size) {
                RgdsPrepPica::Range(RgdsPrepPica::VertexInput, data_addr, src_ptr, data_size);
            }
        }""")

    replace(ACCELERATED, """\
        const u32 size = count * index_size;
        FlushRegion(address, size);""", """\
        const u32 size = count * index_size;
        FlushRegion(address, size);
        if (RgdsPrepPica::Recording()) [[unlikely]] {
            const u64 expected_addr = static_cast<u64>(vertex_attributes.GetPhysicalBaseAddress()) +
                                      index_info.offset;
            if (expected_addr == address && static_cast<u64>(count) * index_size == size &&
                memory.GetPhysicalRef(address).GetSize() >= size) {
                RgdsPrepPica::Range(RgdsPrepPica::IndexInput, address, index_address_8, size);
            }
        }""")

    replace(PICA, "    const bool index_u16 = index_info.format != 0;", """\
    const bool index_u16 = index_info.format != 0;
    if (is_indexed && RgdsPrepPica::Recording()) [[unlikely]] {
        const u64 address = static_cast<u64>(base_address) + index_info.offset;
        const u64 size = static_cast<u64>(pipeline.num_vertices) * (index_u16 ? 2 : 1);
        if (address <= UINT32_MAX && memory.GetPhysicalRef(static_cast<u32>(address)).GetSize() >= size) {
            RgdsPrepPica::Range(RgdsPrepPica::IndexInput, static_cast<u32>(address),
                                index_address_8, size);
        }
    }""")

    replace(SOFTWARE, "        switch (vertex_attribute_formats[i]) {", """\
        if (RgdsPrepPica::Recording()) [[unlikely]] {
            const u64 address = static_cast<u64>(base_address) + vertex_attribute_sources[i] +
                                static_cast<u64>(vertex_attribute_strides[i]) * vertex;
            const auto size = PipelineRegs::GetFormatBytes(vertex_attribute_formats[i]) *
                              vertex_attribute_elements[i];
            if (address == source_addr) {
                const auto ref = memory.GetPhysicalRef(source_addr);
                if (ref.GetSize() >= size) {
                    RgdsPrepPica::Range(RgdsPrepPica::VertexInput, source_addr, ref.GetPtr(), size);
                }
            }
        }

        switch (vertex_attribute_formats[i]) {""")

    anchor = "void PicaCore::ProcessCmdList(PAddr list, u32 size, bool ignore_list) [[hot]] {"
    # The lambdas are scoped to each invocation's active list, including its nested jumps.
    replace(PICA, anchor, anchor + """
    const auto is_draw_state = [](u32 id) {
        if (id >= PICA_REG_INDEX(rasterizer) &&
            id < PICA_REG_INDEX(vs) + sizeof(ShaderRegs) / sizeof(u32)) {
            // Draw and command-list controls are not positive evidence of state setup.
            return id != PICA_REG_INDEX(pipeline.trigger_draw) &&
                   id != PICA_REG_INDEX(pipeline.trigger_draw_indexed) &&
                   id != PICA_REG_INDEX(pipeline.restart_primitive) &&
                   (id < PICA_REG_INDEX(pipeline.command_buffer) ||
                    id >= PICA_REG_INDEX(pipeline.command_buffer) +
                              sizeof(PipelineRegs::command_buffer) / sizeof(u32));
        }
        return false;
    };
    const auto trace_state = [this](u32 start, u32 words) {
        const u64 address = static_cast<u64>(cmd_list.addr) + start * sizeof(u32);
        if (cmd_list.head && start <= cmd_list.length && words <= cmd_list.length - start &&
            address <= UINT32_MAX) {
            RgdsPrepPica::Range(RgdsPrepPica::DrawState, static_cast<u32>(address),
                                cmd_list.head + start, words * sizeof(u32));
        }
    };
""")

    replace(PICA, "                if (run > 0) {", """\
                if (run > 0) {
                    if (RgdsPrepPica::Recording()) [[unlikely]] {
                        // Record contiguous qualifying pairs together within the decoded batch.
                        u32 first = 0;
                        u32 pairs = 0;
                        for (u32 i = 0; i < run; ++i) {
                            if (masks[i] && is_draw_state(ids[i])) {
                                if (pairs++ == 0) {
                                    first = i;
                                }
                            } else if (pairs) {
                                trace_state(cmd_list.current_index + 2 * first, 2 * pairs);
                                pairs = 0;
                            }
                        }
                        if (pairs) {
                            trace_state(cmd_list.current_index + 2 * first, 2 * pairs);
                        }
                    }""")

    replace(PICA, """\
        // Write to the requested PICA register.
        WriteInternalReg(header.cmd_id, value, header.parameter_mask, stop_requested);""", """\
        // Write to the requested PICA register.
        if (RgdsPrepPica::Recording() && header.parameter_mask &&
            is_draw_state(header.cmd_id)) [[unlikely]] {
            trace_state(cmd_list.current_index - 2, 2);
        }
        WriteInternalReg(header.cmd_id, value, header.parameter_mask, stop_requested);""")

    replace(PICA, """\
        if (count == 0)
            continue;

        if (debug_context) [[unlikely]] {""", """\
        if (count == 0)
            continue;

        if (RgdsPrepPica::Recording() && !stop_requested && header.parameter_mask) [[unlikely]] {
            if (!header.group_commands && is_draw_state(header.cmd_id)) {
                trace_state(cmd_list.current_index, count);
            } else if (header.group_commands) {
                // A control write may jump to another list or terminate decoding.
                // Prefixes up to the first control are enough for positive attribution.
                u32 state_words = 0;
                while (state_words < count &&
                       is_draw_state(header.cmd_id + state_words + 1)) {
                    ++state_words;
                }
                if (state_words) {
                    trace_state(cmd_list.current_index, state_words);
                }
            }
        }

        if (debug_context) [[unlikely]] {""")

    for name, text in updates.items():
        (root / name).write_text(text)
    (root / HEADER).write_bytes(Path(__file__).with_name("prep-pica.h").read_bytes())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        print(HEADER)
    elif args.source is None:
        parser.error("pass an Azahar source directory")
    else:
        install(args.source)


if __name__ == "__main__":
    main()
