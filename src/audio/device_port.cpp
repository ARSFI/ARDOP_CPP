// The sound card on miniaudio.  Device callbacks run on miniaudio's
// threads and touch only the rings and atomics; everything else runs on
// the TNC's thread.

#include "ardop/audio/device_port.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include <miniaudio.h>

#include "ardop/audio/resampler.hpp"
#include "ardop/audio/spsc_ring.hpp"

namespace ardop::audio {

namespace {

std::string_view trim(std::string_view s) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

struct Device {
    std::string name;  // with any "-n" tag
    ma_device_id id;
    bool isDefault = false;
};

constexpr std::uint64_t kNeverPlayed = std::numeric_limits<std::uint64_t>::max() / 2;

}  // namespace

std::string inParen(std::string_view s) {
    const auto open = s.find('(');
    if (open != std::string_view::npos) {
        const auto close = s.rfind(')');
        if (close != std::string_view::npos && close > open + 1) return std::string(trim(s.substr(open + 1, close - open - 1)));
    }
    return std::string(trim(s));
}

bool deviceMatches(std::string_view selection, std::string_view device) {
    return upper(inParen(selection)) == upper(inParen(device));
}

std::vector<std::string> tagDuplicates(std::vector<std::string> names) {
    // For i, each later identical name j becomes name(i) & "-" & count.
    for (std::size_t i = 0; i < names.size(); ++i) {
        int count = 1;
        for (std::size_t j = i + 1; j < names.size(); ++j)
            if (names[j] == names[i]) names[j] = names[i] + "-" + std::to_string(++count);
    }
    return names;
}

struct DevicePort::Impl {
    Options options;
    std::string captureSelection, playbackSelection;

    ma_context context{};
    bool contextReady = false;

    // Open devices (TNC thread owns these; callbacks see only the rings).
    std::optional<ma_device> capture, playback;
    std::string captureName, playbackName;
    int captureRate = 0, playbackRate = 0;
    std::unique_ptr<Resampler> down, up;  // device -> 12 kHz, 12 kHz -> device
    std::unique_ptr<SpscRing<float>> captureRing, playbackRing;

    // Shared with the callbacks.
    std::atomic<bool> stopping{false};
    std::atomic<bool> failed{false};
    std::atomic<bool> flushPlayback{false};
    std::atomic<std::uint64_t> silenceRun{kNeverPlayed};  // frames of silence since the last real sample
    std::uint64_t tailFrames = 0;                          // how much silence means "played out"

    // TNC thread only.
    std::vector<float> scratch;          // ring -> resampler
    std::vector<float> converted;        // resampler output
    std::vector<std::int16_t> captured;  // 12 kHz, not yet read
    std::size_t capturedRead = 0;
    std::vector<float> backlog;          // device-rate playback the ring has not taken yet
    std::size_t backlogSent = 0;
    std::string contextError;  // why ensureContext failed

    explicit Impl(Options o) : options(std::move(o)) {}
    ~Impl() {
        close();
        if (contextReady) ma_context_uninit(&context);
    }

    // A backend by name, ignoring case, spaces and punctuation ("alsa",
    // "coreaudio" for miniaudio's "ALSA", "Core Audio").
    static bool backendFromName(std::string_view name, ma_backend& backend) {
        const auto key = [](std::string_view text) {
            std::string k;
            for (const char c : text)
                if (std::isalnum(static_cast<unsigned char>(c)))
                    k.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            return k;
        };
        const auto wanted = key(name);
        for (int b = 0; b <= static_cast<int>(ma_backend_null); ++b) {
            if (key(ma_get_backend_name(static_cast<ma_backend>(b))) == wanted) {
                backend = static_cast<ma_backend>(b);
                return true;
            }
        }
        return false;
    }

    bool ensureContext(std::string& error) {
        if (contextReady) return true;
        ma_backend only[] = {ma_backend_null};
        if (!options.nullBackend && !options.backend.empty()) {
            if (!backendFromName(options.backend, only[0]) || !ma_is_backend_enabled(only[0])) {
                error = "unknown or unavailable audio backend '" + options.backend + "'";
                contextError = error;
                return false;
            }
        }
        const bool one = options.nullBackend || !options.backend.empty();
        const ma_result r = one ? ma_context_init(only, 1, nullptr, &context) : ma_context_init(nullptr, 0, nullptr, &context);
        if (r != MA_SUCCESS) {
            error = std::string("no audio backend: ") + ma_result_description(r);
            contextError = error;
            return false;
        }
        contextReady = true;
        return true;
    }

    std::vector<Device> enumerate(bool captureSide) {
        std::vector<Device> out;
        std::string error;
        if (!ensureContext(error)) return out;
        ma_device_info* playbackInfos = nullptr;
        ma_device_info* captureInfos = nullptr;
        ma_uint32 playbackCount = 0, captureCount = 0;
        if (ma_context_get_devices(&context, &playbackInfos, &playbackCount, &captureInfos, &captureCount) !=
            MA_SUCCESS)
            return out;
        const auto* infos = captureSide ? captureInfos : playbackInfos;
        const auto count = captureSide ? captureCount : playbackCount;
        std::vector<std::string> names;
        for (ma_uint32 i = 0; i < count; ++i) {
            out.push_back({std::string(trim(infos[i].name)), infos[i].id, infos[i].isDefault != 0});
            names.push_back(out.back().name);
        }
        names = tagDuplicates(std::move(names));
        for (std::size_t i = 0; i < out.size(); ++i) out[i].name = names[i];
        return out;
    }

    static std::string joined(const std::vector<Device>& devices) {
        std::string s;
        for (const auto& d : devices) s += (s.empty() ? "" : ",") + d.name;
        return s;
    }

    // ------------------------------------------------------------ callbacks

    static void onCapture(ma_device* device, void* /*output*/, const void* input, ma_uint32 frames) {
        auto& self = *static_cast<Impl*>(device->pUserData);
        if (input == nullptr) return;
        // Full ring: the TNC thread has stalled; the newest audio is dropped.
        (void)self.captureRing->push(std::span(static_cast<const float*>(input), frames));
    }

    static void onPlayback(ma_device* device, void* output, const void* /*input*/, ma_uint32 frames) {
        auto& self = *static_cast<Impl*>(device->pUserData);
        auto* out = static_cast<float*>(output);
        if (self.flushPlayback.exchange(false, std::memory_order_acq_rel)) self.playbackRing->clear();
        const auto n = self.playbackRing->pop(std::span(out, frames));
        std::fill(out + n, out + frames, 0.0f);
        if (n > 0)
            self.silenceRun.store(frames - n, std::memory_order_release);
        else
            self.silenceRun.fetch_add(frames, std::memory_order_acq_rel);
    }

    static void onNotification(const ma_device_notification* notification) {
        auto& self = *static_cast<Impl*>(notification->pDevice->pUserData);
        if (notification->type == ma_device_notification_type_stopped && !self.stopping.load())
            self.failed.store(true);
    }

    // ------------------------------------------------------------ control

    bool open(std::string& error) {
        close();
        if (!ensureContext(error)) return false;
        const auto pick = [](const std::vector<Device>& list, const std::string& selection) -> const Device* {
            if (trim(selection).empty()) {
                for (const auto& d : list)
                    if (d.isDefault) return &d;
                return list.empty() ? nullptr : &list.front();
            }
            for (const auto& d : list)
                if (deviceMatches(selection, d.name)) return &d;
            return nullptr;
        };
        const auto playbacks = enumerate(false);
        const auto captures = enumerate(true);
        const Device* play = pick(playbacks, playbackSelection);
        if (play == nullptr) {
            error = "Playback Device setup, Device " + playbackSelection + " not found in enumerated Playback Devices";
            return false;
        }
        const Device* cap = pick(captures, captureSelection);
        if (cap == nullptr) {
            error = "Start Codec:Could not find capture device " + upper(captureSelection);
            return false;
        }

        stopping = false;
        failed = false;
        flushPlayback = false;
        silenceRun = kNeverPlayed;

        ma_device_config pc = ma_device_config_init(ma_device_type_playback);
        pc.playback.pDeviceID = &play->id;
        pc.playback.format = ma_format_f32;
        pc.playback.channels = 1;
        pc.sampleRate = 0;  // the device's own rate
        pc.periodSizeInMilliseconds = static_cast<ma_uint32>(options.periodMs);
        pc.dataCallback = onPlayback;
        pc.notificationCallback = onNotification;
        pc.pUserData = this;
        playback.emplace();
        if (const auto r = ma_device_init(&context, &pc, &*playback); r != MA_SUCCESS) {
            playback.reset();
            error = "Playback device " + play->name + ": " + ma_result_description(r);
            return false;
        }
        ma_device_config cc = ma_device_config_init(ma_device_type_capture);
        cc.capture.pDeviceID = &cap->id;
        cc.capture.format = ma_format_f32;
        cc.capture.channels = 1;
        cc.sampleRate = 0;
        cc.periodSizeInMilliseconds = static_cast<ma_uint32>(options.periodMs);
        cc.dataCallback = onCapture;
        cc.notificationCallback = onNotification;
        cc.pUserData = this;
        capture.emplace();
        if (const auto r = ma_device_init(&context, &cc, &*capture); r != MA_SUCCESS) {
            capture.reset();
            close();
            error = "Capture device " + cap->name + ": " + ma_result_description(r);
            return false;
        }
        playbackName = play->name;
        captureName = cap->name;
        playbackRate = static_cast<int>(playback->sampleRate);
        captureRate = static_cast<int>(capture->sampleRate);
        down = std::make_unique<Resampler>(captureRate, kModemSampleRate);
        up = std::make_unique<Resampler>(kModemSampleRate, playbackRate);
        captureRing = std::make_unique<SpscRing<float>>(static_cast<std::size_t>(captureRate) * 2);   // 2 s
        playbackRing = std::make_unique<SpscRing<float>>(static_cast<std::size_t>(playbackRate) / 2);  // 0.5 s
        scratch.resize(captureRing->capacity());
        // Two periods of silence after the last sample: it has left the device.
        tailFrames = static_cast<std::uint64_t>(playbackRate) * static_cast<std::uint64_t>(options.periodMs) * 2 / 1000;
        if (ma_device_start(&*playback) != MA_SUCCESS || ma_device_start(&*capture) != MA_SUCCESS) {
            close();
            error = "cannot start the sound devices";
            return false;
        }
        return true;
    }

    void close() {
        stopping = true;
        if (capture) ma_device_uninit(&*capture);
        if (playback) ma_device_uninit(&*playback);
        capture.reset();
        playback.reset();
        captureName.clear();
        playbackName.clear();
        captureRate = playbackRate = 0;
        captured.clear();
        capturedRead = 0;
        backlog.clear();
        backlogSent = 0;
        silenceRun = kNeverPlayed;
    }

    void feedPlayback() {
        if (!playbackRing || backlogSent >= backlog.size()) return;
        backlogSent += playbackRing->push(std::span<const float>(backlog).subspan(backlogSent));
        if (backlogSent == backlog.size()) {
            backlog.clear();
            backlogSent = 0;
        }
    }
};

DevicePort::DevicePort() : DevicePort(Options{}) {}
DevicePort::DevicePort(Options options) : impl_(std::make_unique<Impl>(options)) {}
DevicePort::~DevicePort() = default;

bool DevicePort::start(std::string& error) { return impl_->open(error); }
void DevicePort::stop() { impl_->close(); }

void DevicePort::selectDevices(std::string_view capture, std::string_view playback) {
    impl_->captureSelection = std::string(capture);
    impl_->playbackSelection = std::string(playback);
}

bool DevicePort::failed() const { return impl_->failed.load(); }

std::size_t DevicePort::readCapture(std::span<std::int16_t> out) {
    auto& d = *impl_;
    if (!d.capture) return 0;
    d.feedPlayback();
    if (d.capturedRead >= d.captured.size()) {
        d.captured.clear();
        d.capturedRead = 0;
        const auto n = d.captureRing->pop(d.scratch);
        if (n > 0) {
            d.converted.clear();
            d.down->process(std::span<const float>(d.scratch).first(n), d.converted);
            d.captured.reserve(d.converted.size());
            for (const float v : d.converted) d.captured.push_back(toInt16(static_cast<double>(v)));
        }
    }
    const auto n = std::min(out.size(), d.captured.size() - d.capturedRead);
    std::copy_n(d.captured.begin() + static_cast<std::ptrdiff_t>(d.capturedRead), n, out.begin());
    d.capturedRead += n;
    return n;
}

std::size_t DevicePort::writePlayback(std::span<const std::int16_t> samples) {
    auto& d = *impl_;
    if (!d.playback) return 0;
    // Each call is a whole transmission: convert it with the resampler's
    // tail flushed (zeros for its delay) and start the next one afresh.
    std::vector<float> in(samples.size());
    std::ranges::transform(samples, in.begin(), toFloat);
    in.resize(in.size() + static_cast<std::size_t>(std::ceil(d.up->delay() * kModemSampleRate / d.playbackRate)) + 1,
              0.0f);
    d.converted.clear();
    d.up->process(in, d.converted);
    d.up->reset();
    d.backlog.insert(d.backlog.end(), d.converted.begin(), d.converted.end());
    d.silenceRun = 0;  // pending until the device has played it out
    d.feedPlayback();
    return samples.size();
}

std::size_t DevicePort::playbackPending() const {
    auto& d = *impl_;
    if (!d.playback) return 0;
    d.feedPlayback();
    const std::size_t deviceFrames = (d.backlog.size() - d.backlogSent) + d.playbackRing->size();
    if (deviceFrames > 0)
        return (deviceFrames * kModemSampleRate + static_cast<std::size_t>(d.playbackRate) - 1) /
               static_cast<std::size_t>(d.playbackRate);
    return d.silenceRun.load(std::memory_order_acquire) < d.tailFrames ? 1 : 0;
}

void DevicePort::discardPlayback() {
    auto& d = *impl_;
    d.backlog.clear();
    d.backlogSent = 0;
    d.flushPlayback = true;  // the callback (the ring's consumer) empties the ring
    d.silenceRun = kNeverPlayed;
}

std::string DevicePort::captureDevices() const { return Impl::joined(impl_->enumerate(true)); }
std::string DevicePort::playbackDevices() const { return Impl::joined(impl_->enumerate(false)); }

std::vector<std::string> DevicePort::captureNames() const {
    std::vector<std::string> out;
    for (const auto& d : impl_->enumerate(true)) out.push_back(d.name);
    return out;
}
std::vector<std::string> DevicePort::playbackNames() const {
    std::vector<std::string> out;
    for (const auto& d : impl_->enumerate(false)) out.push_back(d.name);
    return out;
}

std::string DevicePort::openCaptureName() const { return impl_->captureName; }
std::string DevicePort::openPlaybackName() const { return impl_->playbackName; }
int DevicePort::captureRate() const { return impl_->captureRate; }
int DevicePort::playbackRate() const { return impl_->playbackRate; }

std::string DevicePort::backendError() const { return impl_->contextError; }

std::string DevicePort::backendName() const {
    if (!impl_->contextReady) return {};
    return ma_get_backend_name(impl_->context.backend);
}

}  // namespace ardop::audio
