#!/usr/bin/env python3
"""Overlap snapshot-only PICA prefix decode with the owner's right-eye check."""

import argparse
from pathlib import Path


BACKEND = Path("src/video_core")
FILES = (BACKEND / "gpu.cpp", BACKEND / "pica/pica_core.h", BACKEND / "pica/pica_core.cpp")
GENERATED = BACKEND / "rgds_pica_prep.h"


def edit(path: Path, replacements) -> None:
    source = path.read_text()
    for before, after in replacements:
        if source.count(before) != 1:
            raise ValueError(f"{path}: expected one PICA preparation anchor {before!r}")
        source = source.replace(before, after, 1)
    path.write_text(source)


def install(root: Path) -> None:
    gpu, pica_header, pica = [root / file for file in FILES]
    worker = root / BACKEND / "rgds_pica_worker.h"
    (root / GENERATED).write_bytes(Path(__file__).with_name("pica-worker-prep.h").read_bytes())

    edit(worker, (
        ('#include <cerrno>', '#include <algorithm>\n#include <cerrno>'),
        ('enum class RunMode { Off, Pin, Sync };', 'enum class RunMode { Off, Pin, Sync, Prep };'),
        ('            if (option == "pin") {', '''            if (option == "prep") {
                return RunMode::Prep;
            }
            if (option == "pin") {'''),
        ('''    template <typename Function>
    void Run(Function&& function) {''', '''    static bool PrepareRequested() {
        return Mode() == RunMode::Prep;
    }

    template <typename Function>
    void Run(Function&& function) {
        RunDuring(function, nullptr);
    }

    template <typename Function, typename During>
    void RunDuring(Function&& function, During&& during) {'''),
        ('''            function();
            return;
        }

        job''', '''            if constexpr (!std::is_null_pointer_v<During>) {
                during();
            }
            function();
            return;
        }

        job'''),
        ('''        request.release();
        completion.acquire();
        while (owner_call.invoke)''', '''        request.release();
        auto begin_wait = begin;
        Counter owner_begin{};
        std::exception_ptr during_error;
        if constexpr (!std::is_null_pointer_v<During>) {
            owner_begin = stats ? ClockNs(CLOCK_MONOTONIC) : 0;
            try {
                during();
            } catch (...) {
                during_error = std::current_exception();
            }
            begin_wait = stats ? ClockNs(CLOCK_MONOTONIC) : 0;
        }
        completion.acquire();
        while (owner_call.invoke)'''),
        ('''            wait_ns += ClockNs(CLOCK_MONOTONIC) - begin;''', '''            wait_ns += ClockNs(CLOCK_MONOTONIC) - begin_wait;
            if constexpr (!std::is_null_pointer_v<During>) {
                const auto overlap_begin = std::max(owner_begin, worker_begin);
                const auto overlap_end = std::min(begin_wait, worker_end);
                if (overlap_begin < overlap_end) {
                    overlap_ns += overlap_end - overlap_begin;
                }
                owner_work_ns += begin_wait - owner_begin;
            }'''),
        ('''        if (auto error = std::exchange(worker_error, {})) {
            std::rethrow_exception(error);
        }
    }

    template <typename Function>
    void OnOwner''', '''        auto error = std::exchange(worker_error, {});
        if (during_error) {
            std::rethrow_exception(during_error);
        }
        if (error) {
            std::rethrow_exception(error);
        }
    }

    void RecordPrepared(std::size_t commands) {
        if (stats) {
            prepared_lists += commands > 0;
            prepared_commands += commands;
        }
    }

    template <typename Function>
    void OnOwner'''),
        ('''                wall_ns += ClockNs(CLOCK_MONOTONIC) - begin_wall;''', '''                worker_begin = begin_wall;
                worker_end = ClockNs(CLOCK_MONOTONIC);
                wall_ns += worker_end - worker_begin;'''),
        ('''        const char* mode = Mode() == RunMode::Sync ? "sync" : Mode() == RunMode::Pin ? "pin" : "off";''',
         '''        const char* mode = "off";
        switch (Mode()) {
        case RunMode::Sync: mode = "sync"; break;
        case RunMode::Pin: mode = "pin"; break;
        case RunMode::Prep: mode = "prep"; break;
        default: break;
        }'''),
        ('''                     "pin_error=%d owner_reserved=%d mode=%s\\n",''',
         '''                     "pin_error=%d owner_reserved=%d mode=%s overlap_ns=%llu "
                     "owner_work_ns=%llu prepared_lists=%llu prepared_commands=%llu\\n",'''),
        ('''                     static_cast<int>(owner_reserved), mode);''',
         '''                     static_cast<int>(owner_reserved), mode, overlap_ns, owner_work_ns,
                     prepared_lists, prepared_commands);'''),
        ('''    Counter same_cpu_jobs{};''', '''    Counter same_cpu_jobs{};
    Counter worker_begin{};
    Counter worker_end{};
    Counter owner_work_ns{};
    Counter overlap_ns{};
    Counter prepared_lists{};
    Counter prepared_commands{};'''),
    ))
    edit(pica_header, (
        ('    void ProcessCmdList(PAddr list, u32 size, bool ignore_list);',
         '''    static void DecodeRgdsPrefix(Rgds::PreparedPrefix& prefix);
    void ProcessCmdList(PAddr list, u32 size, bool ignore_list, Rgds::PreparedPrefix* prefix = nullptr);'''),
        ('#include "video_core/pica/dirty_regs.h"',
         '#include "video_core/pica/dirty_regs.h"\n#include "video_core/rgds_pica_prep.h"'),
    ))
    edit(pica, (
        ('/**\n * This is the main loop for processing GPU command lists.',
         '''void PicaCore::DecodeRgdsPrefix(Rgds::PreparedPrefix& prefix) {
    prefix.Decode([](u32 reg) {
        return reg < RegsInternal::NUM_REGS && !reg_impl_flags_lut[reg].NeedsSpecialHandling();
    }, ExpandBitsToBytes);
}

/**
 * This is the main loop for processing GPU command lists.'''),
        ('void PicaCore::ProcessCmdList(PAddr list, u32 size, bool ignore_list) [[hot]] {',
         '''void PicaCore::ProcessCmdList(PAddr list, u32 size, bool ignore_list,
                             Rgds::PreparedPrefix* prefix) [[hot]] {'''),
        ('''    bool stop_requested = false;
    bool skip_fast_path = false;''',
         '''    if (prefix && !debug_context && prefix->Matches(head, cmd_list.length)) {
        delay_generator.AddCommands(static_cast<u32>(prefix->count));
        for (std::size_t i = 0; i < prefix->count; ++i) {
            const auto& write = prefix->writes[i];
            auto& reg = regs.internal.reg_array[write.reg];
            reg = (reg & ~write.mask) | write.value;
            dirty_regs.Set(write.reg);
        }
        cmd_list.current_index = static_cast<u32>(prefix->count * 2);
        prefix->applied = prefix->count;
    }

    bool stop_requested = false;
    bool skip_fast_path = false;'''),
    ))
    edit(gpu, (
        ('''    const bool ignore_list = !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size);''',
         '''#if defined(__linux__) && defined(ENABLE_VULKAN)
    const bool worker_allowed = !impl->debug_context &&
        Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::Vulkan;
    if (worker_allowed && Rgds::PicaWorker::PrepareRequested() && size >= 8) {
        Pica::Rgds::PreparedPrefix prefix;
        prefix.Copy(head, size);
        bool ignored{};
        impl->pica_worker.RunDuring([&] { Pica::PicaCore::DecodeRgdsPrefix(prefix); }, [&] {
            ignored = !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size);
        });
        impl->pica.ProcessCmdList(addr, size, ignored, &prefix);
        impl->pica_worker.RecordPrepared(prefix.applied);
        config.trigger[index] = 0;
        return;
    }
#endif
    const bool ignore_list = !right_eye_disabler->ShouldAllowCmdQueueTrigger(addr, size);'''),
        ('''    if (!ignore_list && !impl->debug_context &&
        Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::Vulkan) {''',
         '''    if (!ignore_list && worker_allowed && !Rgds::PicaWorker::PrepareRequested()) {'''),
    ))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    paths = parser.add_mutually_exclusive_group()
    paths.add_argument("--files", action="store_true")
    paths.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        print(GENERATED)
    elif args.source is None:
        parser.error("pass an Azahar source directory")
    else:
        install(args.source)
