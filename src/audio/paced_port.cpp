#include "ardop/audio/paced_port.hpp"

#include <algorithm>

namespace ardop::audio {

PacedAudioPort::PacedAudioPort(Clock clock)
    : clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })) {}

void PacedAudioPort::connect(PacedAudioPort& a, PacedAudioPort& b) {
    a.peer_ = &b;
    b.peer_ = &a;
}

bool PacedAudioPort::start(std::string& /*error*/) {
    running_ = true;
    start_ = clock_();
    emitted_ = 0;
    playback_.clear();
    heard_.clear();
    return true;
}

void PacedAudioPort::stop() {
    running_ = false;
    playback_.clear();
    heard_.clear();
}

void PacedAudioPort::discardPlayback() { playback_.clear(); }

std::uint64_t PacedAudioPort::samplesDue() const {
    if (!running_) return 0;
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(clock_() - start_).count();
    if (elapsed <= 0) return 0;
    return static_cast<std::uint64_t>(elapsed) * kModemSampleRate / 1'000'000;
}

void PacedAudioPort::advance() const {
    const auto due = samplesDue();
    // Each sample period, this port puts one sample on the air: what it is
    // playing, or silence.  The peer (if running) hears it.
    const bool peerHears = peer_ != nullptr && peer_->running_;
    for (; emitted_ < due; ++emitted_) {
        std::int16_t s = 0;
        if (!playback_.empty()) {
            s = playback_.front();
            playback_.pop_front();
        }
        if (peerHears) peer_->heard_.push_back(s);
        else if (peer_ == nullptr) heard_.push_back(0);  // null audio: capture is silence
    }
}

std::size_t PacedAudioPort::readCapture(std::span<std::int16_t> out) {
    advance();
    if (peer_ != nullptr) peer_->advance();
    const auto n = std::min(out.size(), heard_.size());
    std::copy_n(heard_.begin(), n, out.begin());
    heard_.erase(heard_.begin(), heard_.begin() + static_cast<std::ptrdiff_t>(n));
    return n;
}

std::size_t PacedAudioPort::writePlayback(std::span<const std::int16_t> samples) {
    if (!running_) return 0;
    advance();
    playback_.insert(playback_.end(), samples.begin(), samples.end());
    return samples.size();
}

std::size_t PacedAudioPort::playbackPending() const {
    advance();
    return playback_.size();
}

}  // namespace ardop::audio
