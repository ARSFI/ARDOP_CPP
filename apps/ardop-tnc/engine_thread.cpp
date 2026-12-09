#include "engine_thread.hpp"

#include <chrono>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace ardop::tnc {

namespace mon = protocol::monitor;

// ---- EventQueue ---------------------------------------------------------------

void EventQueue::push(const mon::Event& event) {
    bool wasEmpty = false;
    {
        const std::lock_guard lock(mutex_);
        wasEmpty = events_.empty() && log_.empty();
        const bool spectrum = std::holds_alternative<mon::Spectrum>(event);
        if (spectrum && spectrumLines_ >= limits_.spectrumLines) {
            // Drop the oldest line: only the latest are worth drawing.
            for (auto it = events_.begin(); it != events_.end(); ++it) {
                if (std::holds_alternative<mon::Spectrum>(*it)) {
                    events_.erase(it);
                    --spectrumLines_;
                    ++dropped_;
                    break;
                }
            }
        }
        while (!events_.empty() && events_.size() >= limits_.events) {
            if (std::holds_alternative<mon::Spectrum>(events_.front())) --spectrumLines_;
            events_.pop_front();
            ++dropped_;
        }
        events_.push_back(event);
        if (spectrum) ++spectrumLines_;
    }
    pushed(wasEmpty);
}

void EventQueue::pushLog(std::string line) {
    bool wasEmpty = false;
    {
        const std::lock_guard lock(mutex_);
        wasEmpty = events_.empty() && log_.empty();
        while (!log_.empty() && log_.size() >= limits_.logLines) log_.pop_front();
        log_.push_back(std::move(line));
    }
    pushed(wasEmpty);
}

EventQueue::Batch EventQueue::take() {
    const std::lock_guard lock(mutex_);
    Batch batch;
    batch.events.assign(std::make_move_iterator(events_.begin()), std::make_move_iterator(events_.end()));
    batch.log.assign(std::make_move_iterator(log_.begin()), std::make_move_iterator(log_.end()));
    batch.dropped = dropped_;
    events_.clear();
    log_.clear();
    spectrumLines_ = 0;
    dropped_ = 0;
    return batch;
}

void EventQueue::setNotify(std::function<void()> notify) {
    const std::lock_guard lock(mutex_);
    notify_ = std::move(notify);
}

void EventQueue::pushed(bool wasEmpty) {
    if (!wasEmpty) return;
    std::function<void()> notify;
    {
        const std::lock_guard lock(mutex_);
        notify = notify_;
    }
    if (notify) notify();
}

// ---- EngineThread -------------------------------------------------------------

EngineThread::EngineThread(EngineOptions options, std::unique_ptr<audio::AudioPort> audio, EventQueue& queue,
                           LogSink log)
    : audio_(std::move(audio)),
      queue_(queue),
      log_(std::move(log)),
      engine_(std::move(options), *audio_, {}, [this](std::string_view line) {
          if (log_) log_(line);
          queue_.pushLog(std::string(line));
      }) {
    engine_.modem().setMonitorSink([this](const mon::Event& event) { queue_.push(event); });
}

EngineThread::~EngineThread() { stop(); }

bool EngineThread::start(std::string& error) {
    if (thread_.joinable()) return true;
    if (!engine_.start(error)) return false;
    thread_ = std::thread([this] { run(); });
    return true;
}

void EngineThread::post(std::function<void(Engine&)> action) {
    const std::lock_guard lock(actionsMutex_);
    if (finished_.load()) return;  // under the lock: run() ends under it too
    actions_.push_back(std::move(action));
}

void EngineThread::stop() {
    stopRequested_ = true;
    if (thread_.joinable()) thread_.join();
}

void EngineThread::run() {
    using namespace std::chrono_literals;
    // Nothing the modem or an action throws may leave this thread: that
    // would be std::terminate, with the radio perhaps still keyed.  The
    // TNC's state is not to be trusted after one, so the loop ends and
    // shutdown() releases PTT, as for CLOSE.
    const auto fault = [this](std::string_view what) {
        const std::string line = "Internal error, closing: " + std::string(what);
        if (log_) log_(line);
        queue_.pushLog(line);
    };
    try {
        while (!stopRequested_.load() && engine_.running()) {
            std::vector<std::function<void(Engine&)>> actions;
            {
                const std::lock_guard lock(actionsMutex_);
                actions.swap(actions_);
            }
            for (auto& action : actions) action(engine_);
            engine_.service(10ms);
        }
    } catch (const std::exception& e) {
        fault(e.what());
    } catch (...) {
        fault("unknown exception");
    }
    try {
        engine_.shutdown();
    } catch (...) {
        fault("shutdown failed");
    }
    // Actions posted since the last pass are dropped, not left waiting: a
    // call() for one returns at once instead of after its timeout.
    std::vector<std::function<void(Engine&)>> dropped;
    {
        const std::lock_guard lock(actionsMutex_);
        finished_ = true;
        dropped.swap(actions_);
    }
    dropped.clear();
    queue_.pushLog("Closed");  // also wakes the GUI to see finished()
}

}  // namespace ardop::tnc
