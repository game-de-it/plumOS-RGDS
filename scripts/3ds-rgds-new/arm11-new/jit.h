#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "cpu.h"

namespace RgdsArm11 {

// The caller has checked each supplied 4 KiB guest page as readable ordinary
// RAM. A null pointer marks an unavailable page. The mappings and bytes must
// remain available until the generated block returns.
struct DirectReadPage {
    const std::byte* data{};
    std::uint32_t base{};
    const std::byte* alternate_data{};
    std::uint32_t alternate_base{};
};

struct NativeStoreBatch {
    std::uint32_t base{};
    std::array<std::uint32_t, 16> values{};
    unsigned count{};
};

// The caller owns guest instruction fetch, cycle/event limits, and cache coherence.
// Before reuse, compare the source words under the same instruction-fetch rules.
// Thumb words contain one zero-extended halfword each. A successful compilation
// owns AArch64 code for a nonempty prefix. It includes a terminal direct branch
// when supported and stops before any instruction requiring another executor.
class NativeBlock {
public:
    struct VfpEffects {
        bool used{};
        bool registers_written{};
        bool status_written{};
        bool needs_scalar_mode{};
    };

    static bool SupportsHost();
    static std::optional<NativeBlock> Compile(std::span<const std::uint32_t> instructions,
                                              bool thumb, bool allow_pc_literal = false,
                                              bool allow_entry_read = false, bool allow_vfp = false,
                                              bool allow_direct_read = false,
                                              bool allow_stack_store = false,
                                              bool allow_alternate_page = false);

    NativeBlock(NativeBlock&& other) noexcept;
    NativeBlock& operator=(NativeBlock&& other) noexcept;
    NativeBlock(const NativeBlock&) = delete;
    NativeBlock& operator=(const NativeBlock&) = delete;
    ~NativeBlock();

    std::size_t InstructionCount() const { return instruction_count_; }
    std::size_t CodeBytes() const { return code_bytes_; }
    bool UsesLiteralReads() const { return !literals_.empty(); }
    bool UsesEntryRead() const { return entry_read_.has_value(); }
    bool UsesEntryBlockRead() const { return entry_read_ && entry_read_->block; }
    bool LoadsProgramCounter() const { return entry_read_ && entry_read_->loads_pc; }
    bool UsesDirectRead() const { return direct_read_.has_value(); }
    bool HasAlternateReadHint() const { return alternate_read_.has_value(); }
    bool UsesStackStore() const { return stack_store_; }
    bool UsesThreadPointer() const { return thread_pointer_; }
    bool UsesVfp() const { return vfp_.used; }
    bool WritesVfpRegisters() const { return vfp_.registers_written; }
    bool WritesFpscr() const { return vfp_.status_written; }
    bool AllowsVfpState(const State& state) const;
    std::uint32_t PredictReadAddress(const State& state) const;
    std::uint32_t PredictAlternateReadAddress(const State& state) const;
    bool Run(State& state) const;

    // The optional PC-relative loads stay on the same 4 KiB guest page. The
    // supplied bus must authorize the complete address range as read-only,
    // side-effect-free RAM which remains stable until the call completes.
    // A failed preflight returns false before the guest state is changed.
    bool Run(State& state, const Memory& literal_memory) const;

    // With allow_entry_read, the first ARM instruction can read ordinary RAM
    // through LDR/LDRB or LDM. The caller provides a separate permission-checked,
    // side-effect-free RAM bus. All reads are prepared before native execution.
    // Failed preflight and native guards leave State unchanged. An optional
    // terminal STMDB sp! stages its stores without touching guest memory. Run
    // these blocks on a scratch State and publish it only after committing the
    // whole batch to validated RAM. A skipped conditional store sets count=0.
    bool Run(State& state, const Memory& literal_memory, const Memory& entry_memory,
             const DirectReadPage& direct_page = {}, NativeStoreBatch* stores = nullptr) const;

private:
    struct Literal {
        unsigned pc_offset;
        std::int32_t displacement;
    };

    struct EntryRead {
        unsigned base;
        unsigned width;
        unsigned condition;
        std::int32_t displacement;
        unsigned count;
        bool block;
        bool loads_pc;
    };

    struct ReadHint {
        unsigned base;
        std::int32_t displacement;
    };

    NativeBlock(void* code, std::size_t code_bytes, std::size_t instruction_count, bool thumb,
                std::vector<Literal> literals, std::optional<EntryRead> entry_read, VfpEffects vfp);

    void* code_{};
    std::size_t code_bytes_{};
    std::size_t instruction_count_{};
    bool thumb_{};
    std::vector<Literal> literals_;
    std::optional<EntryRead> entry_read_;
    VfpEffects vfp_;
    std::optional<ReadHint> direct_read_;
    std::optional<ReadHint> alternate_read_;
    bool thread_pointer_{};
    bool stack_store_{};
};

} // namespace RgdsArm11
