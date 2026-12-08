#!/usr/bin/env python3
"""Pair adjacent A32 guest-register state accesses in the AArch64 JIT."""

import argparse
from pathlib import Path


BACKEND = Path("externals/dynarmic/src/dynarmic/backend/arm64")
EMIT = BACKEND / "emit_arm64.cpp"
A32 = BACKEND / "emit_arm64_a32.cpp"
FILES = (EMIT, A32)


def apply(source):
    files = {path: (source / path).read_text() for path in FILES}

    def replace(path, before, after):
        if files[path].count(before) != 1:
            raise ValueError(f"{path}: unexpected register-pair anchor {before!r}")
        files[path] = files[path].replace(before, after)

    include = '#include "dynarmic/backend/arm64/abi.h"'
    replace(EMIT, include, f"#include <cstdlib>\n#include <string_view>\n\n{include}")
    declaration = "EmittedBlockInfo EmitArm64(oaknut::CodeGenerator& code, IR::Block block,"
    replace(EMIT, declaration, """bool EmitRgdsA32RegisterPair(oaknut::CodeGenerator&, EmitContext&, IR::Inst*, IR::Inst*);

""" + declaration)
    replace(EMIT, """    for (auto iter = block.begin(); iter != block.end(); ++iter) {
        IR::Inst* inst = &*iter;
""", """    static const bool pair_state_access = [] {
        const auto* value = std::getenv("PLUMOS_RGDS_ARM11_REGISTER_PAIRS");
        return value && std::string_view(value) == "1";
    }();
    for (auto iter = block.begin(); iter != block.end(); ++iter) {
        IR::Inst* inst = &*iter;
        if (pair_state_access && !conf.very_verbose_debugging_output) {
            auto next = iter;
            ++next;
            if (next != block.end() && EmitRgdsA32RegisterPair(code, ctx, inst, &*next)) {
                reg_alloc.UpdateAllUses();
                reg_alloc.AssertAllUnlocked();
                iter = next;
                continue;
            }
        }
""")
    a32_include = "#include <mcl/bit/bit_field.hpp>"
    replace(A32, a32_include, f"#include <algorithm>\n#include <utility>\n\n{a32_include}")
    anchor = "template<>\nvoid EmitIR<IR::Opcode::A32GetRegister>"
    replace(A32, anchor, """bool EmitRgdsA32RegisterPair(oaknut::CodeGenerator& code, EmitContext& ctx,
                             IR::Inst* first, IR::Inst* second) {
    using IR::Opcode;
    const auto op = first->GetOpcode();
    if (op != second->GetOpcode() ||
        (op != Opcode::A32GetRegister && op != Opcode::A32SetRegister)) {
        return false;
    }

    const auto a = static_cast<unsigned>(first->GetArg(0).GetA32RegRef());
    const auto b = static_cast<unsigned>(second->GetArg(0).GetA32RegRef());
    if (a + 1 != b && b + 1 != a) {
        return false;
    }
    const auto offset = offsetof(A32JitState, regs) + sizeof(u32) * std::min(a, b);
    if (a > b) {
        std::swap(first, second);
    }

    if (op == Opcode::A32GetRegister) {
        auto one = ctx.reg_alloc.WriteW(first);
        auto two = ctx.reg_alloc.WriteW(second);
        RegAlloc::Realize(one, two);
        code.LDP(one, two, Xstate, offset);
    } else {
        auto first_args = ctx.reg_alloc.GetArgumentInfo(first);
        auto second_args = ctx.reg_alloc.GetArgumentInfo(second);
        auto one = ctx.reg_alloc.ReadW(first_args[1]);
        auto two = ctx.reg_alloc.ReadW(second_args[1]);
        RegAlloc::Realize(one, two);
        code.STP(one, two, Xstate, offset);
    }
    return true;
}

""" + anchor)

    for path, data in files.items():
        (source / path).write_text(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif not args.created:
        if args.source is None:
            parser.error("pass an Azahar source directory")
        apply(args.source)


if __name__ == "__main__":
    main()
