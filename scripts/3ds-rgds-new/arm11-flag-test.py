#!/usr/bin/env python3
"""Use an ordinary host bit test for ARM11 predicates that read one CPSR flag."""

import argparse
from pathlib import Path


SOURCE = Path("externals/dynarmic/src/dynarmic/backend/arm64/emit_arm64_a32.cpp")
PREDICATE = """    // TODO: Flags in host flags
    code.LDR(Wscratch0, Xstate, offsetof(A32JitState, cpsr_nzcv));
    code.MSR(oaknut::SystemReg::NZCV, Xscratch0);
    code.B(static_cast<oaknut::Cond>(cond), pass);"""
FLAG_TEST = """    code.LDR(Wscratch0, Xstate, offsetof(A32JitState, cpsr_nzcv));
    static const bool use_bit_test = [] {
        const auto* value = std::getenv("PLUMOS_RGDS_ARM11_FLAG_TEST");
        return value && std::string_view(value) == "1";
    }();
    if (use_bit_test) {
        // Guest flags live in A32JitState at block entry and after the IR.
        // The host flags produced here are only live until this branch.
        const auto branch_on_flag = [&](u32 bit, bool set) {
            code.TST(Wscratch0, 1U << bit);
            code.B(set ? oaknut::Cond::NE : oaknut::Cond::EQ, pass);
        };
        switch (cond) {
        case IR::Cond::EQ: branch_on_flag(30, true); return pass;
        case IR::Cond::NE: branch_on_flag(30, false); return pass;
        case IR::Cond::CS: branch_on_flag(29, true); return pass;
        case IR::Cond::CC: branch_on_flag(29, false); return pass;
        case IR::Cond::MI: branch_on_flag(31, true); return pass;
        case IR::Cond::PL: branch_on_flag(31, false); return pass;
        case IR::Cond::VS: branch_on_flag(28, true); return pass;
        case IR::Cond::VC: branch_on_flag(28, false); return pass;
        default: break;
        }
    }
    code.MSR(oaknut::SystemReg::NZCV, Xscratch0);
    code.B(static_cast<oaknut::Cond>(cond), pass);"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--files", action="store_true")
    modes.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(SOURCE)
    elif not args.created:
        if args.source is None:
            parser.error("pass an Azahar source directory")
        file = args.source / SOURCE
        content = file.read_text()
        include = "#include <mcl/bit/bit_field.hpp>"
        if content.count(PREDICATE) != 1 or content.count(include) != 1:
            raise ValueError(f"unexpected A32 predicate implementation in {file}")
        file.write_text(content.replace(include, f"#include <cstdlib>\n#include <string_view>\n\n{include}")
                        .replace(PREDICATE, FLAG_TEST))


if __name__ == "__main__":
    main()
