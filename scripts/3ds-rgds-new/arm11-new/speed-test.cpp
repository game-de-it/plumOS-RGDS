#include "cpu.h"
#include "jit.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>

namespace {

using namespace RgdsArm11;
using Clock = std::chrono::steady_clock;
using Word = std::uint32_t;

constexpr Word pc = 0x8000;
constexpr unsigned loops = 200'000;

template<class Execute>
auto Run(Execute execute) {
    State state;
    state.r[0] = 1;
    state.r[1] = 7;
    state.r[2] = 100;
    const auto start = Clock::now();
    for (unsigned pass = 0; pass < loops; ++pass) {
        state.r[15] = pc;
        execute(state);
    }
    return std::pair{state, std::chrono::duration<double, std::nano>(Clock::now() - start).count()};
}

void Measure(std::span<const Word> words) {
    constexpr unsigned samples = 5;
    const auto compile_start = Clock::now();
    auto block = NativeBlock::Compile(words, false);
    const auto compile_time = std::chrono::duration<double, std::micro>(Clock::now() - compile_start);
    if (!block || block->InstructionCount() != words.size()) {
        throw std::runtime_error("benchmark requires complete independent translation");
    }

    const auto interpreted = [&](State& state) {
        for (const auto instruction : words) {
            if (StepArm(state, {}, instruction) != StepResult::Executed) {
                throw std::runtime_error("unexpected interpreter fallback");
            }
        }
    };
    const auto native = [&](State& state) {
        if (!block->Run(state)) {
            throw std::runtime_error("unexpected AArch64 fallback");
        }
    };

    std::array<double, samples> old{}, generated{};
    for (unsigned i = 0; i < samples; ++i) {
        std::pair<State, double> a, b;
        if (i % 2 == 0) {
            a = Run(interpreted);
            b = Run(native);
        } else {
            b = Run(native);
            a = Run(interpreted);
        }
        if (!std::ranges::equal(a.first.r, b.first.r) || a.first.cpsr != b.first.cpsr) {
            throw std::runtime_error("register or CPSR mismatch in timing trial");
        }
        old[i] = a.second;
        generated[i] = b.second;
    }
    std::ranges::sort(old);
    std::ranges::sort(generated);
    const auto count = words.size() * loops;
    const auto interpreted_ns = old[samples / 2] / count;
    const auto native_ns = generated[samples / 2] / count;
    std::cout << "instructions=" << words.size() << " interpreter_ns_per_instruction="
              << interpreted_ns << " native_ns_per_instruction=" << native_ns
              << " speed_ratio=" << interpreted_ns / native_ns
              << " first_translation_us=" << compile_time.count() << '\n';
}

} // namespace

int main() {
    if (!NativeBlock::SupportsHost()) {
        std::cerr << "AArch64 execution is required\n";
        return 1;
    }
    constexpr std::array<Word, 4> sequence{
        0xe0900001, // ADDS r0, r0, r1
        0xe0211002, // EOR r1, r1, r2
        0xe0b22000, // ADCS r2, r2, r0
        0xe2800003, // ADD r0, r0, #3
    };
    std::array<Word, 64> words{};
    for (unsigned i = 0; i < words.size(); ++i) {
        words[i] = sequence[i % sequence.size()];
    }
    std::cout << std::fixed << std::setprecision(2);
    Measure(std::span{words}.first(4));
    Measure(std::span{words}.first(16));
    Measure(words);
}
