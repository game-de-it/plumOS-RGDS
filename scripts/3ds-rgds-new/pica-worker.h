// Copyright 2026 plumOS-RGDS contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <memory>
#include <semaphore>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

#include <pthread.h>
#include <sched.h>

namespace VideoCore::Rgds {

// The owner gives up access to PICA and the renderer until the job finishes.
// A guest interrupt temporarily hands execution back to the same owner before
// PICA continues, keeping guest events in their original order and timer context.
class PicaWorker {
public:
    PicaWorker() = default;
    PicaWorker(const PicaWorker&) = delete;
    PicaWorker& operator=(const PicaWorker&) = delete;

    ~PicaWorker() {
        if (worker.joinable()) {
            stopping = true;
            request.release();
            worker.join();
        }
        if (stats && configured) {
            Report();
        }
        RestoreOwner();
    }

    static bool Requested() {
        return Mode() != RunMode::Off;
    }

    template <typename Function>
    void Run(Function&& function) {
        if (!configured) {
            Configure();
        }
        if (!active || !pthread_equal(owner, pthread_self())) {
            if (stats) {
                ++direct_jobs;
            }
            function();
            return;
        }

        job = Ref(function);
        const auto begin = stats ? ClockNs(CLOCK_MONOTONIC) : 0;
        if (stats) {
            caller_cpu = sched_getcpu();
        }
        request.release();
        completion.acquire();
        while (owner_call.invoke) {
            const auto callback_begin = stats ? ClockNs(CLOCK_MONOTONIC) : 0;
            try {
                owner_call();
            } catch (...) {
                owner_error = std::current_exception();
            }
            owner_call = {};
            if (stats) {
                ++irq_calls;
                irq_ns += ClockNs(CLOCK_MONOTONIC) - callback_begin;
            }
            request.release();
            completion.acquire();
        }
        if (stats) {
            ++jobs;
            wait_ns += ClockNs(CLOCK_MONOTONIC) - begin;
            if (caller_cpu == worker_cpu) {
                ++same_cpu_jobs;
            }
        }
        if (auto error = std::exchange(worker_error, {})) {
            std::rethrow_exception(error);
        }
    }

    template <typename Function>
    void OnOwner(Function&& function) {
        if (!active || !pthread_equal(worker_handle, pthread_self())) {
            function();
            return;
        }
        owner_call = Ref(function);
        completion.release();
        request.acquire();
        if (auto error = std::exchange(owner_error, {})) {
            std::rethrow_exception(error);
        }
    }

    void OnVBlank() {
        if (++vblank % 15 == 0 && configured && stats) {
            Report();
        }
    }

private:
    enum class RunMode { Off, Pin, Sync };

    using Counter = unsigned long long;

    struct Task {
        void* data{};
        void (*invoke)(void*){};

        void operator()() const {
            invoke(data);
        }
    };

    template <typename Function>
    static Task Ref(Function& function) {
        auto* pointer = const_cast<std::remove_const_t<Function>*>(std::addressof(function));
        return {pointer, [](void* data) { (*static_cast<Function*>(data))(); }};
    }

    static RunMode Mode() {
        static const auto mode = [] {
            const auto* value = std::getenv("RGDS_PICA_WORKER");
            const auto option = value ? std::string_view(value) : std::string_view();
            if (option == "sync" || option == "1") {
                return RunMode::Sync;
            }
            if (option == "pin") {
                return RunMode::Pin;
            }
            return RunMode::Off;
        }();
        return mode;
    }

    static Counter ClockNs(clockid_t clock) {
        timespec sample{};
        if (clock_gettime(clock, &sample) != 0) {
            return 0;
        }
        return static_cast<Counter>(sample.tv_sec) * 1'000'000'000ULL + sample.tv_nsec;
    }

    int SelectWorkerCpu() const {
        if (const auto* value = std::getenv("RGDS_PICA_CPU")) {
            char* end{};
            errno = 0;
            const long requested = std::strtol(value, &end, 10);
            if (errno || end == value || *end || requested < 0 || requested >= CPU_SETSIZE ||
                !CPU_ISSET(static_cast<int>(requested), &original_mask)) {
                return -1;
            }
            return static_cast<int>(requested);
        }
        for (int cpu = CPU_SETSIZE - 1; cpu >= 0; --cpu) {
            if (CPU_ISSET(cpu, &original_mask)) {
                return cpu;
            }
        }
        return -1;
    }

    void Configure() {
        configured = true;
        const auto* enable_stats = std::getenv("RGDS_PICA_WORKER_STATS");
        stats = enable_stats && std::string_view(enable_stats) == "1";
        if (!Requested()) {
            return;
        }

        owner = pthread_self();
        pin_error = pthread_getaffinity_np(owner, sizeof(original_mask), &original_mask);
        if (pin_error != 0 || CPU_COUNT(&original_mask) < 2) {
            if (!pin_error) {
                pin_error = ENODEV;
            }
            return;
        }
        target_cpu = SelectWorkerCpu();
        if (target_cpu < 0) {
            pin_error = EINVAL;
            return;
        }

        auto owner_mask = original_mask;
        CPU_CLR(target_cpu, &owner_mask);
        pin_error = pthread_setaffinity_np(owner, sizeof(owner_mask), &owner_mask);
        if (pin_error) {
            return;
        }
        owner_reserved = true;
        if (Mode() == RunMode::Pin) {
            return;
        }

        try {
            worker = std::thread([this] { WorkerLoop(); });
        } catch (const std::system_error& failure) {
            pin_error = failure.code().value();
            RestoreOwner();
            return;
        }
        completion.acquire();
        if (pin_error == 0) {
            active = true;
        } else {
            RestoreOwner();
        }
    }

    void RestoreOwner() {
        if (owner_reserved && pthread_equal(owner, pthread_self())) {
            pthread_setaffinity_np(owner, sizeof(original_mask), &original_mask);
            owner_reserved = false;
        }
    }

    void WorkerLoop() {
        worker_handle = pthread_self();
        pthread_setname_np(worker_handle, "RGDS-PICA");
        cpu_set_t mask;
        CPU_ZERO(&mask);
        CPU_SET(target_cpu, &mask);
        pin_error = pthread_setaffinity_np(worker_handle, sizeof(mask), &mask);
        worker_cpu = sched_getcpu();
        completion.release();

        for (;;) {
            request.acquire();
            if (stopping) {
                return;
            }
            const auto begin_wall = stats ? ClockNs(CLOCK_MONOTONIC) : 0;
            const auto begin_cpu = stats ? ClockNs(CLOCK_THREAD_CPUTIME_ID) : 0;
            try {
                job();
            } catch (...) {
                worker_error = std::current_exception();
            }
            if (stats) {
                worker_cpu = sched_getcpu();
                cpu_ns += ClockNs(CLOCK_THREAD_CPUTIME_ID) - begin_cpu;
                wall_ns += ClockNs(CLOCK_MONOTONIC) - begin_wall;
            }
            completion.release();
        }
    }

    void Report() const {
        const char* mode = Mode() == RunMode::Sync ? "sync" : Mode() == RunMode::Pin ? "pin" : "off";
        std::fprintf(stderr,
                     "RGDS_PICA_WORKER ts_ns=%llu vblank=%llu jobs=%llu direct_jobs=%llu "
                     "cpu_ns=%llu wall_ns=%llu wait_ns=%llu irq_calls=%llu irq_ns=%llu "
                     "same_cpu_jobs=%llu worker_cpu=%d caller_cpu=%d target_cpu=%d "
                     "pin_error=%d owner_reserved=%d mode=%s\n",
                     ClockNs(CLOCK_MONOTONIC), vblank, jobs, direct_jobs, cpu_ns, wall_ns, wait_ns,
                     irq_calls, irq_ns, same_cpu_jobs, worker_cpu, caller_cpu, target_cpu, pin_error,
                     static_cast<int>(owner_reserved), mode);
    }

    std::thread worker;
    std::binary_semaphore request{0};
    std::binary_semaphore completion{0};
    Task job;
    Task owner_call;
    std::exception_ptr worker_error;
    std::exception_ptr owner_error;
    pthread_t owner{};
    pthread_t worker_handle{};
    cpu_set_t original_mask{};
    bool configured{};
    bool owner_reserved{};
    bool active{};
    bool stats{};
    bool stopping{};
    int pin_error{};
    int target_cpu{-1};
    int worker_cpu{-1};
    int caller_cpu{-1};
    Counter vblank{};
    Counter jobs{};
    Counter direct_jobs{};
    Counter cpu_ns{};
    Counter wall_ns{};
    Counter wait_ns{};
    Counter irq_calls{};
    Counter irq_ns{};
    Counter same_cpu_jobs{};
};

} // namespace VideoCore::Rgds
