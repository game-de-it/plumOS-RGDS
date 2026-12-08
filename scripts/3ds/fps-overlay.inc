// SPDX-License-Identifier: GPL-3.0-or-later

void RendererVulkan::DrawFpsOverlay(const Layout::FramebufferLayout& layout) {
    const auto text = render_window.GetFpsOverlayText();
    if (text.empty() || layout.width != 400 || layout.height != 480)
        return;

    // The native RGDS layout places the upper LCD at the origin. Use the existing cursor
    // pipeline to draw all glyphs together after clearing a small background rectangle.
    constexpr int left = 10, top = 8, scale = 2, advance = 4 * scale;
    constexpr std::string_view signs = "0123456789.%ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    constexpr std::array<std::array<u8, 5>, signs.size()> glyphs{{
        {{7, 5, 5, 5, 7}}, {{2, 6, 2, 2, 7}}, {{7, 1, 7, 4, 7}}, {{7, 1, 7, 1, 7}},
        {{5, 5, 7, 1, 1}}, {{7, 4, 7, 1, 7}}, {{7, 4, 7, 5, 7}}, {{7, 1, 2, 2, 2}},
        {{7, 5, 7, 5, 7}}, {{7, 5, 7, 1, 7}}, {{0, 0, 0, 0, 2}}, {{5, 1, 2, 4, 5}},
        {{2, 5, 7, 5, 5}}, {{6, 5, 6, 5, 6}}, {{7, 4, 4, 4, 7}}, {{6, 5, 5, 5, 6}},
        {{7, 4, 6, 4, 7}}, {{7, 4, 6, 4, 4}}, {{7, 4, 5, 5, 7}}, {{5, 5, 7, 5, 5}},
        {{7, 2, 2, 2, 7}}, {{1, 1, 1, 5, 7}}, {{5, 5, 6, 5, 5}}, {{4, 4, 4, 4, 7}},
        {{5, 7, 7, 5, 5}}, {{5, 7, 7, 7, 5}}, {{7, 5, 5, 5, 7}}, {{7, 5, 7, 4, 4}},
        {{7, 5, 5, 7, 1}}, {{6, 5, 6, 5, 5}}, {{7, 4, 7, 1, 7}}, {{7, 2, 2, 2, 2}},
        {{5, 5, 5, 5, 7}}, {{5, 5, 5, 5, 2}}, {{5, 5, 7, 7, 5}}, {{5, 5, 2, 5, 5}},
        {{5, 5, 2, 2, 2}}, {{7, 1, 2, 4, 7}},
    }};

    if (fps_overlay_text != text) {
        fps_overlay_text = text;
        fps_overlay_vertices.clear();
        int x = left;
        for (char sign : text) {
            const auto index = signs.find(sign);
            if (index != std::string_view::npos) {
                for (int row = 0; row < 5; ++row) {
                    for (int col = 0; col < 3; ++col) {
                        if ((glyphs[index][row] & (4 >> col)) == 0)
                            continue;
                        const float x0 = 2.0f * (x + col * scale) / layout.width - 1.0f;
                        const float y0 = 2.0f * (top + row * scale) / layout.height - 1.0f;
                        const float x1 = x0 + 2.0f * scale / layout.width;
                        const float y1 = y0 + 2.0f * scale / layout.height;
                        const float triangles[] = {x0, y0, x1, y0, x1, y1, x0, y0, x1, y1, x0, y1};
                        fps_overlay_vertices.insert(fps_overlay_vertices.end(),
                                                    std::begin(triangles), std::end(triangles));
                    }
                }
            }
            x += advance;
        }
    }

    const u64 size = fps_overlay_vertices.size() * sizeof(float);
    auto [data, offset, invalidate] = vertex_buffer.Map(size, 16);
    std::memcpy(data, fps_overlay_vertices.data(), size);
    vertex_buffer.Commit(size);

    const u32 count = static_cast<u32>(fps_overlay_vertices.size() / 2);
    const auto width = static_cast<u32>(text.size() * advance + 4);
    scheduler.Record([this, offset, count, width](vk::CommandBuffer cmdbuf) {
        constexpr vk::ClearAttachment background{
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .colorAttachment = 0,
            .clearValue = vk::ClearColorValue{std::array{0.04f, 0.04f, 0.04f, 1.0f}},
        };
        const vk::ClearRect area{
            .rect = {{left - 3, top - 3}, {width, 5 * scale + 6}},
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
        cmdbuf.clearAttachments(background, area);
        cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, cursor_pipeline);
        cmdbuf.bindVertexBuffers(0, vertex_buffer.Handle(), {0});
        cmdbuf.draw(count, 1, static_cast<u32>(offset / (sizeof(float) * 2)), 0);
    });
}

bool RendererVulkan::ShouldPresentRgdsFrame() {
    using Clock = std::chrono::steady_clock;
    if (!render_window.IsThirtyFpsPresentation()) {
        rgds_present_deadline = {};
        rgds_present_slot = 0;
        return true;
    }
    if (const u64 slot = render_window.GetThirtyFpsSlot()) {
        if (slot == rgds_present_slot)
            return false;
        rgds_present_slot = slot;
        return true;
    }

    constexpr auto interval = std::chrono::nanoseconds{1'000'000'000 / 30};
    const auto now = Clock::now();
    if (now < rgds_present_deadline)
        return false;
    if (now - rgds_present_deadline >= interval)
        rgds_present_deadline = now;
    rgds_present_deadline += interval;
    return true;
}
