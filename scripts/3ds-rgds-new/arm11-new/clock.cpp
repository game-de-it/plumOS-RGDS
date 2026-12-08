#include "clock.h"

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace RgdsArm11 {

bool Clock::Event::operator<(const Event& other) const {
    return std::tie(when, order) > std::tie(other.when, other.order);
}

Clock::CoreId Clock::AddCore(Execute execute) {
    if (running_ || !execute) {
        throw std::invalid_argument("a core requires an executor and an idle clock");
    }
    cores_.push_back({std::move(execute), now_, false});
    return cores_.size() - 1;
}

void Clock::Wake(CoreId id) {
    auto& core = cores_.at(id);
    core.asleep = false;
    core.next = std::max(core.next, now_);
}

void Clock::Schedule(Tick when, Handler handler) {
    if (when < now_ || !handler) {
        throw std::invalid_argument("invalid guest event");
    }
    events_.push({when, order_++, std::move(handler)});
}

void Clock::RunUntil(Tick end) {
    if (running_ || end < now_) {
        throw std::invalid_argument("guest clock cannot run recursively or backwards");
    }
    running_ = true;
    struct Reset {
        bool& running;
        ~Reset() { running = false; }
    } reset{running_};

    while (now_ < end) {
        const auto event_time = events_.empty() ? end : std::min(end, events_.top().when);
        auto first = event_time;
        auto second = event_time;
        auto selected = cores_.size();
        for (std::size_t i = 0; i < cores_.size(); ++i) {
            const auto& core = cores_[i];
            if (core.asleep) {
                continue;
            }
            if (core.next < first) {
                second = first;
                first = core.next;
                selected = i;
            } else {
                second = std::min(second, core.next);
            }
        }

        now_ = first;
        if (first == end) {
            break;
        }
        if (selected == cores_.size()) {
            auto handler = events_.top().handler;
            events_.pop();
            handler(*this);
            continue;
        }

        auto& core = cores_[selected];
        const auto budget = std::max<Tick>(1, second - first);
        const auto result = core.execute(budget);
        if (result.elapsed == 0 || result.elapsed > budget) {
            throw std::logic_error("guest core exceeded its execution budget");
        }
        core.next = first + result.elapsed;
        core.asleep = result.waiting_for_interrupt;
    }
}

} // namespace RgdsArm11
