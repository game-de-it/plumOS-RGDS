// Copyright 2026 plumOS-RGDS contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Pica::Rgds {

struct PreparedPrefix {
    using Word = std::uint32_t;
    static constexpr std::size_t MaxCommands = 64;

    struct Write {
        Word reg;
        Word value;
        Word mask;
    };

    void Copy(const void* source, std::size_t size) {
        const std::size_t bytes = std::min(size / (2 * sizeof(Word)), MaxCommands) * 2 * sizeof(Word);
        std::memcpy(original.data(), source, bytes);
        words = bytes / sizeof(Word);
    }

    template <typename OrdinaryRegister>
    void Decode(OrdinaryRegister ordinary, const std::array<Word, 16>& masks) {
        count = 0;
        for (std::size_t index = 0; index < words; index += 2) {
            const Word header = original[index + 1];
            const Word reg = header & 0xffff;
            if (((header >> 20) & 0xff) != 0 || !ordinary(reg)) {
                break;
            }
            const Word mask = masks[(header >> 16) & 0xf];
            writes[count++] = {reg, original[index] & mask, mask};
        }
    }

    bool Matches(const void* head, std::size_t available_words) const {
        const auto word_count = count * 2;
        return head && word_count != 0 && word_count <= available_words &&
               std::memcmp(original.data(), head, word_count * sizeof(Word)) == 0;
    }

    std::array<Word, MaxCommands * 2> original;
    std::array<Write, MaxCommands> writes;
    std::size_t words{};
    std::size_t count{};
    std::size_t applied{};
};

} // namespace Pica::Rgds
