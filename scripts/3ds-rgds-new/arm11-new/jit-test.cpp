#include "jit.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <span>

namespace {

using RgdsArm11::NativeBlock;
using RgdsArm11::State;
using RgdsArm11::StepResult;

unsigned Field(std::mt19937& random, unsigned choices) {
    return random() % choices;
}

State RandomState(std::mt19937& random, bool thumb) {
    State state;
    for (auto& reg : state.r) {
        reg = random();
    }
    state.r[15] &= thumb ? ~1u : ~3u;
    state.cpsr = (random() & 0xf8000000) | (thumb ? 0x30u : 0x10u);
    return state;
}

std::uint32_t ArmData(std::mt19937& random) {
    const unsigned opcode = Field(random, 16);
    const bool test = opcode >= 8 && opcode <= 11;
    const bool flags = test || Field(random, 2);
    const unsigned dst = test ? 0 : Field(random, 15);
    const unsigned lhs = opcode == 13 || opcode == 15 ? 0 : Field(random, 15);
    const unsigned cond = Field(random, 15);
    const bool immediate = Field(random, 2);
    std::uint32_t rhs = Field(random, 15);
    if (immediate) {
        rhs = (1u << 25) | Field(random, 4096);
    } else if (Field(random, 2)) {
        rhs |= (Field(random, 15) << 8) | (Field(random, 4) << 5) | 0x10;
    } else {
        rhs |= Field(random, 128) << 5;
    }
    return (cond << 28) | (opcode << 21) | (flags << 20) | (lhs << 16) | (dst << 12) | rhs;
}

void Compare(const NativeBlock& code, State input, bool thumb,
             std::span<const std::uint32_t> words, const RgdsArm11::Memory& memory = {}) {
    State reference = input;
    for (std::size_t i = 0; i < code.InstructionCount(); ++i) {
        const auto result = thumb ? RgdsArm11::StepThumb(reference, memory, words[i])
                                  : RgdsArm11::StepArm(reference, memory, words[i]);
        if (result != StepResult::Executed) {
            std::fprintf(stderr, "unsupported interpreter reference for %08x, thumb=%d\n",
                         words[i], thumb);
            std::abort();
        }
    }
    State actual = input;
    if (!code.Run(actual, memory) || actual.cpsr != reference.cpsr ||
        !std::ranges::equal(actual.r, reference.r)) {
        std::fprintf(stderr, "mismatch thumb=%d pc=%08x initial-cpsr=%08x cpsr=%08x/%08x words:",
                     thumb, input.r[15], input.cpsr, reference.cpsr, actual.cpsr);
        for (const auto word : words.first(code.InstructionCount())) {
            std::fprintf(stderr, " %08x", word);
        }
        for (unsigned reg = 0; reg < 16; ++reg) {
            if (actual.r[reg] != reference.r[reg]) {
                std::fprintf(stderr, " r%u=%08x/%08x", reg, reference.r[reg], actual.r[reg]);
            }
        }
        std::fputc('\n', stderr);
        std::abort();
    }
}

struct LiteralFixture {
    std::uint32_t permitted_address{};
    std::uint32_t value{};
    unsigned reads{};
    unsigned deny_after{};
    unsigned width{4};
};

bool ReadLiteral(void* context, std::uint32_t address, unsigned width, std::uint32_t& value) {
    auto& fixture = *static_cast<LiteralFixture*>(context);
    ++fixture.reads;
    if (address != fixture.permitted_address || width != fixture.width ||
        (fixture.deny_after && fixture.reads > fixture.deny_after)) {
        return false;
    }
    value = fixture.value;
    return true;
}

void TestEntryRead() {
    constexpr std::array words{0x05912004u, 0xe2823001u}; // LDREQ r2, [r1, #4]; ADD r3,r2,#1.
    assert(!NativeBlock::Compile(words, false));
    const auto block = NativeBlock::Compile(words, false, false, true);
    assert(block && block->InstructionCount() == 2 && block->UsesEntryRead());

    State initial;
    initial.r[1] = 0x20000000;
    initial.r[2] = 0x76543210;
    initial.r[15] = 0x1000;
    initial.cpsr |= 0x40000000;
    LiteralFixture fixture{0x20000004, 0xeeeeecff};
    const RgdsArm11::Memory memory{&fixture, ReadLiteral};

    auto actual = initial;
    assert(block->Run(actual, {}, memory));
    assert(fixture.reads == 1 && actual.r[1] == initial.r[1] && actual.r[2] == 0xeeeeecff &&
           actual.r[3] == 0xeeeeed00 && actual.r[15] == 0x1008 && actual.cpsr == initial.cpsr);

    // The same native code resolves a different base on the next call.
    initial.r[1] = 0x70000000;
    fixture = {0x70000004, 42};
    actual = initial;
    assert(block->Run(actual, {}, memory));
    assert(fixture.reads == 1 && actual.r[2] == 42 && actual.r[3] == 43);

    fixture = {0x60000004, 71};
    actual = initial;
    assert(!block->Run(actual, {}, memory)); // Read callback rejects this address.
    assert(fixture.reads == 1 && std::ranges::equal(actual.r, initial.r) && actual.cpsr == initial.cpsr);

    initial.r[1] |= 1;
    fixture.reads = 0;
    actual = initial;
    assert(!block->Run(actual, {}, memory)); // Word address is unaligned.
    assert(fixture.reads == 0 && std::ranges::equal(actual.r, initial.r) && actual.cpsr == initial.cpsr);

    initial.r[1] &= ~1u;
    initial.cpsr &= ~0x40000000u;
    fixture = {0x70000004, 42};
    actual = initial;
    assert(!block->Run(actual, {}, memory)); // The caller handles a false guest condition.
    assert(fixture.reads == 0 && std::ranges::equal(actual.r, initial.r) && actual.cpsr == initial.cpsr);

    constexpr std::array byte_load{0xe5512001u}; // LDRB r2, [r1, #-1].
    const auto byte_block = NativeBlock::Compile(byte_load, false, false, true);
    assert(byte_block && byte_block->UsesEntryRead());
    fixture = {0x70000003, 0xf9, 0, 0, 1};
    initial.r[1] = 0x70000004;
    actual = initial;
    assert(byte_block->Run(actual, {}, memory));
    assert(fixture.reads == 1 && actual.r[2] == 0xf9 && actual.r[15] == 0x1004);

    constexpr std::array mixed{0xe5912004u, 0xe59f0004u, 0xe0803002u};
    const auto mixed_block = NativeBlock::Compile(mixed, false, true, true);
    assert(mixed_block && mixed_block->UsesEntryRead() && mixed_block->UsesLiteralReads());
    LiteralFixture literal{0x1010, 9};
    const RgdsArm11::Memory literal_memory{&literal, ReadLiteral};
    fixture = {0x70000008, 33};
    actual = initial;
    assert(mixed_block->Run(actual, literal_memory, memory));
    assert(fixture.reads == 1 && literal.reads == 1 && actual.r[3] == 42 && actual.r[15] == 0x100c);

    for (const auto instruction : {0xe5812004u, 0xe4912004u, 0xe5b12004u, 0xe7912003u, 0xe5d1f004u}) {
        const std::array unsupported{instruction};
        assert(!NativeBlock::Compile(unsupported, false, false, true));
    }
    constexpr std::array later_load{0xe3a000ffu, 0xe5912004u};
    const auto prefix = NativeBlock::Compile(later_load, false, false, true);
    assert(prefix && prefix->InstructionCount() == 1 && !prefix->UsesEntryRead());

    for (unsigned condition = 0; condition < 15; ++condition) {
        const std::uint32_t word = (condition << 28) | 0x05912000u;
        const std::array instruction{word};
        const auto cond_block = NativeBlock::Compile(instruction, false, false, true);
        assert(cond_block);
        for (unsigned flags = 0; flags < 16; ++flags) {
            initial.cpsr = 0x10u | (flags << 28);
            fixture = {initial.r[1], 0x10};
            auto reference = initial;
            assert(RgdsArm11::StepArm(reference, memory, word) == StepResult::Executed);
            const bool reference_read = fixture.reads == 1;
            fixture.reads = 0;
            actual = initial;
            assert(cond_block->Run(actual, {}, memory) == reference_read);
            assert(fixture.reads == static_cast<unsigned>(reference_read));
            const auto& expected = reference_read ? reference : initial;
            assert(std::ranges::equal(actual.r, expected.r) && actual.cpsr == expected.cpsr);
        }
    }
}

struct BlockReadFixture {
    std::uint32_t base{};
    unsigned reads{};
    unsigned allowed_words{3};
    unsigned branch_index{~0u};
    std::uint32_t branch_target{};
};

bool ReadBlock(void* context, std::uint32_t address, unsigned width, std::uint32_t& value) {
    auto& fixture = *static_cast<BlockReadFixture*>(context);
    const unsigned ordinal = fixture.reads++;
    if (width != 4 || address != fixture.base + ordinal * 4 || ordinal >= fixture.allowed_words) {
        return false;
    }
    value = ordinal == fixture.branch_index ? fixture.branch_target : (ordinal + 1) * 11;
    return true;
}

void TestEntryBlockRead() {
    constexpr std::array with_writeback{0xe8b1000du, 0xe0804002u}; // LDMIA r1!, {r0,r2,r3}; ADD r4,r0,r2
    constexpr std::array without_writeback{0xe891000du, 0xe0804002u};
    State initial;
    initial.r[1] = 0x20001000;
    initial.r[15] = 0x1000;
    BlockReadFixture fixture{initial.r[1]};
    const RgdsArm11::Memory memory{&fixture, ReadBlock};
    for (const auto& words : {with_writeback, without_writeback}) {
        const auto block = NativeBlock::Compile(words, false, false, true);
        assert(block && block->UsesEntryRead() && block->UsesEntryBlockRead() && block->InstructionCount() == 2);
        State reference = initial;
        fixture.reads = 0;
        for (const auto word : words) {
            assert(RgdsArm11::StepArm(reference, memory, word) == StepResult::Executed);
        }
        assert(fixture.reads == 3);
        fixture.reads = 0;
        State actual = initial;
        assert(block->Run(actual, {}, memory));
        assert(fixture.reads == 3 && std::ranges::equal(actual.r, reference.r) && actual.cpsr == reference.cpsr);
        assert(actual.r[0] == 11 && actual.r[2] == 22 && actual.r[3] == 33 && actual.r[4] == 33);
        assert(actual.r[1] == initial.r[1] + (words == with_writeback ? 12 : 0));
    }

    constexpr std::array mixed{0xe8b1000du, 0xe59f5004u, 0xe0856003u};
    const auto block = NativeBlock::Compile(mixed, false, true, true);
    assert(block && block->InstructionCount() == 3 && block->UsesLiteralReads() && block->UsesEntryBlockRead());
    LiteralFixture literal{0x1010, 5};
    const RgdsArm11::Memory literal_memory{&literal, ReadLiteral};
    fixture.reads = 0;
    State actual = initial;
    assert(block->Run(actual, literal_memory, memory));
    assert(fixture.reads == 3 && literal.reads == 1 && actual.r[6] == 38);

    fixture = {initial.r[1], 0, 1};
    literal.reads = 0;
    actual = initial;
    assert(!block->Run(actual, literal_memory, memory));
    assert(fixture.reads == 2 && literal.reads == 0 && std::ranges::equal(actual.r, initial.r));
    assert(actual.cpsr == initial.cpsr);

    constexpr std::array conditional{0x08b1000du};
    const auto eq_block = NativeBlock::Compile(conditional, false, false, true);
    assert(eq_block && eq_block->UsesEntryBlockRead());
    fixture = {initial.r[1]};
    assert(!eq_block->Run(actual, {}, memory));
    assert(fixture.reads == 0 && std::ranges::equal(actual.r, initial.r));

    for (const std::uint32_t invalid_base : {initial.r[1] + 2, 0xfffffff8u}) {
        initial.r[1] = invalid_base;
        fixture = {invalid_base};
        actual = initial;
        assert(!block->Run(actual, literal_memory, memory));
        assert(fixture.reads == 0 && std::ranges::equal(actual.r, initial.r));
    }

    for (const auto instruction : {0xe8b1000fu, 0xe8b10000u, 0xe8f1000du, 0xe8a1000du, 0xe8bf000du}) {
        const std::array unsupported{instruction};
        assert(!NativeBlock::Compile(unsupported, false, true, true));
    }
    constexpr std::array later_block{0xe3a000ffu, 0xe8b1000du};
    const auto prefix = NativeBlock::Compile(later_block, false, true, true);
    assert(prefix && prefix->InstructionCount() == 1 && !prefix->UsesEntryRead());
}

void TestBlockAddressModes() {
    struct AddressMode {
        std::uint32_t encoding;
        std::int32_t displacement;
        std::int32_t writeback;
    };
    constexpr std::array modes{
        AddressMode{0xe891000du, 0, 12}, AddressMode{0xe991000du, 4, 12},
        AddressMode{0xe811000du, -8, -12}, AddressMode{0xe911000du, -12, -12},
    };
    State initial;
    initial.r[1] = 0x20001000;
    initial.r[15] = 0x1000;
    BlockReadFixture fixture;
    const RgdsArm11::Memory memory{&fixture, ReadBlock};
    for (const auto& mode : modes) {
        for (const bool writeback : {false, true}) {
            const std::array words{mode.encoding | (writeback ? 0x200000u : 0u), 0xe0804002u};
            const auto block = NativeBlock::Compile(words, false, false, true);
            assert(block && block->UsesEntryBlockRead() && block->InstructionCount() == 2);
            fixture = {initial.r[1] + static_cast<std::uint32_t>(mode.displacement)};
            auto expected = initial;
            for (const auto word : words) {
                assert(RgdsArm11::StepArm(expected, memory, word) == StepResult::Executed);
            }
            assert(fixture.reads == 3);
            fixture.reads = 0;
            auto actual = initial;
            assert(block->Run(actual, {}, memory));
            assert(fixture.reads == 3 && std::ranges::equal(actual.r, expected.r));
            assert(actual.r[1] == initial.r[1] + (writeback ? static_cast<std::uint32_t>(mode.writeback) : 0));
            assert(actual.r[0] == 11 && actual.r[2] == 22 && actual.r[3] == 33 && actual.r[4] == 33);
            assert(actual.cpsr == expected.cpsr && actual.r[15] == 0x1008);
        }
    }

    constexpr std::array includes_base{0xe891000fu}; // IA without writeback may load its base register.
    const auto block = NativeBlock::Compile(includes_base, false, false, true);
    assert(block && block->UsesEntryBlockRead());
    fixture = {initial.r[1], 0, 4};
    auto actual = initial;
    assert(block->Run(actual, {}, memory));
    assert(fixture.reads == 4 && actual.r[1] == 22 && actual.r[3] == 44 && actual.r[15] == 0x1004);
}

void TestEntryLoadPc() {
    struct LoadPc {
        std::uint32_t word;
        std::int32_t displacement;
        unsigned words;
        std::int32_t writeback;
    };
    constexpr std::array modes{
        LoadPc{0xe591f004u, 4, 1, 0}, LoadPc{0xe8b1800cu, 0, 3, 12},
        LoadPc{0xe9b1800cu, 4, 3, 12}, LoadPc{0xe831800cu, -8, 3, -12},
        LoadPc{0xe931800cu, -12, 3, -12},
    };
    State initial;
    initial.r[1] = 0x20001000;
    initial.r[0] = 111;
    initial.r[15] = 0x1000;
    initial.cpsr |= 0xa8000000;
    BlockReadFixture fixture;
    const RgdsArm11::Memory memory{&fixture, ReadBlock};
    for (const auto& mode : modes) {
        const std::array words{mode.word, 0xe3a0002au}; // Load-to-PC terminates the prefix.
        const auto block = NativeBlock::Compile(words, false, false, true);
        assert(block && block->LoadsProgramCounter() && block->InstructionCount() == 1);
        const auto address = initial.r[1] + static_cast<std::uint32_t>(mode.displacement);
        for (const std::uint32_t target : {0xbaad1000u, 0x00100013u}) {
            fixture = {address, 0, mode.words, mode.words - 1, target};
            auto expected = initial;
            assert(RgdsArm11::StepArm(expected, memory, mode.word) == StepResult::Executed);
            fixture.reads = 0;
            auto actual = initial;
            assert(block->Run(actual, {}, memory));
            assert(fixture.reads == mode.words && std::ranges::equal(actual.r, expected.r));
            assert(actual.r[0] == initial.r[0] && actual.r[1] == initial.r[1] +
                   static_cast<std::uint32_t>(mode.writeback));
            assert(actual.r[15] == (target & ~1u) && actual.cpsr == expected.cpsr);
            assert(actual.cpsr == (initial.cpsr | ((target & 1u) << 5)));
        }

        fixture = {address, 0, mode.words - 1, mode.words - 1, 0x00100013u};
        auto actual = initial;
        assert(!block->Run(actual, {}, memory));
        assert(fixture.reads == mode.words && std::ranges::equal(actual.r, initial.r));
        assert(actual.cpsr == initial.cpsr);

        fixture = {address, 0, mode.words, mode.words - 1, 0xbaad1002u};
        assert(!block->Run(actual, {}, memory));
        assert(fixture.reads == mode.words && std::ranges::equal(actual.r, initial.r));
        assert(actual.cpsr == initial.cpsr);
    }

    constexpr std::array decrement{0xe931800cu};
    const auto underflow = NativeBlock::Compile(decrement, false, false, true);
    assert(underflow);
    initial.r[1] = 8;
    fixture = {};
    auto actual = initial;
    assert(!underflow->Run(actual, {}, memory));
    assert(fixture.reads == 0 && std::ranges::equal(actual.r, initial.r));
}

void TestDirectReads() {
    constexpr std::uint32_t base = 0x20000000;
    std::array<std::byte, 4096> bytes{};
    for (unsigned i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<std::byte>(i + 0x80);
    const RgdsArm11::DirectReadPage page{bytes.data(), base};
    const RgdsArm11::Memory memory{&bytes, [](void* context, std::uint32_t address,
                                             unsigned width, std::uint32_t& value) {
        const auto& bytes = *static_cast<const std::array<std::byte, 4096>*>(context);
        const auto offset = address - base;
        if (offset > bytes.size() - width || (offset & (width - 1))) return false;
        value = 0;
        for (unsigned i = 0; i < width; ++i) {
            value |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8 * i);
        }
        return true;
    }};
    constexpr std::array arm{0xe2904004u, 0xe4942004u, 0xe1d430f2u, 0x17946101u,
                             0xe8b40021u, 0xee1d7f70u};
    auto block = NativeBlock::Compile(arm, false, false, false, false, true);
    assert(block && block->InstructionCount() == arm.size() && block->UsesDirectRead() &&
           block->UsesThreadPointer());
    State initial;
    initial.r[0] = base;
    initial.r[1] = 2;
    initial.r[4] = base;
    initial.r[15] = 0x1000;
    initial.thread_pointer = 0x12345678;
    auto expected = initial;
    for (auto word : std::span{arm}.first(arm.size() - 1)) {
        assert(RgdsArm11::StepArm(expected, memory, word) == StepResult::Executed);
    }
    assert(RgdsArm11::StepThreadPointer(expected, arm.back(), expected.thread_pointer) ==
           StepResult::Executed);
    assert(block->PredictReadAddress(initial) == base);
    auto actual = initial;
    assert(block->Run(actual, {}, {}, page));
    assert(std::ranges::equal(actual.r, expected.r) && actual.cpsr == expected.cpsr);

    for (auto address : {base + 1, base + 4088, base + 4096}) {
        auto refused = initial;
        refused.r[0] = address;
        refused.cpsr |= 0xb8000000;
        actual = refused;
        assert(!block->Run(actual, {}, {}, page));
        assert(std::ranges::equal(actual.r, refused.r) && actual.cpsr == refused.cpsr);
    }
    constexpr std::array conditional{0x05902004u}; // LDREQ r2, [r0, #4]
    const auto skipped = NativeBlock::Compile(conditional, false, false, false, false, true);
    actual = initial;
    assert(skipped && skipped->Run(actual) && actual.r[2] == initial.r[2] && actual.r[15] == 0x1004);

    constexpr std::array thumb{0x9c02u, 0x5642u, 0x88c6u};
    block = NativeBlock::Compile(thumb, true, false, false, false, true);
    assert(block && block->InstructionCount() == thumb.size());
    initial.cpsr |= 0x20;
    initial.r[13] = base;
    expected = initial;
    for (auto word : thumb) {
        assert(RgdsArm11::StepThumb(expected, memory, word) == StepResult::Executed);
    }
    actual = initial;
    assert(block->Run(actual, {}, {}, page));
    assert(std::ranges::equal(actual.r, expected.r) && actual.cpsr == expected.cpsr);
}

void TestAlternateReadPage() {
    constexpr unsigned first_base = 0x20000000;
    constexpr unsigned second_base = 0x20001000;
    std::array<std::byte, 4096> first{};
    std::array<std::byte, 4096> second{};
    first[4] = std::byte{0xa0};
    first[8] = std::byte{0xb0};
    first[4092] = std::byte{0xc0};
    second[0] = std::byte{0x30};
    second[4] = std::byte{0x40};
    const RgdsArm11::DirectReadPage both{first.data(), first_base, second.data(), second_base};
    constexpr std::array words{0xe5902004u, 0xe5903008u, 0x15914004u};
    const auto one_page = NativeBlock::Compile(words, false, false, false, false, true);
    const auto block = NativeBlock::Compile(words, false, false, false, false, true, false, true);
    assert(one_page && !one_page->HasAlternateReadHint());
    assert(block && block->InstructionCount() == words.size() && block->HasAlternateReadHint());
    State original;
    original.r[0] = first_base;
    original.r[1] = second_base;
    original.r[15] = 0x1000;
    original.cpsr |= 0xa8000000;
    assert(block->PredictReadAddress(original) == first_base + 4);
    assert(block->PredictAlternateReadAddress(original) == second_base + 4);
    auto actual = original;
    assert(!one_page->Run(actual, {}, {}, both));
    assert(std::ranges::equal(actual.r, original.r) && actual.cpsr == original.cpsr);
    assert(block->Run(actual, {}, {}, both));
    assert(actual.r[2] == 0xa0 && actual.r[3] == 0xb0 && actual.r[4] == 0x40 &&
           actual.r[15] == 0x100c && actual.cpsr == original.cpsr);

    auto refused = original;
    refused.r[1] = first_base + 8192;
    actual = refused;
    assert(!block->Run(actual, {}, {}, both));
    assert(std::ranges::equal(actual.r, refused.r) && actual.cpsr == refused.cpsr);
    refused.r[1] = second_base + 2;
    actual = refused;
    assert(!block->Run(actual, {}, {}, both));
    assert(std::ranges::equal(actual.r, refused.r) && actual.cpsr == refused.cpsr);

    constexpr std::array cross_page{0xe8b10045u}; // LDMIA r1!, {r0,r2,r6}.
    const auto multiple = NativeBlock::Compile(cross_page, false, false, false, false, true, false, true);
    assert(multiple && multiple->HasAlternateReadHint());
    actual = original;
    actual.r[1] = second_base - 4;
    assert(multiple->PredictReadAddress(actual) == second_base - 4);
    assert(multiple->PredictAlternateReadAddress(actual) == second_base);
    assert(multiple->Run(actual, {}, {}, both));
    assert(actual.r[0] == 0xc0 && actual.r[2] == 0x30 && actual.r[6] == 0x40 &&
           actual.r[1] == second_base + 8);

    // Guest page zero may be present only in the alternate slot.
    const auto zero = NativeBlock::Compile(std::span{words}.first(1), false, false, false,
                                           false, true, false, true);
    assert(zero);
    actual = original;
    actual.r[0] = 0;
    assert(zero->Run(actual, {}, {}, {nullptr, 0, first.data(), 0}));
    assert(actual.r[2] == 0xa0);
}

void TestStackStores() {
    // ADDS r0, #1; STMDBEQ sp!, {r0, r1, r7, lr}; MOV r1, #0.
    constexpr std::array words{0xe2900001u, 0x092d4083u, 0xe3a01000u};
    const auto without_stores = NativeBlock::Compile(words, false);
    const auto block = NativeBlock::Compile(words, false, false, false, false, false, true);
    assert(without_stores && without_stores->InstructionCount() == 1);
    assert(block && block->UsesStackStore() && block->InstructionCount() == 2);

    State initial;
    initial.r[0] = 0xffffffff;
    initial.r[1] = 0x12345678;
    initial.r[7] = 0xfedcba98;
    initial.r[13] = 0x20000100;
    initial.r[14] = 0xabcd1234;
    initial.r[15] = 0x1000;
    RgdsArm11::NativeStoreBatch actual_stores{.base = 0xaa, .count = 16};
    auto actual = initial;
    assert(!block->Run(actual));
    assert(std::ranges::equal(actual.r, initial.r) && actual.cpsr == initial.cpsr);
    assert(block->Run(actual, {}, {}, {}, &actual_stores));

    RgdsArm11::NativeStoreBatch expected_stores;
    const RgdsArm11::Memory memory{&expected_stores, nullptr,
        [](void* context, std::uint32_t address, unsigned width, std::uint32_t word) {
            auto& batch = *static_cast<RgdsArm11::NativeStoreBatch*>(context);
            if (!batch.count) batch.base = address;
            assert(width == 4 && address == batch.base + 4 * batch.count && batch.count < 16);
            batch.values[batch.count++] = word;
            return true;
        }};
    auto expected = initial;
    for (const auto word : std::span{words}.first(2)) {
        assert(RgdsArm11::StepArm(expected, memory, word) == StepResult::Executed);
    }
    assert(std::ranges::equal(actual.r, expected.r) && actual.cpsr == expected.cpsr);
    assert(actual_stores.base == expected_stores.base && actual_stores.count == 4 &&
           actual_stores.count == expected_stores.count && actual_stores.values == expected_stores.values);

    auto skipped = initial;
    skipped.r[0] = 0;
    skipped.r[13] = 1;
    actual_stores = {.base = 0xaa, .count = 16};
    assert(block->Run(skipped, {}, {}, {}, &actual_stores));
    assert(actual_stores.count == 0 && actual_stores.base == 0xaa && skipped.r[13] == 1 &&
           skipped.r[0] == 1 && skipped.r[15] == 0x1008);

    for (const auto sp : {8u, 0x20000002u, 0x20000003u}) {
        auto invalid_stack = initial;
        invalid_stack.r[13] = sp;
        actual = invalid_stack;
        actual_stores = {.base = 0xaa, .count = 16};
        assert(!block->Run(actual, {}, {}, {}, &actual_stores));
        assert(actual_stores.base == 0xaa && actual_stores.count == 16);
        assert(std::ranges::equal(actual.r, invalid_stack.r) && actual.cpsr == invalid_stack.cpsr);
    }

    // A preceding denied direct load also leaves the batch and guest state untouched.
    constexpr std::array mixed{0xe5910000u, 0xe92d0001u}; // LDR r0, [r1]; PUSH {r0}.
    const auto with_read = NativeBlock::Compile(mixed, false, false, false, false, true, true);
    assert(with_read && with_read->InstructionCount() == 2 && with_read->UsesStackStore() &&
           with_read->UsesDirectRead());
    actual = initial;
    actual_stores = {.base = 0xaa, .count = 16};
    assert(!with_read->Run(actual, {}, {}, {}, &actual_stores));
    assert(actual_stores.base == 0xaa && actual_stores.count == 16);
    assert(std::ranges::equal(actual.r, initial.r) && actual.cpsr == initial.cpsr);
    constexpr std::array<std::byte, 4096> page{std::byte{0x78}, std::byte{0x56}};
    actual.r[1] &= ~4095u;
    assert(with_read->Run(actual, {}, {}, {page.data(), actual.r[1]}, &actual_stores));
    assert(actual_stores.base == initial.r[13] - 4 && actual_stores.count == 1 &&
           actual_stores.values[0] == 0x5678 && actual.r[0] == 0x5678);

    for (const auto invalid : {0xe92d0000u, 0xe92d2000u, 0xe92d8000u, 0xe92c4000u, 0xe90d4000u}) {
        assert(!NativeBlock::Compile(std::span{&invalid, 1}, false, false, false, false, false, true));
    }
}

void TestLiteral() {
    // ADDS r0, #1; LDR r1, [PC, #4]; ORRS r3, r1, #0; LDRNE r2, [PC, #-4].
    // Both loads read 0x1010 for a block starting at 0x1000.
    constexpr std::array arm{0xe2900001u, 0xe59f1004u, 0xe3913000u, 0x151f2004u};
    const auto without_literals = NativeBlock::Compile(arm, false);
    assert(without_literals && without_literals->InstructionCount() == 1 &&
           !without_literals->UsesLiteralReads());
    const auto with_literals = NativeBlock::Compile(arm, false, true);
    assert(with_literals && with_literals->InstructionCount() == 4 && with_literals->UsesLiteralReads());

    State initial;
    initial.r[0] = 0xffffffff;
    initial.r[2] = 0x9876abcd;
    initial.r[15] = 0x1000;
    auto unchanged = initial;
    assert(!with_literals->Run(unchanged));
    assert(std::ranges::equal(unchanged.r, initial.r) && unchanged.cpsr == initial.cpsr);

    LiteralFixture fixture{0x1010, 0};
    const RgdsArm11::Memory memory{&fixture, ReadLiteral};
    Compare(*with_literals, initial, false, arm, memory);
    fixture.value = 0x81234567; // The same native block must observe current RAM.
    Compare(*with_literals, initial, false, arm, memory);
    assert(fixture.reads == 7); // The interpreter's conditional load is skipped once.

    fixture.reads = 0;
    fixture.deny_after = 1;
    assert(!with_literals->Run(unchanged, memory));
    assert(fixture.reads == 2);
    assert(std::ranges::equal(unchanged.r, initial.r) && unchanged.cpsr == initial.cpsr);

    unchanged.r[15] = 0x1ff0;
    const auto boundary = unchanged;
    fixture.reads = 0;
    fixture.permitted_address = 0x2000;
    assert(!with_literals->Run(unchanged, memory));
    assert(fixture.reads == 0);
    assert(std::ranges::equal(unchanged.r, boundary.r) && unchanged.cpsr == boundary.cpsr);

    // Thumb's architectural PC for a literal aligns down after the +4 offset.
    constexpr std::array thumb{0x4901u, 0x1c4au}; // LDR r1, [PC, #4]; ADDS r2,r1,#1.
    const auto thumb_block = NativeBlock::Compile(thumb, true, true);
    assert(thumb_block && thumb_block->UsesLiteralReads() && thumb_block->InstructionCount() == 2);
    initial.r[15] = 0x1002;
    initial.cpsr |= 0x20;
    fixture = {0x1008, 0xaabbccdd};
    Compare(*thumb_block, initial, true, thumb, memory);
    assert(fixture.reads == 2);
}

void TestPrefix() {
    constexpr std::array words{0xe2900001u, 0xe5911000u, 0xe3a000ffu};
    auto block = NativeBlock::Compile(words, false);
    assert(block && block->InstructionCount() == 1);
    assert(!NativeBlock::Compile(std::span{words}.subspan(1), false));

    State state;
    state.r[0] = 0xffffffff;
    state.r[15] = 0x1000;
    state.cpsr = 0x08000010;
    assert(block->Run(state));
    assert(state.r[0] == 0 && state.r[15] == 0x1004 && state.cpsr == 0x68000010);
    state.cpsr |= 0x20;
    assert(!block->Run(state) && state.r[15] == 0x1004);
}

unsigned TestArithmetic(std::mt19937& random, bool thumb) {
    constexpr unsigned blocks = 2048;
    unsigned covered = 0;
    for (unsigned block_id = 0; block_id < blocks; ++block_id) {
        std::array<std::uint32_t, 12> words;
        for (auto& word : words) {
            if (thumb) {
                // Sample the integer and branch encoding families more often than memory.
                constexpr std::array prefixes{0u, 0x2000u, 0x4000u, 0xa000u, 0xc000u, 0xe000u};
                word = prefixes[Field(random, prefixes.size())] | Field(random, 8192);
            } else {
                word = ArmData(random);
            }
        }
        auto block = NativeBlock::Compile(words, thumb);
        if (!block) {
            assert(thumb);
            continue;
        }
        Compare(*block, RandomState(random, thumb), thumb, words);
        covered += block->InstructionCount();
    }
    return covered;
}

void TestDirectBranch(std::mt19937& random, bool thumb) {
    for (unsigned i = 0; i < 1024; ++i) {
        const auto word = thumb ? (i & 1 ? 0xe000u | Field(random, 2048)
                                         : 0xd000u | (Field(random, 14) << 8) | Field(random, 256))
                                : (Field(random, 15) << 28) | 0x0a000000u | Field(random, 1u << 25);
        const std::array words{word, 0u};
        auto block = NativeBlock::Compile(words, thumb);
        assert(block && block->InstructionCount() == 1);
        Compare(*block, RandomState(random, thumb), thumb, words);
    }
}

void TestRegisterShiftEdges() {
    constexpr std::array amounts{0u, 1u, 31u, 32u, 33u, 63u, 255u, 256u};
    for (unsigned kind = 0; kind < 4; ++kind) {
        const std::array arm{0xe1b02112u | (kind << 5)}; // MOVS r2, r2, <shift> r1
        const unsigned op = kind == 3 ? 7 : kind + 2;
        const std::array thumb{0x400au | (op << 6)}; // <shift>S r2, r1
        for (const bool is_thumb : {false, true}) {
            const auto& words = is_thumb ? thumb : arm;
            const auto block = NativeBlock::Compile(words, is_thumb);
            assert(block && block->InstructionCount() == 1);
            for (const auto amount : amounts) {
                for (const auto carry : {0u, 1u}) {
                    State state;
                    state.r[1] = amount;
                    state.r[2] = 0x80000003;
                    state.cpsr = 0x10000010 | (carry << 29) | (is_thumb ? 0x20 : 0);
                    Compare(*block, state, is_thumb, words);
                }
            }
        }
    }
}

void TestMultiply(std::mt19937& random) {
    for (unsigned i = 0; i < 512; ++i) {
        const unsigned accumulator = i & 2 ? Field(random, 15) : 0;
        const std::array words{(Field(random, 15) << 28) | ((i & 3) << 20) |
                               (Field(random, 15) << 16) | (accumulator << 12) |
                               (Field(random, 15) << 8) | 0x90 | Field(random, 15)};
        auto block = NativeBlock::Compile(words, false);
        assert(block && block->InstructionCount() == 1);
        Compare(*block, RandomState(random, false), false, words);
    }
}

void TestArmv6Media(std::mt19937& random) {
    for (unsigned i = 0; i < 256; ++i) {
        const unsigned condition = (i % 3 == 0 ? Field(random, 15) : 14) << 28;
        const unsigned rd = Field(random, 15);
        const unsigned rn = Field(random, 15);
        const unsigned rm = Field(random, 15);
        const unsigned hi = (rd + 1 + Field(random, 14)) % 15;
        const unsigned rs = Field(random, 15);
        const unsigned field_pair = (rd << 12) | rm;
        const unsigned shift = Field(random, 32) << 7;
        const unsigned long_flags = (i & 7) << 20;
        const unsigned dsp_kind = (i >> 2) & 3;
        const unsigned dsp_halfwords = i & 3;
        const unsigned dsp_accumulator = dsp_kind == 3 || (dsp_kind == 1 && (dsp_halfwords & 1))
                                              ? 0 : rd;
        constexpr unsigned extensions[] = {0, 2, 3, 4, 6, 7};
        const auto extend_kind = extensions[i % std::size(extensions)] << 20;
        const std::array words{
            condition | 0x0320f000u | (i & 1),
            condition | 0x016f0f10u | field_pair,
            condition | 0x06bf0f30u | field_pair,
            condition | 0x06bf0fb0u | field_pair,
            condition | 0x06ff0fb0u | field_pair,
            condition | 0x06800070u | extend_kind | (Field(random, 4) << 10) |
                ((i & 1 ? rn : 15) << 16) | field_pair,
            condition | 0x06800010u | (rn << 16) | shift | ((i & 1) << 6) | field_pair,
            condition | 0x06800fb0u | (rn << 16) | field_pair,
            condition | 0x00800090u | long_flags | (hi << 16) | (rs << 8) | field_pair,
            condition | 0x01000080u | (dsp_kind << 21) | (hi << 16) |
                (dsp_accumulator << 12) | (rs << 8) | (dsp_halfwords << 5) | rm,
        };
        const auto block = NativeBlock::Compile(words, false);
        assert(block && block->InstructionCount() == words.size());
        auto state = RandomState(random, false);
        state.cpsr |= Field(random, 16) << 16;
        Compare(*block, state, false, words);

        std::array thumb_words{0xb200u, 0xb240u, 0xb280u, 0xb2c0u, 0xba00u, 0xba40u, 0xbac0u};
        for (auto& word : thumb_words) {
            word |= (Field(random, 8) << 3) | Field(random, 8);
        }
        const auto thumb = NativeBlock::Compile(thumb_words, true);
        assert(thumb && thumb->InstructionCount() == thumb_words.size());
        Compare(*thumb, RandomState(random, true), true, thumb_words);
    }

    // The Q flag is sticky and independent of both host and guest NZCV.
    constexpr std::array sticky{0xe1003281u, 0xe1043281u, 0xe1b05004u};
    const auto block = NativeBlock::Compile(sticky, false);
    assert(block && block->InstructionCount() == sticky.size());
    State state;
    state.r[1] = 0x8000;
    state.r[2] = 0x8000;
    state.r[3] = 0x7fffffff;
    state.cpsr = 0x30000010;
    Compare(*block, state, false, sticky);

    // A speculative RAM failure must discard a preceding DSP overflow.
    constexpr std::array rejected{sticky.front(), 0xe5956000u}; // LDR r6, [r5].
    const auto direct = NativeBlock::Compile(rejected, false, false, false, false, true);
    assert(direct && direct->InstructionCount() == rejected.size() && direct->UsesDirectRead());
    const State original = state;
    assert(!direct->Run(state));
    assert(state.cpsr == original.cpsr && std::ranges::equal(state.r, original.r));
}

void TestBranchExchange(std::mt19937& random, bool thumb) {
    for (unsigned i = 0; i < 512; ++i) {
        const bool link = (i & 1) != 0;
        const unsigned target = Field(random, link ? 15 : 16);
        const auto branch = thumb ? 0x4700u | (link << 7) | (target << 3)
                                  : (Field(random, 15) << 28) | 0x012fff10u | (link << 5) | target;
        // Prepend a flag-setting register change. The condition and branch
        // target must reflect any state produced by the same native block.
        const std::array words{thumb ? 0x3001u : 0xe2900001u, branch, 0u};
        const auto block = NativeBlock::Compile(words, thumb);
        assert(block && block->InstructionCount() == 2);
        Compare(*block, RandomState(random, thumb), thumb, words);
    }
    if (!thumb) {
        for (unsigned i = 0; i < 512; ++i) {
            const std::array words{0xfa000000u | Field(random, 1u << 25), 0u};
            const auto block = NativeBlock::Compile(words, false);
            assert(block && block->InstructionCount() == 1);
            Compare(*block, RandomState(random, false), false, words);
        }
    }
}

} // namespace

int main() {
    if (!NativeBlock::SupportsHost()) {
        std::fprintf(stderr, "native JIT verification requires a little-endian AArch64 host\n");
        return 77;
    }
    TestPrefix();
    TestLiteral();
    TestEntryRead();
    TestEntryBlockRead();
    TestBlockAddressModes();
    TestEntryLoadPc();
    TestDirectReads();
    TestAlternateReadPage();
    TestStackStores();
    TestRegisterShiftEdges();
    std::mt19937 random{0xac006};
    const unsigned arm = TestArithmetic(random, false);
    const unsigned thumb = TestArithmetic(random, true);
    TestDirectBranch(random, false);
    TestDirectBranch(random, true);
    TestMultiply(random);
    TestArmv6Media(random);
    TestBranchExchange(random, false);
    TestBranchExchange(random, true);
    std::printf("Native JIT differential checks passed for %u ARM and %u Thumb arithmetic "
                "instructions, 3584 branches, 512 multiply cases, 128 shift edge cases and "
                "guarded PC-relative and entry RAM loads, all LDM modes, load-to-PC branches "
                "and 4352 ARMv6 media and wide multiply instructions\n",
                arm, thumb);
}
