#include "cpu.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>

#define REQUIRE(expr)                                                                        \
    do {                                                                                     \
        if (!(expr)) {                                                                       \
            std::fprintf(stderr, "interpreter-test.cpp:%d: %s\n", __LINE__, #expr);           \
            std::abort();                                                                    \
        }                                                                                    \
    } while (false)

namespace {

using RgdsArm11::Memory;
using RgdsArm11::State;
using RgdsArm11::StepArm;
using RgdsArm11::StepResult;
using RgdsArm11::StepThreadPointer;
using RgdsArm11::StepThumb;
using Word = std::uint32_t;

struct Bus {
    std::array<std::uint8_t, 512> bytes{};
    unsigned reads{};
    unsigned writes{};

    Memory Callbacks() { return {this, Read, Write}; }

    static bool Read(void* context, Word address, unsigned size, Word& value) {
        auto& self = *static_cast<Bus*>(context);
        ++self.reads;
        if (address > self.bytes.size() || size > self.bytes.size() - address) {
            return false;
        }
        value = 0;
        for (unsigned index = 0; index < size; ++index) {
            value |= static_cast<Word>(self.bytes[address + index]) << (8u * index);
        }
        return true;
    }

    static bool Write(void* context, Word address, unsigned size, Word value) {
        auto& self = *static_cast<Bus*>(context);
        ++self.writes;
        if (address > self.bytes.size() || size > self.bytes.size() - address) {
            return false;
        }
        for (unsigned index = 0; index < size; ++index) {
            self.bytes[address + index] = static_cast<std::uint8_t>(value >> (8u * index));
        }
        return true;
    }
};

bool Equal(const State& first, const State& second) {
    return std::ranges::equal(first.r, second.r) && first.cpsr == second.cpsr;
}

void TestArmArithmetic() {
    State state{};
    state.r[15] = 0x100;
    state.r[1] = 0x7fff'ffff;
    state.r[2] = 1;
    REQUIRE(StepArm(state, {}, 0xe0910002) == StepResult::Executed); // adds r0, r1, r2
    REQUIRE(state.r[0] == 0x8000'0000 && state.cpsr == 0x9000'0010 && state.r[15] == 0x104);
    REQUIRE(StepArm(state, {}, 0x03a0'0042) == StepResult::Executed); // moveq r0, #0x42
    REQUIRE(state.r[0] == 0x8000'0000 && state.r[15] == 0x108);
    REQUIRE(StepArm(state, {}, 0x13a0'0042) == StepResult::Executed); // movne r0, #0x42
    REQUIRE(state.r[0] == 0x42 && state.cpsr == 0x9000'0010);

    state.r[1] = 0xffff'ffff;
    REQUIRE(StepArm(state, {}, 0xe0910002) == StepResult::Executed); // adds r0, r1, r2
    REQUIRE(state.r[0] == 0 && state.cpsr == 0x6000'0010);
    state.r[1] = 1;
    REQUIRE(StepArm(state, {}, 0xe1b00061) == StepResult::Executed); // movs r0, r1, rrx
    REQUIRE(state.r[0] == 0x8000'0000 && state.cpsr == 0xa000'0010);

    state.r[0] = 0x2800'0033;
    REQUIRE(StepArm(state, {}, 0xe128f000) == StepResult::Executed); // msr cpsr_f, r0
    REQUIRE(state.cpsr == 0x2800'0010);
    REQUIRE(StepArm(state, {}, 0xe10f2000) == StepResult::Executed); // mrs r2, cpsr
    REQUIRE(state.r[2] == 0x2800'0010);

    Word random = 0x2468'abcd;
    const auto next = [&] { return random = random * 1664525u + 1013904223u; };
    for (unsigned test = 0; test < 10000; ++test) {
        const Word a = next();
        const Word b = next();
        const bool carry = ((next() >> 16) & 1u) != 0;
        state.r[1] = a;
        state.r[2] = b;
        state.cpsr = (carry ? 0x2000'0000u : 0u) | 0x10u;
        REQUIRE(StepArm(state, {}, 0xe0b10002) == StepResult::Executed); // adcs r0, r1, r2
        const auto sum = std::uint64_t{a} + b + carry;
        const auto signed_sum = std::int64_t{std::bit_cast<std::int32_t>(a)} +
                                std::bit_cast<std::int32_t>(b) + carry;
        const Word value = static_cast<Word>(sum);
        const bool overflow = signed_sum < std::numeric_limits<std::int32_t>::min() ||
                              signed_sum > std::numeric_limits<std::int32_t>::max();
        const Word nvcz = (value & 0x8000'0000u) | (value == 0 ? 0x4000'0000u : 0u) |
                          (sum >> 32 ? 0x2000'0000u : 0u) | (overflow ? 0x1000'0000u : 0u);
        REQUIRE(state.r[0] == value && state.cpsr == (nvcz | 0x10u));
    }
}

void TestDspMultiply() {
    State state{};
    state.cpsr = 0xa000'0010;
    state.r[1] = 0x8000;
    state.r[2] = 0x8000;
    state.r[3] = 0x4000'0000;
    REQUIRE(StepArm(state, {}, 0xe1003281) == StepResult::Executed); // smlabb r0, r1, r2, r3
    REQUIRE(state.r[0] == 0x8000'0000 && state.cpsr == 0xa800'0010);

    state.r[1] = 0xffff'0000;
    state.r[2] = 0xfffe'0000;
    REQUIRE(StepArm(state, {}, 0xe12002e1) == StepResult::Executed); // smulwt r0, r1, r2
    REQUIRE(state.r[0] == 2 && state.cpsr == 0xa800'0010);

    state.r[0] = 0xffff'ffff;
    state.r[1] = 0;
    state.r[2] = state.r[3] = 3;
    REQUIRE(StepArm(state, {}, 0xe1410382) == StepResult::Executed); // smlalbb r0, r1, r2, r3
    REQUIRE(state.r[0] == 8 && state.r[1] == 1 && state.cpsr == 0xa800'0010);

    state.r[1] = state.r[2] = 0x8000'8000;
    state.r[3] = 0xffff'ffff;
    state.cpsr = 0x10;
    REQUIRE(StepArm(state, {}, 0xe7003211) == StepResult::Executed); // smlad r0, r1, r2, r3
    REQUIRE(state.r[0] == 0x7fff'ffff && state.cpsr == 0x10);
    REQUIRE(StepArm(state, {}, 0xe700f211) == StepResult::Executed); // smuad r0, r1, r2
    REQUIRE(state.r[0] == 0x8000'0000 && state.cpsr == 0x0800'0010);

    state.r[1] = 0x0004'fffe;
    state.r[2] = 0xfffd'0005;
    state.r[3] = 7;
    REQUIRE(StepArm(state, {}, 0xe7003271) == StepResult::Executed); // smlsdx r0, r1, r2, r3
    REQUIRE(state.r[0] == 0xffff'fff9 && state.cpsr == 0x0800'0010);

    state.r[0] = 3;
    state.r[1] = 1;
    state.r[2] = state.r[3] = 0x0003'0002;
    REQUIRE(StepArm(state, {}, 0xe7410352) == StepResult::Executed); // smlsld r0, r1, r2, r3
    REQUIRE(state.r[0] == 0xffff'fffe && state.r[1] == 0 && state.cpsr == 0x0800'0010);

    state.r[1] = 0x8000'0000;
    state.r[2] = 1;
    state.r[3] = 9;
    REQUIRE(StepArm(state, {}, 0xe75032f1) == StepResult::Executed); // smmlsr r0, r1, r2, r3
    REQUIRE(state.r[0] == 10 && state.cpsr == 0x0800'0010);

    state.r[1] = 0x00ff'80ff;
    state.r[2] = 0xff00'7f00;
    state.r[3] = 0xffff'fff0;
    REQUIRE(StepArm(state, {}, 0xe7803211) == StepResult::Executed); // usada8 r0, r1, r2, r3
    REQUIRE(state.r[0] == 750 && state.cpsr == 0x0800'0010);

    const auto before = state;
    REQUIRE(StepArm(state, {}, 0xe70ff211) == StepResult::Unsupported); // invalid PC destination
    REQUIRE(Equal(before, state));
}

void TestSaturationAndParallel() {
    State state{};
    state.r[1] = 0x8000'0000;
    state.r[2] = 0x6000'0000;
    REQUIRE(StepArm(state, {}, 0xe1420051) == StepResult::Executed); // qdadd r0, r1, r2
    REQUIRE(state.r[0] == 0xffff'ffff && state.cpsr == 0x0800'0010);
    state.r[1] = state.r[2] = 1;
    REQUIRE(StepArm(state, {}, 0xe1020051) == StepResult::Executed); // qadd r0, r1, r2
    REQUIRE(state.r[0] == 2 && state.cpsr == 0x0800'0010);

    state.r[1] = 0x1000;
    state.cpsr = 0x10;
    REQUIRE(StepArm(state, {}, 0xe6ab0191) == StepResult::Executed); // ssat r0, #12, r1, lsl #3
    REQUIRE(state.r[0] == 2047 && state.cpsr == 0x0800'0010);
    state.r[1] = 0x0fff'f000;
    REQUIRE(StepArm(state, {}, 0xe6ab0f31) == StepResult::Executed); // ssat16 r0, #12, r1
    REQUIRE(state.r[0] == 0x07ff'f800 && state.cpsr == 0x0800'0010);
    state.r[1] = 0x2000'ffff;
    REQUIRE(StepArm(state, {}, 0xe6ec0f31) == StepResult::Executed); // usat16 r0, #12, r1
    REQUIRE(state.r[0] == 0x0fff'0000 && state.cpsr == 0x0800'0010);

    state.r[1] = 0x7f80'ff01;
    state.r[2] = 0x0100'ff01;
    state.cpsr = 0x2000'0010;
    REQUIRE(StepArm(state, {}, 0xe6110f92) == StepResult::Executed); // sadd8 r0, r1, r2
    REQUIRE(state.r[0] == 0x8080'fe02 && state.cpsr == 0x2009'0010);
    REQUIRE(StepArm(state, {}, 0xe6810fb2) == StepResult::Executed); // sel r0, r1, r2
    REQUIRE(state.r[0] == 0x7f00'ff01 && state.cpsr == 0x2009'0010);
    REQUIRE(StepArm(state, {}, 0xe6510f92) == StepResult::Executed); // uadd8 r0, r1, r2
    REQUIRE(state.r[0] == 0x8080'fe02 && state.cpsr == 0x2002'0010);

    state.r[2] = 0x01ff'0101;
    REQUIRE(StepArm(state, {}, 0xe6210f92) == StepResult::Executed); // qadd8 r0, r1, r2
    REQUIRE(state.r[0] == 0x7f80'0002 && state.cpsr == 0x2002'0010);
    state.r[1] = 0;
    state.r[2] = 0x0103'02ff;
    REQUIRE(StepArm(state, {}, 0xe6710ff2) == StepResult::Executed); // uhsub8 r0, r1, r2
    REQUIRE(state.r[0] == 0xfffe'ff80 && state.cpsr == 0x2002'0010);

    state.r[1] = 0x0007'fff8;
    state.r[2] = 0x000c'fff7;
    REQUIRE(StepArm(state, {}, 0xe6110f32) == StepResult::Executed); // sasx r0, r1, r2
    REQUIRE(state.r[0] == 0xfffe'ffec && state.cpsr == 0x2000'0010);
    REQUIRE(StepArm(state, {}, 0xe6110f52) == StepResult::Executed); // ssax r0, r1, r2
    REQUIRE(state.r[0] == 0x0010'0004 && state.cpsr == 0x200f'0010);

    state.r[1] = 0xff80'aa01;
    state.r[2] = 0x0001'0001;
    REQUIRE(StepArm(state, {}, 0xe6820471) == StepResult::Executed); // sxtab16 r0, r2, r1, ror #8
    REQUIRE(state.r[0] == 0x0000'ffab && state.cpsr == 0x200f'0010);
    REQUIRE(StepArm(state, {}, 0xe6c20471) == StepResult::Executed); // uxtab16 r0, r2, r1, ror #8
    REQUIRE(state.r[0] == 0x0100'00ab && state.cpsr == 0x200f'0010);

    state.r[1] = 0x1234'abcd;
    state.r[2] = 0xffff'ffff;
    REQUIRE(StepArm(state, {}, 0xe68101d2) == StepResult::Executed); // pkhtb r0, r1, r2, asr #3
    REQUIRE(state.r[0] == 0x1234'ffff && state.cpsr == 0x200f'0010);
}

void TestArmMemory() {
    State state{};
    Bus bus{};
    auto memory = bus.Callbacks();
    state.r[1] = 0x40;
    state.r[0] = 0xaaaa'7f80;
    REQUIRE(StepArm(state, memory, 0xe1c100b2) == StepResult::Executed); // strh r0, [r1, #2]
    REQUIRE(bus.bytes[0x42] == 0x80 && bus.bytes[0x43] == 0x7f);
    REQUIRE(StepArm(state, memory, 0xe1d140d2) == StepResult::Executed); // ldrsb r4, [r1, #2]
    REQUIRE(state.r[4] == 0xffff'ff80);
    REQUIRE(StepArm(state, memory, 0xe4912004) == StepResult::Executed); // ldr r2, [r1], #4
    REQUIRE(state.r[2] == 0x7f80'0000 && state.r[1] == 0x44);

    state.r[1] = 0x48;
    state.r[2] = 0xef01'2345;
    state.r[3] = 0x0123'4567;
    REQUIRE(StepArm(state, memory, 0xe1c120f0) == StepResult::Executed); // strd r2, r3, [r1]
    state.r[2] = 0;
    state.r[3] = 0;
    REQUIRE(StepArm(state, memory, 0xe1c120d0) == StepResult::Executed); // ldrd r2, r3, [r1]
    REQUIRE(state.r[2] == 0xef01'2345 && state.r[3] == 0x0123'4567);

    state.r[1] = 0x41;
    const auto before = state;
    const auto reads = bus.reads;
    REQUIRE(StepArm(state, memory, 0xe4912004) == StepResult::Unsupported);
    REQUIRE(Equal(before, state) && reads == bus.reads);
    state.r[1] = 0x200;
    const auto fault_before = state;
    REQUIRE(StepArm(state, memory, 0xe4912004) == StepResult::MemoryFault);
    REQUIRE(Equal(fault_before, state) && reads + 1 == bus.reads);
}

void TestInterworkingAndStacks() {
    State state{};
    state.r[15] = 0x100;
    REQUIRE(StepArm(state, {}, 0xfa000000) == StepResult::Executed);  // blx PC + 8
    REQUIRE(state.r[15] == 0x108 && state.r[14] == 0x104 && state.cpsr == 0x30);
    state.r[3] = 0x1a0;
    REQUIRE(StepThumb(state, {}, 0x4798) == StepResult::Executed);     // blx r3
    REQUIRE(state.r[15] == 0x1a0 && state.r[14] == 0x10b && state.cpsr == 0x10);
    REQUIRE(StepArm(state, {}, 0xe12fff1e) == StepResult::Executed);  // bx lr
    REQUIRE(state.r[15] == 0x10a && state.cpsr == 0x30);
    REQUIRE(StepThumb(state, {}, 0xf000) == StepResult::Executed);    // bl high offset
    REQUIRE(state.r[15] == 0x10c && state.r[14] == 0x10e);
    REQUIRE(StepThumb(state, {}, 0xf805) == StepResult::Executed);    // bl low offset
    REQUIRE(state.r[15] == 0x118 && state.r[14] == 0x10f && state.cpsr == 0x30);

    Bus bus{};
    const auto memory = bus.Callbacks();
    state.r[4] = 0x1234;
    state.r[5] = 0x5678;
    state.r[13] = 0x1c0;
    REQUIRE(StepThumb(state, memory, 0xb530) == StepResult::Executed); // push {r4, r5, lr}
    REQUIRE(state.r[13] == 0x1b4 && bus.writes == 3 && bus.bytes[0x1b4] == 0x34);
    state.r[4] = 0;
    state.r[5] = 0;
    REQUIRE(StepThumb(state, memory, 0xbd30) == StepResult::Executed); // pop {r4, r5, pc}
    REQUIRE(state.r[4] == 0x1234 && state.r[5] == 0x5678 && state.r[13] == 0x1c0);
    REQUIRE(state.r[15] == 0x10e && state.cpsr == 0x30);

    state.cpsr = 0x10;
    REQUIRE(StepArm(state, memory, 0xe92d4030) == StepResult::Executed); // stmdb sp!, {r4, r5, lr}
    REQUIRE(state.r[13] == 0x1b4);
    REQUIRE(StepArm(state, memory, 0xe8bd8030) == StepResult::Executed); // ldmia sp!, {r4, r5, pc}
    REQUIRE(state.r[13] == 0x1c0 && state.r[15] == 0x10e && state.cpsr == 0x30);
}

void TestFaultBoundaries() {
    State state{};
    state.r[15] = 0x100;
    const auto original = state;
    REQUIRE(StepArm(state, {}, 0xef000001) == StepResult::Supervisor);
    REQUIRE(StepArm(state, {}, 0xeeb00a40) == StepResult::Unsupported);
    REQUIRE(Equal(original, state));
    state.cpsr |= 0x20;
    const auto thumb = state;
    REQUIRE(StepThumb(state, {}, 0xdf01) == StepResult::Supervisor);
    REQUIRE(StepThumb(state, {}, 0xde01) == StepResult::Unsupported);
    REQUIRE(Equal(thumb, state));
}

void TestStatusAndHints() {
    State state{};
    state.r[1] = 0xffff'ffff;
    state.r[15] = 0x100;
    REQUIRE(StepArm(state, {}, 0xe12ff001) == StepResult::Executed); // msr cpsr_fsxc, r1
    REQUIRE(state.cpsr == 0xf80f'0210 && state.r[15] == 0x104);
    REQUIRE(StepArm(state, {}, 0xe121f001) == StepResult::Executed); // msr cpsr_c, r1
    REQUIRE(state.cpsr == 0xf80f'0210 && state.r[15] == 0x108);
    REQUIRE(StepArm(state, {}, 0xf1010000) == StepResult::Executed); // setend le
    REQUIRE(state.cpsr == 0xf80f'0010);
    REQUIRE(StepArm(state, {}, 0x0320f000) == StepResult::Executed); // nopeq
    REQUIRE(StepArm(state, {}, 0xe320f001) == StepResult::Executed); // yield
    REQUIRE(StepArm(state, {}, 0xe320f002) == StepResult::Unsupported); // wfe
    REQUIRE(state.r[15] == 0x114);

    state.cpsr = 0x13;
    const auto supervisor = state;
    REQUIRE(StepArm(state, {}, 0xe121f001) == StepResult::Unsupported); // banked mode change
    REQUIRE(Equal(supervisor, state));
    state.r[1] = 1u << 24;
    const auto attempted_jazelle = state;
    REQUIRE(StepArm(state, {}, 0xe128f001) == StepResult::Unsupported);
    REQUIRE(Equal(attempted_jazelle, state));

    state.cpsr = 0x30;
    REQUIRE(StepThumb(state, {}, 0xb658) == StepResult::Executed); // setend be
    REQUIRE(state.cpsr == 0x230 && state.r[15] == 0x116);
    REQUIRE(StepThumb(state, {}, 0xb650) == StepResult::Executed); // setend le
    REQUIRE(state.cpsr == 0x30 && state.r[15] == 0x118);
}

void TestThreadPointer() {
    State state{};
    state.r[0] = 0xaaaa'1234;
    state.r[15] = 0x400;
    state.cpsr = 0xa80f'0010;
    constexpr Word tls = 0x1ff8'0080;
    REQUIRE(StepThreadPointer(state, 0x0e1d0f70, tls) == StepResult::Executed); // mrceq, not taken
    REQUIRE(state.r[0] == 0xaaaa'1234 && state.cpsr == 0xa80f'0010 && state.r[15] == 0x404);
    REQUIRE(StepThreadPointer(state, 0x1e1d0f70, tls) == StepResult::Executed); // mrcne
    REQUIRE(state.r[0] == tls && state.cpsr == 0xa80f'0010 && state.r[15] == 0x408);
    REQUIRE(StepThreadPointer(state, 0xee1dcf70, tls + 0x100) == StepResult::Executed);
    REQUIRE(state.r[12] == tls + 0x100 && state.cpsr == 0xa80f'0010 && state.r[15] == 0x40c);

    const auto before = state;
    REQUIRE(StepThreadPointer(state, 0xee1dff70, tls) == StepResult::Unsupported); // PC destination
    REQUIRE(StepThreadPointer(state, 0xee1d0f50, tls) == StepResult::Unsupported); // different register
    REQUIRE(StepThreadPointer(state, 0xee0d0f70, tls) == StepResult::Unsupported); // MCR writes
    REQUIRE(StepThreadPointer(state, 0xfe1d0f70, tls) == StepResult::Unsupported); // second space
    REQUIRE(Equal(before, state));
    state.cpsr |= 0x20;
    const auto thumb = state;
    REQUIRE(StepThreadPointer(state, 0xee1d0f70, tls) == StepResult::Unsupported);
    REQUIRE(Equal(thumb, state));
}

}  // namespace

int main() {
    TestArmArithmetic();
    TestDspMultiply();
    TestSaturationAndParallel();
    TestArmMemory();
    TestInterworkingAndStacks();
    TestFaultBoundaries();
    TestStatusAndHints();
    TestThreadPointer();
    std::puts("ARM/Thumb interpreter fixtures passed");
}
