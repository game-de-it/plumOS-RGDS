#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace Pica::Rgds {

/// Cache only runs of ordinary register writes between observable PICA events.
/// Checking the original words immediately before applying a plan permits reuse
/// across physical addresses without relying on command memory staying immutable.
class CommandCache {
public:
    using Word = std::uint32_t;
    static constexpr std::size_t MaxWords = 512;

    struct Write {
        Word reg;
        Word mask;
        Word bits;
    };

    struct Plan {
        std::vector<Write> writes;
        std::size_t word_count{};
        std::size_t command_count{};
    };

    struct Stats {
        std::uint64_t hits{};
        std::uint64_t builds{};
        std::uint64_t input_writes{};
        std::uint64_t output_writes{};
    };

    /// Return the longest cacheable prefix. The caller handles the next packet
    /// normally before looking up another run, even if that packet jumps lists.
    template <typename IsPlainRange>
    const Plan* Find(std::span<const Word> input, IsPlainRange&& is_plain_range) {
        input = input.first(std::min(input.size(), MaxWords));
        if (input.size() < MinWords || !PlainPacket(input, 0, is_plain_range)) {
            return nullptr;
        }
        const Header first{input[1]};
        if (first.extras == 0 && !PlainPacket(input, 2, is_plain_range)) {
            return nullptr;
        }

        // This hash only chooses a bucket. A byte comparison is mandatory.
        const std::uint64_t first_pair = input[0] | (std::uint64_t{input[1]} << 32);
        const auto hash = Mix(first_pair ^ (std::uint64_t{input.size()} << 7));
        auto& bucket = buckets[hash % buckets.size()];
        for (std::size_t way = 0; way < bucket.entries.size(); ++way) {
            const auto& entry = bucket.entries[way];
            const std::size_t count = entry.words.size();
            if (entry.window == input.size() && count && count <= input.size() &&
                std::memcmp(entry.words.data(), input.data(), count * sizeof(Word)) == 0) {
                // On a hit replace the other ways before evicting this one.
                if (bucket.next == way) {
                    bucket.next = (way + 1) % bucket.entries.size();
                }
                ++stats.hits;
                Account(entry.plan);
                return &entry.plan;
            }
        }

        // Parse ahead without changing PICA state. Malformed packets or
        // special writes terminate the prefix and pass to the normal parser.
        auto& entry = bucket.entries[bucket.next];
        Build(input, entry.plan, is_plain_range);
        if (entry.plan.word_count < MinWords || entry.plan.command_count < MinCommands) {
            // Build reuses the existing storage. Invalidate the corresponding
            // raw key even if the replacement prefix was uncacheable.
            entry.words.clear();
            return nullptr;
        }
        entry.words.assign(input.begin(), input.begin() + entry.plan.word_count);
        entry.window = input.size();
        bucket.next = (bucket.next + 1) % bucket.entries.size();
        ++stats.builds;
        Account(entry.plan);
        return &entry.plan;
    }

    const Stats& Counters() const { return stats; }

private:
    static constexpr std::size_t MinWords = 4;
    static constexpr std::size_t MinCommands = 2;
    static constexpr std::size_t RegisterCount = 0x300;
    static constexpr std::size_t NumberOfBuckets = 128;
    static constexpr std::size_t NumberOfWays = 4;
    static constexpr std::uint16_t Missing = 0xffff;

    struct Header {
        explicit Header(Word word)
            : reg{word & 0xffff}, mask{(word >> 16) & 0xf},
              extras{(word >> 20) & 0xff}, sequential{(word >> 31) != 0} {}

        Word reg;
        Word mask;
        Word extras;
        bool sequential;
    };

    struct Entry {
        Plan plan;
        std::vector<Word> words;
        std::size_t window{};
    };

    struct Bucket {
        std::array<Entry, NumberOfWays> entries;
        std::size_t next{};
    };

    template <typename IsPlainRange>
    static bool PlainPacket(std::span<const Word> input, std::size_t cursor,
                            IsPlainRange& is_plain_range) {
        if (input.size() - cursor < 2) {
            return false;
        }
        const Header header{input[cursor + 1]};
        const Word registers = header.sequential ? header.extras + 1 : 1;
        return input.size() - cursor - 2 >= header.extras && header.reg < RegisterCount &&
               registers <= RegisterCount - header.reg && is_plain_range(header.reg, registers);
    }

    template <typename IsPlainRange>
    void Build(std::span<const Word> input, Plan& plan, IsPlainRange& is_plain_range) {
        plan.writes.clear();
        plan.word_count = 0;
        plan.command_count = 0;

        std::size_t cursor = 0;
        while (cursor < input.size() && PlainPacket(input, cursor, is_plain_range)) {
            const Header header{input[cursor + 1]};
            const Word mask = ExpandMask(header.mask);
            if (header.extras == 0) {
                AppendWrite(plan, header.reg, mask, input[cursor]);
            } else if (header.sequential) {
                AppendWrite(plan, header.reg, mask, input[cursor]);
                for (Word extra = 0; extra < header.extras; ++extra) {
                    AppendWrite(plan, header.reg + extra + 1, mask, input[cursor + 2 + extra]);
                }
            } else {
                // All words target the same ordinary register with the same
                // mask. Its final value is sufficient, while all writes still
                // contribute to the emulated command delay.
                AppendWrite(plan, header.reg, mask, input[cursor + 1 + header.extras]);
            }
            plan.command_count += 1 + header.extras;
            plan.word_count = cursor + 2 + header.extras;
            cursor = (plan.word_count + 1) & ~std::size_t{1};
        }
        for (const auto& write : plan.writes)
            indices[write.reg] = Missing;
    }

    void AppendWrite(Plan& plan, Word reg, Word mask, Word value) {
        auto& index = indices[reg];
        if (index == Missing) {
            index = static_cast<std::uint16_t>(plan.writes.size());
            plan.writes.push_back({reg, mask, value & mask});
        } else {
            auto& write = plan.writes[index];
            write.bits = (write.bits & ~mask) | (value & mask);
            write.mask |= mask;
        }
    }

    void Account(const Plan& plan) {
        stats.input_writes += plan.command_count;
        stats.output_writes += plan.writes.size();
    }

    static constexpr Word ExpandMask(Word mask) {
        Word result = 0;
        for (Word lane = 0; lane < 4; ++lane) {
            if ((mask >> lane) & 1) {
                result |= 0xffu << (lane * 8);
            }
        }
        return result;
    }

    static constexpr std::uint64_t Mix(std::uint64_t value) {
        value ^= value >> 33;
        value *= 0xff51afd7ed558ccdULL;
        value ^= value >> 33;
        return value;
    }

    std::array<Bucket, NumberOfBuckets> buckets{};
    std::array<std::uint16_t, RegisterCount> indices = [] {
        std::array<std::uint16_t, RegisterCount> result{};
        result.fill(Missing);
        return result;
    }();
    Stats stats{};
};

} // namespace Pica::Rgds
