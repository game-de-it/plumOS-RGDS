#include "pica-command-cache.h"

#include <array>
#include <cassert>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

using Cache = Pica::Rgds::CommandCache;
using Word = Cache::Word;

namespace {

Word Mask(Word mask) {
    return (mask & 1 ? 0xffu : 0u) | (mask & 2 ? 0xff00u : 0u) |
           (mask & 4 ? 0xff0000u : 0u) | (mask & 8 ? 0xff000000u : 0u);
}

void Add(std::vector<Word>& words, Word reg, Word mask, Word value,
         std::span<const Word> extra = {}, bool sequence = false) {
    if (words.size() & 1)
        words.push_back(0xdeadbeef);
    words.push_back(value);
    words.push_back(reg | mask << 16 | static_cast<Word>(extra.size()) << 20 |
                    (sequence ? 1u << 31 : 0u));
    words.insert(words.end(), extra.begin(), extra.end());
}

using Registers = std::array<Word, 0x300>;
using Dirty = std::array<bool, 0x300>;

void Apply(Registers& registers, Dirty& dirty, const Cache::Plan& plan) {
    for (const auto& write : plan.writes) {
        registers[write.reg] = (registers[write.reg] & ~write.mask) | write.bits;
        dirty[write.reg] = true;
    }
}

std::size_t Interpret(Registers& registers, Dirty& dirty, std::span<const Word> words) {
    std::size_t commands = 0;
    std::size_t index = 0;
    while (index < words.size()) {
        assert(index + 1 < words.size());
        const Word value = words[index++];
        const Word header = words[index++];
        const Word id = header & 0xffff;
        const Word mask = Mask((header >> 16) & 0xf);
        const Word extras = (header >> 20) & 0xff;
        const auto write = [&](Word reg, Word bits) {
            registers[reg] = (registers[reg] & ~mask) | (bits & mask);
            dirty[reg] = true;
            ++commands;
        };
        write(id, value);
        for (Word extra = 0; extra < extras; ++extra)
            write(id + ((header >> 31) ? extra + 1 : 0), words[index++]);
        index = (index + 1) & ~std::size_t{1};
    }
    return commands;
}

void CheckPlan(std::span<const Word> words, const Cache::Plan& plan) {
    Registers expected{}, actual{};
    Dirty expected_dirty{}, actual_dirty{};
    expected.fill(0xe3c79f15);
    actual = expected;
    const auto count = Interpret(expected, expected_dirty, words.first(plan.word_count));
    Apply(actual, actual_dirty, plan);
    assert(actual == expected);
    assert(actual_dirty == expected_dirty);
    assert(plan.command_count == count);
}

void CheckSpecialAndMutation() {
    Cache cache;
    const auto is_plain = [](Word id, Word count) {
        return (id + count <= 19 || id > 19) && id + count <= 0x300;
    };
    std::vector<Word> commands;
    Add(commands, 4, 0x5, 0x87654321);
    constexpr std::array<Word, 3> same{0x11223344, 0x55667788, 0x99aabbcc};
    Add(commands, 4, 0x6, 0xfeedface, same);
    Add(commands, 5, 0x1, 0x12345678, same, true);
    const auto boundary = commands.size();
    // The first two writes are ordinary, but a sequential packet crossing
    // a trigger must stay intact under the original interpreter.
    Add(commands, 18, 0xf, 0, same, true);
    Add(commands, 27, 0xf, 0);
    const auto* plan = cache.Find(commands, is_plain);
    assert(plan && plan->word_count == boundary);
    assert(plan->command_count == 9 && plan->writes.size() == 5);
    CheckPlan(commands, *plan);
    const auto duplicate = commands;
    assert(cache.Find(duplicate, is_plain) == plan && cache.Counters().hits == 1);

    commands[6] ^= 0x800000;
    const auto* changed = cache.Find(commands, is_plain);
    assert(changed && cache.Counters().hits == 1);
    CheckPlan(commands, *changed);
    assert(cache.Find(duplicate, is_plain) == plan && cache.Counters().hits == 2);
    assert(cache.Find(std::span{commands}.subspan((boundary + 1) & ~std::size_t{1}),
                      is_plain) == nullptr);
}

void CheckRejectedPackets() {
    Cache cache;
    const auto is_plain = [](Word, Word) { return true; };
    const std::array<Word, 4> too_short{0x0, 0x30f00004, 0x333, 0x444};
    assert(cache.Find(too_short, is_plain) == nullptr);
    std::vector<Word> outside;
    constexpr std::array<Word, 2> values{0x11, 0x22};
    Add(outside, 0x2ff, 0xf, 0x33, values, true);
    assert(cache.Find(outside, is_plain) == nullptr);
}

void CheckRandomPrograms() {
    Cache cache;
    const auto is_plain = [](Word, Word) { return true; };
    std::mt19937 random(0x70696361);
    for (int i = 0; i < 1200; ++i) {
        std::vector<Word> commands;
        const Word length = 2 + static_cast<Word>(random() % 63);
        for (Word packet = 0; packet < length; ++packet) {
            std::array<Word, 4> extras{};
            for (auto& val : extras)
                val = static_cast<Word>(random());
            Add(commands, static_cast<Word>(random() % 48), static_cast<Word>(random() % 16),
                static_cast<Word>(random()),
                std::span{extras}.first(random() % (extras.size() + 1)), (random() & 1) != 0);
        }
        const auto* plan = cache.Find(commands, is_plain);
        assert(plan && plan->word_count == commands.size());
        CheckPlan(commands, *plan);
        assert(cache.Find(commands, is_plain) == plan);
    }
    assert(cache.Counters().hits >= 1200);
}

} // namespace

int main() {
    CheckSpecialAndMutation();
    CheckRejectedPackets();
    CheckRandomPrograms();
}
