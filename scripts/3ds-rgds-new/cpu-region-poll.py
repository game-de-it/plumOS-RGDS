#!/usr/bin/env python3
"""Count taken polling back-edges for regions with a single safe-form loop body."""

import argparse
import importlib.util
from pathlib import Path


region_script = Path(__file__).with_name("cpu-region.py")
spec = importlib.util.spec_from_file_location("region_overlay", region_script)
region_overlay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(region_overlay)


def install(root: Path) -> None:
    edit = region_overlay.edit
    edit(root, "emit_arm64.h", (
        "    u64 guest_ticks = 0;",
        "    u64 guest_ticks = 0;\n    u64 poll_iterations = 0;\n    u64 poll_guest_ticks = 0;",
    ), (
        "    RgdsRegionCounters* rgds_region_counters = nullptr;",
        "    RgdsRegionCounters* rgds_region_counters = nullptr;\n    bool rgds_poll_stats = false;",
    ))
    edit(root, "a32_address_space.cpp", (
        '" guest_ticks=%" PRIu64',
        '" guest_ticks=%" PRIu64\n'
        '                 " poll_iterations=%" PRIu64 " poll_guest_ticks=%" PRIu64',
    ), (
        "c.guest_ticks",
        "c.guest_ticks, c.poll_iterations, c.poll_guest_ticks",
    ), (
        "        .rgds_region_counters = rgds_region_counters.get(),",
        "        .rgds_region_counters = rgds_region_counters.get(),\n"
        "        .rgds_poll_stats = rgds_region_counters && RgdsOption(\"RGDS_CPU_POLL_STATS\"),",
    ))
    edit(root, "emit_arm64.cpp", (
        '#include "dynarmic/backend/arm64/emit_arm64.h"',
        '#include "dynarmic/backend/arm64/emit_arm64.h"\n'
        '#include "dynarmic/backend/arm64/rgds_cpu_region.h"\n'
        '#include "dynarmic/ir/acc_type.h"',
    ), (
        "static void EmitBody(",
        '''static void AddRegionCounter(oaknut::CodeGenerator& code, u64* counter, size_t amount);

static void EmitPollingTelemetry(oaknut::CodeGenerator& code, EmitContext& ctx) {
    const auto& block = ctx.block;
    const auto terminal = block.GetTerminal();
    const auto* branch = boost::get<IR::Term::If>(&terminal);
    if (!branch || block.GetCondition() != IR::Cond::AL || block.CycleCount() > RgdsRegion::MaxCycles) {
        return;
    }
    const auto taken = RgdsRegion::DirectTarget(branch->then_);
    const auto fallthrough = RgdsRegion::DirectTarget(branch->else_);
    if (!taken || !fallthrough || (*taken == block.Location()) == (*fallthrough == block.Location())) {
        return;
    }
    bool reads = false;
    for (const auto& inst : block) {
        switch (inst.GetOpcode()) {
        case IR::Opcode::A32ReadMemory8:
        case IR::Opcode::A32ReadMemory16:
        case IR::Opcode::A32ReadMemory32:
        case IR::Opcode::A32ReadMemory64:
            if (inst.GetArg(2).GetAccType() != IR::AccType::NORMAL) {
                return;
            }
            reads = true;
            break;
        case IR::Opcode::PushRSB:
            return;
        default:
            if (!RgdsRegion::Allowed(inst)) {
                return;
            }
        }
    }
    if (!reads) {
        return;
    }
    auto update = [&] {
        AddRegionCounter(code, &ctx.conf.rgds_region_counters->poll_iterations, 1);
        AddRegionCounter(code, &ctx.conf.rgds_region_counters->poll_guest_ticks, block.CycleCount());
    };
    auto pass = EmitA32Cond(code, ctx, branch->if_);
    if (*fallthrough == block.Location()) {
        update();
        code.l(pass);
    } else {
        oaknut::Label done;
        code.B(done);
        code.l(pass);
        update();
        code.l(done);
    }
}

static void EmitBody(''',
    ), (
        '    EmitAddCycles(code, ctx, block.CycleCount());',
        '''    EmitAddCycles(code, ctx, block.CycleCount());
    if (conf.rgds_poll_stats) {
        EmitPollingTelemetry(code, ctx);
    }''',
    ))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    install(parser.parse_args().source)
