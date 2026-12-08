#pragma once

#include <cstdint>

namespace RgdsArm11 {

// r[15] contains the address of the instruction being executed. The
// architectural PC value returned by an instruction is derived at decode time.
struct State {
    std::uint32_t r[16]{};
    std::uint32_t cpsr{0x10};
    std::uint32_t s[32]{};
    std::uint32_t fpscr{};
    std::uint32_t fpexc{};
    std::uint32_t thread_pointer{};
};

struct Memory {
    void* context{};
    bool (*read)(void*, std::uint32_t address, unsigned bytes, std::uint32_t& value){};
    bool (*write)(void*, std::uint32_t address, unsigned bytes, std::uint32_t value){};
};

enum class StepResult {
    Executed,
    Unsupported,
    Supervisor,
    MemoryFault,
};

// The caller owns instruction fetch, exception delivery and timing. An
// Unsupported result leaves registers, the PC and memory unchanged. A fault
// during a multi-access instruction can occur after an earlier bus access.
StepResult StepArm(State&, const Memory&, std::uint32_t instruction);
StepResult StepThumb(State&, const Memory&, std::uint16_t instruction);

// The platform supplies the current thread's CP15 user read-only thread ID.
StepResult StepThreadPointer(State&, std::uint32_t instruction, std::uint32_t read_only_thread_pointer);

// Execute the VFPv2 subset in ARM state. Unmodelled exception and arithmetic
// modes return Unsupported so the caller can preserve their exact behavior.
StepResult StepVfp(State&, const Memory&, std::uint32_t instruction);

} // namespace RgdsArm11
