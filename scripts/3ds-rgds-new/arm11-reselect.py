#!/usr/bin/env python3
"""Use the saved context directly when the scheduler reselects a running thread."""

import argparse
from pathlib import Path


THREAD = Path("src/core/hle/kernel/thread.cpp")
INTERFACE = Path("src/core/arm/arm_interface.h")
DYNARMIC_HEADER = Path("src/core/arm/dynarmic/arm_dynarmic.h")
DYNARMIC_IMPL = Path("src/core/arm/dynarmic/arm_dynarmic.cpp")
FILES = (THREAD, INTERFACE, DYNARMIC_HEADER, DYNARMIC_IMPL)


def apply(source):
    changes = {path: (source / path).read_text() for path in FILES}

    def replace(path, anchor, new_text):
        if changes[path].count(anchor) != 1:
            raise ValueError(f"{path}: expected one ARM11 reselection anchor {anchor!r}")
        changes[path] = changes[path].replace(anchor, new_text)

    replace(THREAD, "#include <climits>", """#include <cinttypes>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>""")
    replace(THREAD, "namespace Kernel {", r"""namespace Kernel {

namespace {
bool Enabled(const char* name) {
    const char* value = std::getenv(name);
    return value && value[0] == '1' && value[1] == '\0';
}

const bool reselect_enabled = Enabled("PLUMOS_RGDS_ARM11_RESELECT");

struct ReselectStats {
    const bool enabled = Enabled("PLUMOS_RGDS_ARM11_RESELECT_STATS");
    std::uint64_t selections{};
    std::uint64_t same_running{};
    std::uint64_t accelerated{};

    ~ReselectStats() {
        if (enabled) {
            std::fprintf(stderr, "RGDS ARM11 RESELECT %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
                         selections, same_running, accelerated);
        }
    }
};

ReselectStats reselect_stats;
} // namespace""")
    replace(THREAD, """    cpu->ClearExclusiveState();

    // Save context for previous thread""", """    cpu->ClearExclusiveState();

    const bool same_running = new_thread && new_thread == previous_thread &&
                              previous_thread->status == ThreadStatus::Running;
    if (reselect_stats.enabled) {
        ++reselect_stats.selections;
        reselect_stats.same_running += same_running;
    }
    if (reselect_enabled && same_running) {
        // A Running thread has no ready-queue entry. The usual path inserts and
        // removes that same entry before returning to the unchanged thread.
        DEBUG_ASSERT(ready_queue.contains(previous_thread) == UINT_MAX);
        previous_thread->last_running_ticks = cpu->GetTimer().GetTicks();
        cpu->SaveContext(previous_thread->context);
        timing.UnscheduleEvent(ThreadWakeupEventType, previous_thread->thread_id);
        cpu->RestoreCurrentContext(previous_thread->context);
        cpu->SetCP15Register(CP15_THREAD_URO, previous_thread->GetTLSAddress());
        if (reselect_stats.enabled) {
            ++reselect_stats.accelerated;
        }
        return;
    }

    // Save context for previous thread""")
    replace(INTERFACE, "    virtual void LoadContext(const ThreadContext& ctx) = 0;", """    virtual void LoadContext(const ThreadContext& ctx) = 0;

    /// Restore a snapshot just saved from this CPU, without intervening CPU work.
    virtual void RestoreCurrentContext(const ThreadContext& ctx) {
        LoadContext(ctx);
    }""")
    replace(DYNARMIC_HEADER, "    void LoadContext(const ThreadContext& ctx) override;",
            """    void LoadContext(const ThreadContext& ctx) override;
    void RestoreCurrentContext(const ThreadContext& ctx) override;""")
    replace(DYNARMIC_IMPL, "void ARM_Dynarmic::PrepareReschedule() {", """void ARM_Dynarmic::RestoreCurrentContext(const ThreadContext& ctx) {
    // The register arrays already hold the saved values. Keep the setters
    // that normalize Dynarmic's packed flags and mode bits.
    jit->SetCpsr(ctx.cpsr);
    jit->SetFpscr(ctx.fpscr);
    fpexc = ctx.fpexc;
}

void ARM_Dynarmic::PrepareReschedule() {""")

    for path, data in changes.items():
        (source / path).write_text(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    options = parser.add_mutually_exclusive_group()
    options.add_argument("--files", action="store_true")
    options.add_argument("--created", action="store_true")
    args = parser.parse_args()
    if args.files:
        print(*FILES, sep="\n")
    elif args.created:
        return
    elif args.source is None:
        parser.error("an Azahar source directory is required")
    else:
        apply(args.source)


if __name__ == "__main__":
    main()
