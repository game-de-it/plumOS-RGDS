// Copyright 2026 plumOS-RGDS contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pica-worker-prep.h"
#include "rgds_pica_worker.h"

#include <chrono>
#include <cstdlib>

namespace {

using Prefix = Pica::Rgds::PreparedPrefix;
using Word = Prefix::Word;
using namespace std::chrono_literals;

void Check(bool condition) {
    if (!condition) {
        std::abort();
    }
}

constexpr Word Header(Word reg, Word mask, Word extra = 0) {
    return reg | (mask << 16) | (extra << 20);
}

std::array<Word, 16> Masks() {
    std::array<Word, 16> masks{};
    for (Word mask = 0; mask < masks.size(); ++mask) {
        for (Word byte = 0; byte < 4; ++byte) {
            if (mask & (1u << byte)) {
                masks[mask] |= 0xffu << (byte * 8);
            }
        }
    }
    return masks;
}

void Decode(Prefix& prefix) {
    prefix.Decode([](Word reg) { return reg < 0x300 && reg != 0x40; }, Masks());
}

void TestBoundaryAndOverlap() {
    VideoCore::Rgds::PicaWorker worker;
    using Data = std::array<Word, 8>;
    const Data packets{0x11223344, Header(7, 0b0101), 0xaabbccdd, Header(7, 0b1010),
                       0xdeadbeef, Header(0x40, 0b1111), 0, Header(9, 0b1111)};
    Prefix prefix;
    auto live = packets;
    prefix.Copy(live.data(), sizeof(live));

    const auto owner = std::this_thread::get_id();
    std::binary_semaphore decoder_arrived{0};
    std::binary_semaphore owner_arrived{0};
    worker.RunDuring([&] {
        Check(std::this_thread::get_id() != owner);
        decoder_arrived.release();
        Check(owner_arrived.try_acquire_for(2s));
        Decode(prefix);
    }, [&] {
        Check(std::this_thread::get_id() == owner);
        owner_arrived.release();
        Check(decoder_arrived.try_acquire_for(2s));
        live[0] ^= 1;
    });

    Check(!prefix.Matches(live.data(), live.size()));
    Check(prefix.Matches(packets.data(), packets.size()));
    Check(prefix.count == 2);
    Check(!prefix.Matches(packets.data(), 3));
    Word register_seven{};
    for (std::size_t n = 0; n < prefix.count; ++n) {
        const auto& write = prefix.writes[n];
        Check(write.reg == 7);
        register_seven = (register_seven & ~write.mask) | write.value;
    }
    Check(register_seven == 0xaa22cc44);
    worker.RecordPrepared(prefix.count);

    auto chained = packets;
    chained[3] = Header(9, 0xf, 1);
    prefix.Copy(chained.data(), sizeof(chained));
    Decode(prefix);
    Check(prefix.count == 1);

    chained[1] = Header(0xffff, 0xf);
    prefix.Copy(chained.data(), sizeof(chained));
    Decode(prefix);
    Check(prefix.count == 0);
}

} // namespace

int main() {
    TestBoundaryAndOverlap();
}
