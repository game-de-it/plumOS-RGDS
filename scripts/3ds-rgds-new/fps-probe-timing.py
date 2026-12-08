#!/usr/bin/env python3
"""Optional wall-time scopes for the RGDS frame-rate probe.

Enable with PLUMOS_RGDS_FPS_PROBE_TIMING=1. Each `RGDS FPS TIMING` row carries
cumulative counters sampled after 15 more guest VBlanks. Times are nanoseconds.
Read the clock and stage columns as differences between two rows. Stage times
are exclusive and belong to the emulation thread. Vulkan waits indicate queue
backpressure, including late submissions and driver execution. Actual hardware
frame flips, GPU execution and worker CPU time need separate observations.
With the --cpu overlay, PLUMOS_RGDS_CPU_TIMING=1 adds attribution counters.
With the native cache timing overlay, PLUMOS_RGDS_CPU_NATIVE_TIMING=1 splits
guest runtime from cache lookup/validation and native relink/install overhead.
"""

import argparse
from pathlib import Path


HEADER = "common/rgds_fps_probe_timing.h"
SOURCE_FILES = (
    "core/core.cpp",
    "video_core/gpu.cpp",
    "video_core/renderer_base.cpp",
    "video_core/renderer_vulkan/vk_scheduler.cpp",
    "video_core/renderer_vulkan/vk_present_window.cpp",
)

TIMING_HEADER = r'''#pragma once

#include <array>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string_view>

namespace RgdsFpsTiming {

inline const bool enabled = [] {
    const char* value = std::getenv("PLUMOS_RGDS_FPS_PROBE_TIMING");
    return value && std::string_view(value) == "1";
}();
inline const bool cpu_enabled = [] {
    const char* value = std::getenv("PLUMOS_RGDS_CPU_TIMING");
    return enabled && value && std::string_view(value) == "1";
}();
inline const bool native_enabled = [] {
    const char* value = std::getenv("PLUMOS_RGDS_CPU_NATIVE_TIMING");
    return cpu_enabled && value && std::string_view(value) == "1";
}();

using Counter = unsigned long long;

enum Stage {
    Other, Guest, Pica, Transfer, Swap, VulkanWait, VulkanWorker, PresentFrame, Limiter,
    Translate, Emit, GuestSvc, Timer, Scheduler, NativeLookup, NativeRelink, Count
};

enum class Detail { Frame, Cpu, Native };

inline Counter ReadClock(clockid_t clock) {
    timespec value{};
    if (clock_gettime(clock, &value) != 0) {
        return 0;
    }
    return static_cast<Counter>(value.tv_sec) * 1'000'000'000 +
           static_cast<Counter>(value.tv_nsec);
}

struct Counters {
    void Advance(Counter now) {
        if (last) {
            stage_ns[active] += now - last;
        }
        last = now;
    }

    std::array<Counter, Stage::Count> stage_ns{};
    std::array<Counter, Stage::Count> calls{};
    std::array<Counter, 2> screen_updates{};
    Counter last{};
    Counter vblanks{};
    Stage active{Stage::Other};
};

inline thread_local Counters counters;

class Scope {
public:
    explicit Scope(Stage stage, Detail detail = Detail::Frame)
        : active{ShouldTrack(detail)} {
        if (active) {
            previous = counters.active;
            counters.Advance(ReadClock(CLOCK_MONOTONIC));
            counters.active = stage;
            if (detail != Detail::Frame) {
                ++counters.calls[stage];
            }
        }
    }

    ~Scope() {
        if (active) {
            counters.Advance(ReadClock(CLOCK_MONOTONIC));
            counters.active = previous;
        }
    }

    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    static bool ShouldTrack(Detail detail) {
        switch (detail) {
        case Detail::Frame: return enabled;
        case Detail::Cpu: return cpu_enabled;
        case Detail::Native: return native_enabled;
        }
        return false;
    }

    bool active;
    Stage previous{Stage::Other};
};

inline void OnScreenUpdate(unsigned screen_id) {
    if (enabled && screen_id < counters.screen_updates.size()) {
        ++counters.screen_updates[screen_id];
    }
}

inline void OnVBlank(long long guest_ticks) {
    if (!enabled || ++counters.vblanks % 15 != 0) {
        return;
    }
    const auto wall = ReadClock(CLOCK_MONOTONIC);
    const auto cpu = ReadClock(CLOCK_THREAD_CPUTIME_ID);
    counters.Advance(wall);
    const auto& times = counters.stage_ns;
    const auto guest_other = times[Stage::Guest] + times[Stage::NativeLookup] +
                             times[Stage::NativeRelink];
    std::fprintf(stderr,
                 "RGDS FPS TIMING wall_ns=%llu thread_cpu_ns=%llu guest_ticks=%lld vblanks=%llu "
                 "upper_updates=%llu lower_updates=%llu other_ns=%llu guest_ns=%llu "
                 "pica_ns=%llu transfer_ns=%llu swap_ns=%llu vk_wait_ns=%llu vk_worker_ns=%llu "
                 "present_frame_ns=%llu limiter_ns=%llu\n",
                 wall, cpu, guest_ticks, counters.vblanks, counters.screen_updates[0],
                 counters.screen_updates[1],
                 times[Stage::Other] + times[Stage::Timer] + times[Stage::Scheduler],
                 guest_other + times[Stage::Translate] + times[Stage::Emit] + times[Stage::GuestSvc],
                 times[Stage::Pica], times[Stage::Transfer], times[Stage::Swap],
                 times[Stage::VulkanWait], times[Stage::VulkanWorker], times[Stage::PresentFrame],
                 times[Stage::Limiter]);
    if (cpu_enabled) {
        const auto& calls = counters.calls;
        std::fprintf(stderr,
                     "RGDS CPU TIMING wall_ns=%llu vblanks=%llu guest_other_ns=%llu "
                     "jit_translate_ns=%llu jit_emit_ns=%llu jit_blocks=%llu "
                     "svc_ns=%llu svc_calls=%llu timer_ns=%llu timer_calls=%llu "
                     "scheduler_ns=%llu scheduler_calls=%llu\n",
                     wall, counters.vblanks, guest_other, times[Stage::Translate],
                     times[Stage::Emit], calls[Stage::Translate], times[Stage::GuestSvc],
                     calls[Stage::GuestSvc], times[Stage::Timer], calls[Stage::Timer],
                     times[Stage::Scheduler], calls[Stage::Scheduler]);
    }
    if (native_enabled) {
        const auto& calls = counters.calls;
        // Guest is the exclusive execution scope after the cache, JIT and SVC
        // sub-scopes have been removed. It also contains normal CPU runtime
        // work such as in-memory dispatch and guest memory callbacks.
        std::fprintf(stderr,
                     "RGDS CPU NATIVE TIMING wall_ns=%llu vblanks=%llu lookup_ns=%llu "
                     "lookup_calls=%llu relink_ns=%llu relink_calls=%llu guest_run_ns=%llu\n",
                     wall, counters.vblanks, times[Stage::NativeLookup],
                     calls[Stage::NativeLookup], times[Stage::NativeRelink],
                     calls[Stage::NativeRelink], times[Stage::Guest]);
    }
}

} // namespace RgdsFpsTiming
'''


def apply(source: Path, cpu: bool = False) -> None:
    changes: dict[Path, str] = {}

    def replace(filename: str, before: str, after: str, count: int = 1) -> None:
        path = source / filename
        content = changes[path] if path in changes else path.read_text()
        if content.count(before) != count:
            raise ValueError(f"{filename}: expected {count} occurrence(s) of {before!r}")
        changes[path] = content.replace(before, after, count)

    core, gpu, renderer, scheduler, present = SOURCE_FILES
    for filename, anchor in (
        (core, '#include "core/core.h"'),
        (gpu, '#include "video_core/gpu.h"'),
        (renderer, '#include "video_core/renderer_base.h"'),
        (scheduler, '#include "video_core/renderer_vulkan/vk_scheduler.h"'),
        (present, '#include "video_core/renderer_vulkan/vk_present_window.h"'),
    ):
        replace(filename, anchor, f'{anchor}\n#include "{HEADER}"')

    def track(filename: str, anchor: str, stage: str) -> None:
        replace(filename, anchor,
                f'{anchor}\n    const RgdsFpsTiming::Scope probe{{RgdsFpsTiming::{stage}}};')

    track(core, 'static void ExecuteCore(ARM_Interface& core, Kernel::Thread* thread, bool tight_loop) {',
          'Guest')
    track(gpu, '    MICROPROFILE_SCOPE(GPU_CmdlistProcessing);', 'Pica')
    track(gpu, '    MICROPROFILE_SCOPE(GPU_DisplayTransfer);', 'Transfer')
    track(scheduler, '    MICROPROFILE_SCOPE(Vulkan_WaitForWorker);', 'VulkanWorker')
    track(scheduler, 'void Scheduler::Wait(u64 tick) {', 'VulkanWait')
    track(present, '    MICROPROFILE_SCOPE(Vulkan_WaitPresent);', 'PresentFrame')
    track(present, '    // Wait for the present queue to be empty', 'PresentFrame')

    replace(gpu, '    framebuffer.active_fb = info.shown_fb & 0xFF;',
            '''    framebuffer.active_fb = info.shown_fb & 0xFF;
    RgdsFpsTiming::OnScreenUpdate(screen_id);''')
    replace(gpu, '    impl->renderer->SwapBuffers();', '''    {
        const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Swap};
        impl->renderer->SwapBuffers();
    }
    if (RgdsFpsTiming::enabled) {
        RgdsFpsTiming::OnVBlank(impl->timing.GetGlobalTicks());
    }''')
    replace(renderer, '    system.frame_limiter.DoFrameLimiting(system.CoreTiming().GetGlobalTimeUs());',
            '''    {
        const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Limiter};
        system.frame_limiter.DoFrameLimiting(system.CoreTiming().GetGlobalTimeUs());
    }''')

    if cpu:
        arm = "core/arm/dynarmic/arm_dynarmic.cpp"
        jit = "../externals/dynarmic/src/dynarmic/backend/arm64/address_space.cpp"
        from_jit = "../../../../../../src/" + HEADER
        replace(arm, '#include "common/microprofile.h"',
                f'#include "common/microprofile.h"\n#include "{HEADER}"')
        replace(jit, '#include <cstdio>', f'#include <cstdio>\n\n#include "{from_jit}"')
        replace(arm, '    void CallSVC(std::uint32_t swi) override {',
                '''    void CallSVC(std::uint32_t swi) override {
        const RgdsFpsTiming::Scope probe{RgdsFpsTiming::GuestSvc, RgdsFpsTiming::Detail::Cpu};''')
        replace(jit, '    IR::Block ir_block = GenerateIR(descriptor);\n'
                     '    const EmittedBlockInfo block_info = Emit(std::move(ir_block));',
                '''    IR::Block ir_block = [&] {
        const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Translate, RgdsFpsTiming::Detail::Cpu};
        return GenerateIR(descriptor);
    }();
    const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Emit, RgdsFpsTiming::Detail::Cpu};
    const EmittedBlockInfo block_info = Emit(std::move(ir_block));''')
        replace(core, '''            cpu_core->GetTimer().Advance();
            cpu_core->PrepareReschedule();
            kernel->GetThreadManager(cpu_core->GetID()).Reschedule();''',
                '''            {
                const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Timer, RgdsFpsTiming::Detail::Cpu};
                cpu_core->GetTimer().Advance();
            }
            {
                const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Scheduler, RgdsFpsTiming::Detail::Cpu};
                cpu_core->PrepareReschedule();
                kernel->GetThreadManager(cpu_core->GetID()).Reschedule();
            }''', count=2)
        replace(core, '    curr_core_reschedule_pending = false;\n'
                      '    kernel->GetThreadManager(running_core->GetID()).Reschedule();',
                '''    const RgdsFpsTiming::Scope probe{RgdsFpsTiming::Scheduler, RgdsFpsTiming::Detail::Cpu};
    curr_core_reschedule_pending = false;
    kernel->GetThreadManager(running_core->GetID()).Reschedule();''')

    for path, content in changes.items():
        path.write_text(content)
    (source / HEADER).write_text(TIMING_HEADER)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("--cpu", action="store_true")
    args = cli.parse_args()
    apply(args.source, cpu=args.cpu)
