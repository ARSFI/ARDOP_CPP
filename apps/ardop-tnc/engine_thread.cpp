#include "engine_thread.hpp"

#include <chrono>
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
    if (finished_.load()) return;
    const std::lock_guard lock(actionsMutex_);
    actions_.push_back(std::move(action));
}

void EngineThread::stop() {
    stopRequested_ = true;
    if (thread_.joinable()) thread_.join();
}

void EngineThread::run() {
    using namespace std::chrono_literals;
    while (!stopRequested_.load() && engine_.running()) {
        std::vector<std::function<void(Engine&)>> actions;
        {
            const std::lock_guard lock(actionsMutex_);
            actions.swap(actions_);
        }
        for (auto& action : actions) action(engine_);
        engine_.service(10ms);
    }
    engine_.shutdown();
    finished_ = true;
    queue_.pushLog("Closed");  // also wakes the GUI to see finished()
}

}  // namespace ardop::tnc
