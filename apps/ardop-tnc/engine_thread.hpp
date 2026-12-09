// The TNC engine on a worker thread, for a GUI.
//
// ARDOP_Win runs its modem and its window on one thread (tmrPoll).  Here
// the Engine keeps its single-threaded loop on a worker, and two queues
// cross to the GUI thread:
// - EventQueue carries the monitor feed (what tmrPoll shows) and log lines
//   to the GUI, which drains it on its own timer or when notified;
// - EngineThread::post carries GUI actions (Send ID, TUNE, settings) to the
//   worker, which runs them between turns of the loop.
// Nothing else is shared: the GUI never touches the Engine directly.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "ardop/audio/audio_port.hpp"
#include "ardop/protocol/monitor.hpp"
#include "engine.hpp"

namespace ardop::tnc {

/// The monitor feed and log lines from the worker to the GUI.  Bounded: when
/// the GUI falls behind, the oldest waterfall lines go first (a GUI only
/// shows the latest), then the oldest events of any kind.
class EventQueue {
public:
    struct Limits {
        std::size_t events = 4096;       // all events waiting
        std::size_t spectrumLines = 32;  // of which waterfall/spectrum lines
        std::size_t logLines = 2000;
    };
    struct Batch {
        std::vector<protocol::monitor::Event> events;  // in the order posted
        std::vector<std::string> log;
        std::size_t dropped = 0;  // events dropped since the last take
    };

    explicit EventQueue(Limits limits) : limits_(limits) {}
    EventQueue() : EventQueue(Limits{}) {}

    void push(const protocol::monitor::Event& event);
    void pushLog(std::string line);
    /// Everything waiting, oldest first.
    [[nodiscard]] Batch take();
    /// Called (on the pushing thread, outside the lock) when the queue goes
    /// from empty to not empty: a GUI posts itself a wake-up here.
    void setNotify(std::function<void()> notify);

private:
    void pushed(bool wasEmpty);

    mutable std::mutex mutex_;
    Limits limits_;
    std::deque<protocol::monitor::Event> events_;
    std::size_t spectrumLines_ = 0;
    std::deque<std::string> log_;
    std::size_t dropped_ = 0;
    std::function<void()> notify_;
};

class EngineThread {
public:
    /// Owns the audio port and the Engine; monitor events and log lines go
    /// to `queue`, log lines also to `log` (e.g. a file) on the worker.
    EngineThread(EngineOptions options, std::unique_ptr<audio::AudioPort> audio, EventQueue& queue,
                 LogSink log = {});
    /// Stops and joins.
    ~EngineThread();
    EngineThread(const EngineThread&) = delete;
    EngineThread& operator=(const EngineThread&) = delete;

    /// Opens the host ports (Engine::start) and starts the worker.
    bool start(std::string& error);
    /// Runs `action` on the worker before its next turn.  Ignored once the
    /// loop has ended.  An action that throws ends the loop (the log says
    /// "Internal error, closing: ..."), as an exception from the modem does.
    void post(std::function<void(Engine&)> action);
    /// Runs `f` on the worker and waits for its result (a GUI reading the
    /// live settings).  nullopt if the loop has ended or ends before `f`
    /// runs, if `f` throws, or if `timeout` passes.
    template <class F>
    auto call(F f, std::chrono::milliseconds timeout = std::chrono::seconds(2))
        -> std::optional<std::invoke_result_t<F&, Engine&>> {
        using R = std::invoke_result_t<F&, Engine&>;
        auto promise = std::make_shared<std::promise<R>>();
        auto future = promise->get_future();
        // The action holds the only reference to the promise: when it is
        // dropped unrun, the future is told (broken_promise) at once.
        post([promise = std::move(promise), f = std::move(f)](Engine& e) mutable { promise->set_value(f(e)); });
        if (future.wait_for(timeout) != std::future_status::ready) return std::nullopt;
        try {
            return future.get();
        } catch (const std::future_error&) {  // dropped: the loop ended
            return std::nullopt;
        }
    }
    /// Ends the loop (Engine::shutdown runs on the worker) and joins.
    void stop();
    /// The loop has ended: stop(), or CLOSE / the host leaving.  The queue
    /// is notified when it ends.
    [[nodiscard]] bool finished() const noexcept { return finished_.load(); }

private:
    void run();

    std::unique_ptr<audio::AudioPort> audio_;
    EventQueue& queue_;
    LogSink log_;
    Engine engine_;
    std::mutex actionsMutex_;
    std::vector<std::function<void(Engine&)>> actions_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> finished_{false};
    std::thread thread_;
};

}  // namespace ardop::tnc
