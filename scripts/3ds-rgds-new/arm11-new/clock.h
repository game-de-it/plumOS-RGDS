#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <queue>
#include <vector>

namespace RgdsArm11 {

class Clock {
public:
    using Tick = std::uint64_t;
    using CoreId = std::size_t;

    struct Slice {
        Tick elapsed;
        bool waiting_for_interrupt{};
    };

    // A core can only batch work that has no externally visible effects before
    // the end of the batch. Bus operations and synchronizing instructions can
    // run individually. Times are guest ticks throughout.
    using Execute = std::function<Slice(Tick budget)>;
    using Handler = std::function<void(Clock&)>;

    CoreId AddCore(Execute execute);
    void Wake(CoreId core);
    void Schedule(Tick when, Handler handler);
    void RunUntil(Tick end);
    Tick Now() const { return now_; }

private:
    struct Core {
        Execute execute;
        Tick next;
        bool asleep{};
    };

    struct Event {
        Tick when;
        std::uint64_t order;
        Handler handler;
        bool operator<(const Event& other) const;
    };

    Tick now_{};
    std::uint64_t order_{};
    bool running_{};
    std::vector<Core> cores_;
    std::priority_queue<Event> events_;
};

} // namespace RgdsArm11
