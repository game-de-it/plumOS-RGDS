#include <array>
#include <cassert>
#include <fstream>
#include <string_view>

#include "visibility.h"

int main() {
    using namespace RgdsVisibility;
    assert(arm_path && output_path);
    assert(!Recording());
    {
        std::ofstream arm(arm_path);
        arm << 2;
    }
    FrameBoundary();
    assert(Recording());
    Read(VramStart - 8, 16, 1);
    Read(VramStart + VramSize, 1, 1);
    {
        const Draw draw;
        assert(InDraw());
        Read(VramStart + 8, 8, 5);
        Write(VramStart + VramSize - 4, 16, 3);
        assert(NoWriteDraw(2) == skip_no_effect);
    }
    assert(!InDraw());
    FrameBoundary();
    Overwrite(VramStart, 256, 11);
    FrameBoundary();
    assert(!Recording());

    std::ifstream trace(output_path, std::ios::binary);
    std::array<char, 8> magic;
    std::array<std::uint32_t, 2> bounds;
    trace.read(magic.data(), magic.size());
    trace.read(reinterpret_cast<char*>(bounds.data()), sizeof(bounds));
    assert((std::string_view{magic.data(), magic.size()} == "RGDSVIS1"));
    assert((bounds == std::array{VramStart, VramSize}));

    const std::array expected{
        Record{Kind::SegmentStart, 0, 0, 0, 1},
        Record{Kind::VBlank, 0, 0, 0, 1},
        Record{Kind::Read, 1, VramStart, 8, 0},
        Record{Kind::DrawBegin, 0, 0, 0, 1},
        Record{Kind::Read, 5, VramStart + 8, 8, 0},
        Record{Kind::MayWrite, 3, VramStart + VramSize - 4, 4, 0},
        Record{Kind::NoWriteDraw, 2, 0, 0, skip_no_effect ? 1u : 0u},
        Record{Kind::DrawEnd, 0, 0, 0, 1},
        Record{Kind::VBlank, 0, 0, 0, 2},
        Record{Kind::Overwrite, 11, VramStart, 256, 0},
        Record{Kind::Done, 0, 0, 0, 10},
    };
    for (const auto& want : expected) {
        Record got{};
        assert(trace.read(reinterpret_cast<char*>(&got), sizeof(got)));
        assert(got.kind == want.kind && got.source == want.source && got.address == want.address &&
               got.size == want.size && got.data == want.data);
    }
    assert(trace.peek() == EOF);
    assert(skipped_draws == (skip_no_effect ? 1u : 0u));
}
