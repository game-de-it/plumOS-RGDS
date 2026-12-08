#include "jit.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace {

using RgdsArm11::NativeBlock;
using RgdsArm11::State;
using u32 = std::uint32_t;

void Check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

void Equal(const State& have, const State& expected, const char* message) {
    Check(std::ranges::equal(have.r, expected.r) && have.cpsr == expected.cpsr &&
              std::ranges::equal(have.s, expected.s) && have.fpscr == expected.fpscr &&
              have.fpexc == expected.fpexc,
          message);
}

NativeBlock Compile(std::span<const u32> words) {
    auto native = NativeBlock::Compile(words, false, false, false, true);
    Check(native.has_value() && native->UsesVfp() && native->InstructionCount() == words.size(),
          "Native ARM VFP instruction did not compile");
    return std::move(*native);
}

void StatusAndTransfers() {
    constexpr u32 words[] = {
        0xeef1fa10, // VMRS APSR_nzcv, FPSCR
        0x13a0307b, // MOVNE r3, #123, using the flags just moved from FPSCR
        0xee041a10, // VMOV s8, r1
        0xee142a10, // VMOV r2, s8
        0xec454b13, // VMOV d3, r4, r5
        0xec576b13, // VMOV r6, r7, d3
        0xeef18a10, // VMRS r8, FPSCR
        0x0eb00a44, // VMOVEQ s0, s8, which should be skipped
        0xeeb11ac3, // VSQRT s2, s6
    };
    State state;
    state.r[15] = 0x100;
    state.r[1] = 0x6767234a;
    state.r[4] = std::bit_cast<u32>(4.0f);
    state.r[5] = 0x3435aa23;
    state.cpsr = 0x48090010;
    state.fpexc = 1u << 30;
    state.fpscr = 0x20000010;
    auto expected = state;
    for (const u32 word : words) {
        auto result = RgdsArm11::StepArm(expected, {}, word);
        if (result == RgdsArm11::StepResult::Unsupported) {
            result = RgdsArm11::StepVfp(expected, {}, word);
        }
        Check(result == RgdsArm11::StepResult::Executed, "VFP interpreter rejected shared fixture");
    }
    auto block = Compile(words);
    Check(block.WritesVfpRegisters() && block.WritesFpscr() && block.Run(state),
          "VFP block failed to run");
    Equal(state, expected, "VFP transfer, status or conditional execution mismatch");
    for (const auto unavailable : {0u, 1u << 31, 3u << 30}) {
        auto disabled = state;
        disabled.fpexc = unavailable;
        const auto before = disabled;
        Check(!block.AllowsVfpState(disabled) && !block.Run(disabled), "Accepted disabled VFP state");
        Equal(disabled, before, "Rejected VFP block changed guest state");
    }
}

void ArithmeticAndComparison() {
    State state;
    state.fpexc = 1u << 30;
    state.r[15] = 0x100;
    state.s[0] = std::bit_cast<u32>(-1.0f);
    state.s[1] = 0x3f800001; // 1 + 2^-23
    state.s[2] = 0x3f7ffffe; // 1 - 2^-23
    state.s[3] = std::bit_cast<u32>(0.0f);
    state.s[4] = 0x7fc00000;
    constexpr u32 words[] = {
        0xee000a81, // VMLA s0, s1, s2, with independently rounded multiply and add
        0xeeb40a42, // VCMP s0, s4 (quiet comparison does not signal quiet NaNs)
        0xeef13a10, // VMRS r3, FPSCR, before signaling comparison
        0xeeb40ac2, // VCMPE s0, s4
        0xeef1fa10, // VMRS APSR_nzcv, FPSCR
        0x63a06005, // MOVVS r6, #5
    };
    const auto block = Compile(words);
    Check(block.Run(state), "AArch64 scalar processing failed");
    Check(state.s[0] == 0 && state.r[3] == 0x30000010 && state.fpscr == 0x30000011 &&
              state.cpsr == 0x30000010 && state.r[6] == 5 && state.r[15] == 0x118,
          "Non-fused multiply, unordered comparison or cumulative exceptions mismatch");

    const auto add = Compile(std::array{0xee300a81u}); // VADD s0, s1, s2
    state.s[1] = std::bit_cast<u32>(1.0f);
    state.s[2] = std::bit_cast<u32>(0x1p-24f);
    state.fpscr = 0x00400000u; // Round toward positive infinity.
    Check(add.Run(state) && state.s[0] == 0x3f800001 && state.fpscr == 0x00400010,
          "Guest rounding mode or inexact condition was lost");

    const auto double_add = Compile(std::array{0xee310b02u}); // VADD d0, d1, d2
    state.fpscr = 0;
    state.s[2] = 0;
    state.s[3] = 0x3ff00000; // 1.0 in d1
    state.s[4] = 0;
    state.s[5] = 0x40000000; // 2.0 in d2
    Check(double_add.Run(state) && state.s[0] == 0 && state.s[1] == 0x40080000,
          "Double-precision guest register-bank transfer or addition failed");
    for (const auto mode : {1u << 16, 1u << 20, 1u << 8}) {
        auto unsupported = state;
        unsupported.fpscr = mode;
        const auto before = unsupported;
        Check(!double_add.AllowsVfpState(unsupported) && !double_add.Run(unsupported),
              "Accepted VFP vector or trap mode");
        Equal(unsupported, before, "Rejected VFP mode changed guest state");
    }
}

void HostFloatingPointState() {
#if defined(__aarch64__)
    constexpr std::uint64_t host_fpcr = 0x01400000;
    constexpr std::uint64_t host_fpsr = 0x00000008;
    std::uint64_t old_fpcr, old_fpsr, current_fpcr, current_fpsr;
    const auto block = Compile(std::array{0xee800a81u}); // VDIV s0, s1, s2
    State state;
    state.fpexc = 1u << 30;
    state.s[1] = 0x3f800000;
    __asm__ volatile("mrs %0, fpcr\n\tmrs %1, fpsr" : "=r"(old_fpcr), "=r"(old_fpsr));
    __asm__ volatile("msr fpcr, %0\n\tmsr fpsr, %1" : : "r"(host_fpcr), "r"(host_fpsr) : "memory");
    const bool ran = block.Run(state);
    __asm__ volatile("mrs %0, fpcr\n\tmrs %1, fpsr" : "=r"(current_fpcr), "=r"(current_fpsr));
    __asm__ volatile("msr fpcr, %0\n\tmsr fpsr, %1" : : "r"(old_fpcr), "r"(old_fpsr) : "memory");
    Check(ran && state.fpscr == 2u && state.s[0] == 0x7f800000u &&
                  current_fpcr == host_fpcr && current_fpsr == host_fpsr,
          "Guest divide and host FP context were not isolated");
#endif
}

} // namespace

int main() {
    if (!NativeBlock::SupportsHost()) {
        std::puts("VFP AArch64 execution unavailable on this host");
        return 0;
    }
    StatusAndTransfers();
    ArithmeticAndComparison();
    HostFloatingPointState();
    std::puts("Native VFP register transfers, guarded arithmetic and FPSCR checks passed");
}
