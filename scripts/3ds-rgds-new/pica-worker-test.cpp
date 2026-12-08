// Copyright 2026 plumOS-RGDS contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pica-worker.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {

void Check(bool condition) {
    if (!condition) {
        std::abort();
    }
}

void Run() {
    const auto owner = std::this_thread::get_id();
    cpu_set_t original_mask;
    Check(pthread_getaffinity_np(pthread_self(), sizeof(original_mask), &original_mask) == 0);
    const bool offload = std::string_view(std::getenv("RGDS_PICA_WORKER")) == "sync";
    std::uint64_t sum = 0;

    {
        VideoCore::Rgds::PicaWorker worker;
        for (std::uint64_t index = 0; index < 150; ++index) {
            std::vector<int> order;
            const auto caller_cpu = sched_getcpu();
            worker.Run([&] {
                if (offload && index != 0) {
                    Check(owner != std::this_thread::get_id());
                    Check(sched_getcpu() != caller_cpu);
                }
                order.push_back(0);
                worker.OnOwner([&] {
                    Check(owner == std::this_thread::get_id());
                    order.push_back(1);
                });
                order.push_back(2);
                worker.OnOwner([&] {
                    Check(owner == std::this_thread::get_id());
                    order.push_back(3);
                    sum += index;
                });
            });
            Check((order == std::vector{0, 1, 2, 3}));
            worker.OnVBlank();
        }
        bool caught = false;
        try {
            worker.Run([&] {
                worker.OnOwner([] { throw std::runtime_error("test callback failure"); });
            });
        } catch (const std::runtime_error&) {
            caught = true;
        }
        Check(caught);
        worker.Run([&] { ++sum; });
    }

    cpu_set_t after;
    Check(pthread_getaffinity_np(pthread_self(), sizeof(after), &after) == 0);
    Check(CPU_EQUAL(&original_mask, &after));
    std::printf("ordered checksum %llu\n", static_cast<unsigned long long>(sum));
}

} // namespace

int main() {
    Run();
}
