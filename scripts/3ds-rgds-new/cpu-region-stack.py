#!/usr/bin/env python3
"""Add optional guarded stack reads to the ARM11 region backend."""

import argparse
from pathlib import Path

BACKEND = Path('externals/dynarmic/src/dynarmic/backend/arm64')
CREATED = 'rgds_cpu_region_stack.h'


def edit(base, filename, *changes):
    path = base / filename
    contents = path.read_text()
    for before, after in changes:
        if contents.count(before) != 1:
            raise ValueError(f'Expected one Dynarmic stack anchor: {before!r}')
        contents = contents.replace(before, after)
    path.write_text(contents)


def install(root):
    base = root / BACKEND
    edit(base, 'emit_arm64.h', (
        '    u64 guest_ticks = 0;',
        '''    u64 guest_ticks = 0;
    u64 stack_compiled = 0;
    u64 stack_executed = 0;'''
    ))
    edit(base, 'a32_address_space.cpp', (
        '''                 " blocks=%" PRIu64 " executed=%" PRIu64 " fallback=%" PRIu64 " guest_ticks=%" PRIu64 "\\n",''',
        '''                 " blocks=%" PRIu64 " executed=%" PRIu64 " fallback=%" PRIu64 " guest_ticks=%" PRIu64
                 " stack_compiled=%" PRIu64 " stack_executed=%" PRIu64 "\\n",'''
    ), (
        '                 rgds_region_enabled, c.compiled, c.blocks, c.executed, c.fallback, c.guest_ticks);',
        '''                 rgds_region_enabled, c.compiled, c.blocks, c.executed, c.fallback, c.guest_ticks,
                 c.stack_compiled, c.stack_executed);'''
    ))
    edit(base, 'rgds_cpu_region.h', (
        '#include "dynarmic/frontend/A32/a32_types.h"',
        '''#include "dynarmic/backend/arm64/rgds_cpu_region_stack.h"
#include "dynarmic/frontend/A32/a32_types.h"'''
    ), (
        'inline bool AllowedBlock(const Block& block, u32 page) {',
        '''inline bool AllowedBlock(const Block& block, u32 page, bool allow_stack) {
    const auto allowed = [allow_stack](const IR::Inst& inst) {
        return Allowed(inst) || (allow_stack && RgdsStack::ReadSize(inst.GetOpcode()));
    };'''
    ), (
        'block.size() <= MaxIrInstructions && std::all_of(block.begin(), block.end(), Allowed) &&',
        '''block.size() <= MaxIrInstructions && std::all_of(block.begin(), block.end(), allowed) &&
           (!allow_stack || RgdsStack::Inspect(block)) &&'''
    ), (
        '    if (!AllowedBlock(ordinary, page) || !DirectTarget(ordinary.GetTerminal())) {',
        '''    const bool allow_stack = conf.page_table && !conf.fastmem_pointer &&
                             !conf.absolute_offset_page_table && !conf.page_table_pointer_mask_bits &&
                             !conf.check_halt_on_memory_access && RgdsStack::Requested();
    if (!AllowedBlock(ordinary, page, allow_stack) || !DirectTarget(ordinary.GetTerminal())) {'''
    ), (
        'if (!AllowedBlock(*region, page)) {',
        'if (!AllowedBlock(*region, page, allow_stack)) {'
    ), (
        'if (!AllowedBlock(next, page) || next.CycleCount()',
        'if (!AllowedBlock(next, page, allow_stack) || next.CycleCount()'
    ), (
        '    if (blocks == 1) {',
        '    if (blocks == 1 || (allow_stack && !RgdsStack::Inspect(*region))) {'
    ))
    edit(base, 'emit_arm64.cpp', (
        '#include "dynarmic/backend/arm64/abi.h"',
        '''#include "dynarmic/backend/arm64/abi.h"
#include "dynarmic/backend/arm64/a32_jitstate.h"
#include "dynarmic/backend/arm64/rgds_cpu_region_stack.h"
#include "dynarmic/ir/opt/passes.h"'''
    ), (
        '''static void EmitBody(oaknut::CodeGenerator& code, IR::Block& block, const EmitConfig& conf,
                     FastmemManager& fastmem_manager, EmittedBlockInfo& ebi) {''',
        '''static void EmitStackGuard(oaknut::CodeGenerator& code, const RgdsStack::ReadSpan& span,
                           oaknut::Label& fallback) {
    code.LDR(Wscratch0, Xstate, offsetof(A32JitState, regs) + 13 * sizeof(u32));
    if (span.alignment > 1) {
        code.TST(Wscratch0, span.alignment - 1);
        code.B(NE, fallback);
    }
    code.AND(Wscratch1, Wscratch0, 0xfff);
    if (span.first < 0) {
        code.CMP(Wscratch1, -span.first);
        code.B(LO, fallback);
    }
    if (span.end > 0) {
        code.CMP(Wscratch1, 4096 - span.end);
        code.B(HI, fallback);
    }
    code.UBFX(Xscratch0, Xscratch0, 12, 20);
    code.LDR(Xscratch0, Xpagetable, Xscratch0, LSL, 3);
    code.CBZ(Xscratch0, fallback);
    // Xfastmem is otherwise unused: this path requires fastmem disabled.
    code.ADD(Xfastmem, Xscratch0, Xscratch1);
}

static void EmitStackRead(oaknut::CodeGenerator& code, EmitContext& ctx,
                          IR::Inst* inst, u32 width) {
    auto args = ctx.reg_alloc.GetArgumentInfo(inst);
    const s32 offset = std::bit_cast<s32>(args[1].GetImmediateU32());
    if (width == 8) {
        auto value = ctx.reg_alloc.WriteX(inst);
        RegAlloc::Realize(value);
        if (offset >= 0) {
            code.LDR(*value, Xfastmem, offset);
        } else {
            code.LDUR(*value, Xfastmem, offset);
        }
        return;
    }
    auto value = ctx.reg_alloc.WriteW(inst);
    RegAlloc::Realize(value);
    switch (width) {
    case 1:
        if (offset >= 0) {
            code.LDRB(*value, Xfastmem, offset);
        } else {
            code.LDURB(*value, Xfastmem, offset);
        }
        break;
    case 2:
        if (offset >= 0) {
            code.LDRH(*value, Xfastmem, offset);
        } else {
            code.LDURH(*value, Xfastmem, offset);
        }
        break;
    default:
        if (offset >= 0) {
            code.LDR(*value, Xfastmem, offset);
        } else {
            code.LDUR(*value, Xfastmem, offset);
        }
        break;
    }
}

static void EmitBody(oaknut::CodeGenerator& code, IR::Block& block, const EmitConfig& conf,
                     FastmemManager& fastmem_manager, EmittedBlockInfo& ebi, bool guarded_stack = false) {'''
    ), (
        '        switch (inst->GetOpcode()) {\n#define OPCODE',
        '''        const u32 stack_width = guarded_stack ? RgdsStack::ReadSize(inst->GetOpcode()) : 0;
        if (stack_width) {
            EmitStackRead(code, ctx, inst, stack_width);
            reg_alloc.UpdateAllUses();
            reg_alloc.AssertAllUnlocked();
            continue;
        }
        switch (inst->GetOpcode()) {
#define OPCODE'''
    ), (
        '    if (region) {\n        oaknut::Label fallback;',
        '''    const auto stack = region ? RgdsStack::Inspect(*region) : std::nullopt;
    if (region && !stack) {
        region.reset();
    }
    if (region) {
        oaknut::Label fallback;'''
    ), (
        '        code.B(LE, fallback);\n        auto* counters = conf.rgds_region_counters;',
        '''        code.B(LE, fallback);
        if (stack->reads_stack) {
            EmitStackGuard(code, *stack, fallback);
            RgdsStack::Relativize(*region);
            Optimization::DeadCodeElimination(*region);
            Optimization::NamingPass(*region);
            Optimization::VerificationPass(*region);
        }
        auto* counters = conf.rgds_region_counters;'''
    ), (
        '            AddRegionCounter(code, &counters->guest_ticks, region->CycleCount());',
        '''            AddRegionCounter(code, &counters->guest_ticks, region->CycleCount());
            if (stack->reads_stack) {
                ++counters->stack_compiled;
                AddRegionCounter(code, &counters->stack_executed, 1);
            }'''
    ), (
        '        EmitBody(code, *region, conf, fastmem_manager, ebi);',
        '        EmitBody(code, *region, conf, fastmem_manager, ebi, stack->reads_stack);'
    ))
    (base / CREATED).write_bytes(Path(__file__).with_name('cpu-region-stack.h').read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', nargs='?', type=Path)
    parser.add_argument('--created', action='store_true')
    args = parser.parse_args()
    if args.created:
        print(BACKEND / CREATED)
    elif args.source is None:
        parser.error('pass the Azahar source directory')
    else:
        install(args.source)


if __name__ == '__main__':
    main()
