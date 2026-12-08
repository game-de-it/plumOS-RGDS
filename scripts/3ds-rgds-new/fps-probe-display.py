#!/usr/bin/env python3
"""Arm the diagnostic at a guest VBlank and expose controlled timing trials."""

from pathlib import Path
import shutil
import sys


src = Path(sys.argv[1])
header = 'video_core/rgds_fps_probe.h'
shutil.copyfile(Path(__file__).with_name('fps-probe.h'), src / header)


def change(relative, before, after):
    path = src / relative
    content = path.read_text()
    if content.count(before) != 1:
        raise ValueError(f'{relative}: expected one anchor {before!r}')
    path.write_text(content.replace(before, after, 1))


def include(relative, anchor):
    change(relative, anchor, anchor + f'\n#include "{header}"')


gpu = 'video_core/gpu.cpp'
include(gpu, '#include "video_core/gpu.h"')
change(gpu, '    impl->renderer->SwapBuffers();', '''    const auto frame = RgdsFrameScheduler::counters.vblanks + 1;
    RgdsFpsProbe::BeginGuestVBlank(frame);
    impl->renderer->SwapBuffers();
    RgdsFpsProbe::CompleteGuestVBlank(frame);''')

# Change the ARM11 instruction budget without changing the guest clock events.
# Keep it in the diagnostic build so launchers and saved preferences stay unchanged.
change('citra_rgds.cpp', '    cfg.use_cpu_jit = true;\n', '''    cfg.use_cpu_jit = true;
    if (const char* setting = std::getenv("PLUMOS_RGDS_FPS_PROBE_CPU_CLOCK")) {
        char* end{};
        const unsigned long percentage = std::strtoul(setting, &end, 10);
        if (end != setting && !*end && percentage >= 5 && percentage <= 100) {
            cfg.cpu_clock_percentage = static_cast<int>(percentage);
            std::fprintf(stderr, "RGDS PROBE CPU CLOCK %lu%%\\n", percentage);
        }
    }
''')

# Save-state timers are reconstructed. Apply the diagnostic clock when the
# standalone frontend observes successful completion of a load request.
change('citra_rgds.cpp', '#include "core/core.h"',
       '#include "core/core.h"\n#include "core/core_timing.h"')
change('citra_rgds.cpp', '        if (result == Status::Success) {', '''        if (result == Status::Success) {
            if (!saving && std::getenv("PLUMOS_RGDS_FPS_PROBE_CPU_CLOCK")) {
                const auto clock = Settings::values.cpu_clock_percentage.GetValue();
                system.CoreTiming().UpdateClockSpeed(clock);
                std::fprintf(stderr, "RGDS PROBE CLOCK AFTER LOAD %d%%\\n", clock);
            }''')

renderer = 'video_core/renderer_vulkan/renderer_vulkan.cpp'
include(renderer, '#include "video_core/renderer_vulkan/vk_shader_util.h"')
change(renderer, '''    if (!ShouldPresentRgdsFrame() && !IsScreenshotPending()) {
        // Continue executing guest GPU work''', '''    if (!ShouldPresentRgdsFrame() && !IsScreenshotPending()) {
        if (RgdsFpsProbe::Enabled())
            ++RgdsFpsProbe::counters.host_held;
        // Continue executing guest GPU work''')
change(renderer, '''    const Layout::FramebufferLayout& layout = render_window.GetFramebufferLayout();
    PrepareRendertarget();''', '''    if (RgdsFpsProbe::Enabled())
        ++RgdsFpsProbe::counters.host_present;
    const Layout::FramebufferLayout& layout = render_window.GetFramebufferLayout();
    PrepareRendertarget();''')

overlay = 'video_core/renderer_vulkan/rgds_fps_overlay.inl'
change(overlay, '''bool RendererVulkan::ShouldPresentRgdsFrame() {
''', '''bool RendererVulkan::ShouldPresentRgdsFrame() {
    if (RgdsFpsProbe::CapPresentation())
        return RgdsFpsProbe::PresentAtFive();
''')
