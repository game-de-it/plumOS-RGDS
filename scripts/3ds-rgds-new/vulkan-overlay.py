#!/usr/bin/env python3
from pathlib import Path
import shutil
import sys

src = Path(sys.argv[1])
project = Path(__file__).resolve().parent
scheduler_header = 'video_core/rgds_frame_scheduler.h'
shutil.copy2(project / 'frame-scheduler.h', src / scheduler_header)


def change(filename, anchor, replacement):
    path = src / filename
    original = path.read_text()
    if original.count(anchor) != 1:
        raise ValueError(f'{filename}: expected one anchor {anchor!r}')
    path.write_text(original.replace(anchor, replacement, 1))


def use_scheduler(filename, anchor):
    change(filename, anchor, anchor + f'\n#include "{scheduler_header}"')


gpu = 'video_core/gpu.cpp'
use_scheduler(gpu, '#include "core/core_timing.h"')
change(gpu, '    // Notify debugger about the buffer swap.', '''    if (RgdsFrameScheduler::enabled)
        ++(screen_id == 0 ? RgdsFrameScheduler::counters.upper_swaps
                         : RgdsFrameScheduler::counters.lower_swaps);

    // Notify debugger about the buffer swap.''')
change(gpu, '    impl->renderer->SwapBuffers();', '''    impl->renderer->SwapBuffers();
    if (RgdsFrameScheduler::enabled)
        RgdsFrameScheduler::CompleteGuestVBlank();''')

audio = 'audio_core/dsp_interface.cpp'
use_scheduler(audio, '#include "audio_core/dsp_interface.h"')
change(audio, '''            LOG_INFO(Audio_Sink, "RGDS audio buffer: held {}/{} frames", repeated, requested);''', '''            if (RgdsFrameScheduler::enabled) {
                std::fprintf(stderr, "RGDS NEW AUDIO %llu %zu %zu\\n",
                             RgdsFrameScheduler::MonotonicUs(), repeated, requested);
            } else {
                LOG_INFO(Audio_Sink, "RGDS audio buffer: held {}/{} frames", repeated, requested);
            }''')

if '--telemetry-only' in sys.argv[2:]:
    sys.exit(0)

vulkan = 'video_core/renderer_vulkan/'
framebuffer = vulkan + 'vk_texture_runtime.h'
change(framebuffer, '    u32 Scale() const noexcept {', '''    [[nodiscard]] vk::Extent2D Extent() const noexcept {
        return {width, height};
    }

    u32 Scale() const noexcept {''')

manager_header = vulkan + 'vk_render_manager.h'
use_scheduler(manager_header, '#include "common/math_util.h"')
change(manager_header, '    void EndRendering();', '''    void EndRendering();

    /// Seals the current pass and starts a fresh submission budget.
    void EndSubmission();''')
change(manager_header, '    u32 num_draws{};', '''    u32 num_draws{};
    RgdsFrameScheduler::SubmissionBudget submission_budget;''')

manager = vulkan + 'vk_render_manager.cpp'
change(manager, '''    const RenderPass new_pass = {
        .framebuffer = framebuffer->Handle(),
        .render_pass = framebuffer->RenderPass(),
        .render_area = render_area,''', '''    const bool merge_scissors = RgdsFrameScheduler::reuse_render_area &&
                                framebuffer->Samples() == 1 && framebuffer->Scale() == 1 &&
                                !framebuffer->shadow_rendering;
    const RenderPass new_pass = {
        .framebuffer = framebuffer->Handle(),
        .render_pass = framebuffer->RenderPass(),
        // Every draw still has its original Vulkan scissor. A common render area
        // keeps matching attachments live across adjacent viewport/scissor changes.
        .render_area = merge_scissors ? vk::Rect2D{{0, 0}, framebuffer->Extent()} : render_area,''')
change(manager, '''    images = framebuffer->Images();
    aspects = framebuffer->Aspects();
    shadow_rendering = framebuffer->shadow_rendering;
    BeginRendering(new_pass);''', '''    if (RgdsFrameScheduler::enabled) {
        const auto next_images = framebuffer->Images();
        const auto next_aspects = framebuffer->Aspects();
        if (pass != new_pass || images != next_images || aspects != next_aspects ||
            shadow_rendering != framebuffer->shadow_rendering) {
            // Record visibility using the ending pass's attachments before replacing
            // them. Transfer, readback and texture-feedback callers can also seal it.
            EndRendering();
            if (RgdsFrameScheduler::paced_submission && instance.ShouldFlush() &&
                submission_budget.ShouldDispatch()) {
                scheduler.Flush();
            }
        }
        if (RgdsFrameScheduler::paced_submission)
            submission_budget.RecordDraw();
    }
    images = framebuffer->Images();
    aspects = framebuffer->Aspects();
    shadow_rendering = framebuffer->shadow_rendering;
    BeginRendering(new_pass);''')
change(manager, '''    if (pass == new_pass) [[likely]] {
        num_draws++;''', '''    if (pass == new_pass) [[likely]] {
        if (RgdsFrameScheduler::enabled)
            ++RgdsFrameScheduler::counters.retained_passes;
        num_draws++;''')
change(manager, '''    EndRendering();
    scheduler.Record([info = new_pass]''', '''    EndRendering();
    if (RgdsFrameScheduler::enabled)
        ++RgdsFrameScheduler::counters.opened_passes;
    scheduler.Record([info = new_pass]''')
change(manager, '''    if (num_draws > MinDrawsToFlush && instance.ShouldFlush()) {''', '''    if (!RgdsFrameScheduler::paced_submission &&
        num_draws > MinDrawsToFlush && instance.ShouldFlush()) {''')
change(manager, '''vk::RenderPass RenderManager::GetRenderpass''', '''void RenderManager::EndSubmission() {
    EndRendering();
    if (RgdsFrameScheduler::enabled)
        ++RgdsFrameScheduler::counters.submitted_batches;
    if (RgdsFrameScheduler::paced_submission) {
        submission_budget.Submitted();
        num_draws = 0;
    }
}

vk::RenderPass RenderManager::GetRenderpass''')
rasterizer = vulkan + 'vk_rasterizer.cpp'
change(rasterizer, '''scheduler.RegisterOnSubmit([&renderpass_cache] { renderpass_cache.EndRendering(); });''',
       '''scheduler.RegisterOnSubmit([&renderpass_cache] { renderpass_cache.EndSubmission(); });''')
change(rasterizer, '''    // Begin rendering
    renderpass_cache.BeginRendering(framebuffer, draw_rect);''', '''    if (RgdsFrameScheduler::enabled)
        ++RgdsFrameScheduler::counters.draws;

    // Begin rendering
    renderpass_cache.BeginRendering(framebuffer, draw_rect);''')

renderer = vulkan + 'renderer_vulkan.cpp'
change(renderer, '''    for (u32 i = 0; i < 3; i++) {
        const u32 fb_id = i == 2 ? 1 : 0;''', '''    for (u32 i = 0; i < 3; i++) {
        if (RgdsFrameScheduler::enabled && i == 1 &&
            Settings::values.render_3d.GetValue() == Settings::StereoRenderOption::Off) {
            // Bind a valid descriptor without preparing a right eye unused by the
            // mono compositor. The owned staging texture remains separate.
            screen_infos[1].image_view = screen_infos[0].image_view;
            screen_infos[1].texcoords = screen_infos[0].texcoords;
            continue;
        }
        const u32 fb_id = i == 2 ? 1 : 0;''')

pacing = vulkan + 'rgds_fps_overlay.inl'
change(pacing, '''bool RendererVulkan::ShouldPresentRgdsFrame() {
    using Clock''', '''bool RendererVulkan::ShouldPresentRgdsFrame() {
    if (RgdsFrameScheduler::virtual_pacing)
        return (RgdsFrameScheduler::counters.vblanks & 1) == 0;

    using Clock''')
