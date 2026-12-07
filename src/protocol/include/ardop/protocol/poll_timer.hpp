// Upstream's protocol timers (System.Timers.Timer) and blocking waits,
// driven from the modem's poll tick and its injected clock instead of
// thread-pool threads.
#pragma once

#include <chrono>
#include <functional>
#include <vector>

#include "ardop/protocol/protocol_state.hpp"

namespace ardop::protocol {

/// System.Timers.Timer as ARDOPprotocol uses it.  start() on a running timer
/// changes nothing (setting Enabled to its current value is a no-op), which
/// is why upstream writes Stop() : Start() to restart one.  AutoReset is on;
/// every upstream handler stops its timer first.
class PollTimer {
public:
    explicit PollTimer(std::chrono::milliseconds interval) : interval_(interval) {}

    void start(TimePoint now) {
        if (enabled_) return;
        enabled_ = true;
        due_ = now + interval_;
    }
    void stop() noexcept { enabled_ = false; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    [[nodiscard]] std::chrono::milliseconds interval() const noexcept { return interval_; }

    /// True when the interval has elapsed (the Elapsed event); the timer
    /// rearms for the next interval, as AutoReset does.
    bool elapsed(TimePoint now) {
        if (!enabled_ || now < due_) return false;
        due_ += interval_;
        return true;
    }

private:
    std::chrono::milliseconds interval_;
    TimePoint due_{};
    bool enabled_ = false;
};

/// The rest of a handler that upstream runs after Thread.Sleep or a polled
/// wait: it runs on the first poll at or after `deadline`, or earlier once
/// `ready` (if given) returns true.  Runs in the order added.
class Continuations {
public:
    void after(TimePoint deadline, std::function<void()> run) { add(deadline, {}, std::move(run)); }
    void when(std::function<bool()> ready, TimePoint deadline, std::function<void()> run) {
        add(deadline, std::move(ready), std::move(run));
    }

    /// Runs (and removes) every continuation that is due.  A continuation may
    /// add more; they wait for the next poll.
    void run(TimePoint now) {
        auto due = std::move(pending_);
        pending_.clear();
        for (auto& c : due) {
            if (now >= c.deadline || (c.ready && c.ready()))
                c.run();
            else
                pending_.push_back(std::move(c));
        }
    }
    void clear() noexcept { pending_.clear(); }
    [[nodiscard]] bool empty() const noexcept { return pending_.empty(); }

private:
    struct Pending {
        TimePoint deadline;
        std::function<bool()> ready;
        std::function<void()> run;
    };
    void add(TimePoint deadline, std::function<bool()> ready, std::function<void()> run) {
        pending_.push_back({deadline, std::move(ready), std::move(run)});
    }

    std::vector<Pending> pending_;
};

}  // namespace ardop::protocol
