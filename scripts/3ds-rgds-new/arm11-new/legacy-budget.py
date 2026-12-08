#!/usr/bin/env python3
"""Give the ARM11 test harness a bounded fallback using Dynarmic's normal dispatcher."""

import argparse
from pathlib import Path


SOURCE = Path("src/core/arm/dynarmic/arm_dynarmic.cpp")
HEADER = Path("src/core/arm/rgds_arm11/legacy-budget.h")
ARM64 = Path("externals/dynarmic/src/dynarmic/backend/arm64")
EMITTER = ARM64 / "emit_arm64_a32.cpp"
CONFIG = ARM64 / "rgds_legacy_budget_config.h"


def replace(contents, old, new):
    if contents.count(old) != 1:
        raise ValueError(f"Expected one legacy CPU budget anchor: {old!r}")
    return contents.replace(old, new, 1)


def install(root):
    source = root / SOURCE
    contents = replace(source.read_text(), '#include "core/memory.h"',
                       '#include "core/memory.h"\n#include "core/arm/rgds_arm11/legacy-budget.h"')
    contents = replace(contents, '''        s64 ticks = parent.GetTimer().GetDowncount();
        return static_cast<u64>(ticks <= 0 ? 0 : ticks);''',
                       '        return RgdsArm11LegacyBudget::TicksRemaining(parent.GetTimer());')
    contents = replace(contents,
                       '    return std::make_unique<Dynarmic::A32::Jit>(config);',
                       '    RgdsArm11LegacyBudget::Configure(config);\n'
                       '    return std::make_unique<Dynarmic::A32::Jit>(config);')
    header = root / HEADER
    header.parent.mkdir(parents=True, exist_ok=True)
    header.write_bytes(Path(__file__).with_name("legacy-budget.h").read_bytes())
    config = root / CONFIG
    config.write_bytes(Path(__file__).with_name("legacy-budget-config.h").read_bytes())
    emitter = root / EMITTER
    emitter.write_text(guard_linked_edges(emitter.read_text()))
    source.write_text(contents)


def guard_linked_edges(contents):
    declaration = ('void EmitA32Terminal(oaknut::CodeGenerator& code, EmitContext& ctx, '
                   'IR::Term::Terminal terminal, IR::LocationDescriptor initial_location, '
                   'bool is_single_step);')
    contents = replace(contents, 'namespace Dynarmic::Backend::Arm64 {',
                       '#include "dynarmic/backend/arm64/rgds_legacy_budget_config.h"\n\n'
                       'namespace Dynarmic::Backend::Arm64 {')
    contents = replace(contents, declaration, '''static void EmitRgdsPacketHalt(oaknut::CodeGenerator& code, oaknut::Label& exit) {
    code.LDAR(Wscratch0, Xhalt);
    code.CBNZ(Wscratch0, exit);
}

static void EmitRgdsPacketExit(oaknut::CodeGenerator& code, EmitContext& ctx, oaknut::Label& exit) {
    if (ctx.conf.enable_cycle_counting) {
        code.CMP(Xticks, 0);
        code.B(LE, exit);
    }
    EmitRgdsPacketHalt(code, exit);
}

''' + declaration)
    # LinkBlock already checks the budget. Its legacy no-cycle path checks the
    # halt flag, and packet mode also checks that flag in the cycle-counted path.
    contents = replace(contents, '''            code.B(LE, fail);
            EmitBlockLinkRelocation(code, ctx, terminal.next, BlockRelocationType::Branch);''',
                       '''            code.B(LE, fail);
            if (RgdsArm11LegacyBudget::Linked()) EmitRgdsPacketHalt(code, fail);
            EmitBlockLinkRelocation(code, ctx, terminal.next, BlockRelocationType::Branch);''')
    contents = replace(contents, '''    if (ctx.conf.HasOptimization(OptimizationFlag::BlockLinking) && !is_single_step) {
        EmitBlockLinkRelocation(code, ctx, terminal.next, BlockRelocationType::Branch);
    }''',
                       '''    if (ctx.conf.HasOptimization(OptimizationFlag::BlockLinking) && !is_single_step) {
        oaknut::Label fail;
        if (RgdsArm11LegacyBudget::Linked()) EmitRgdsPacketExit(code, ctx, fail);
        EmitBlockLinkRelocation(code, ctx, terminal.next, BlockRelocationType::Branch);
        code.l(fail);
    }''')
    contents = replace(contents, '''    if (ctx.conf.HasOptimization(OptimizationFlag::ReturnStackBuffer) && !is_single_step) {
        oaknut::Label fail;
''',
                       '''    if (ctx.conf.HasOptimization(OptimizationFlag::ReturnStackBuffer) && !is_single_step) {
        oaknut::Label fail;
        if (RgdsArm11LegacyBudget::Linked()) EmitRgdsPacketExit(code, ctx, fail);
''')
    return contents


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(SOURCE, EMITTER, sep="\n")
    elif args.created:
        print(HEADER, CONFIG, sep="\n")
    elif args.source is not None:
        install(args.source)
    else:
        parser.error("pass an Azahar source directory")


if __name__ == "__main__":
    main()
