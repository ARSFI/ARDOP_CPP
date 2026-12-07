// The outbound data queue of ARDOPprotocol.vb (ARDOP_Win 1.0.2.9):
// bytDataToSend, bytARQDataBeingSent and bytPurgedOBQueue, with
// AddDataToDataToSend, GetDataFromQueue, RestoreDataToQueue,
// ClearDataToSend and RestoreBuffer.  Every change is reported to the host
// as "BUFFER n" through the callback, with the count upstream reports.
//
// Upstream also stops tmrPollOBQueue on each change; that timer is never
// started anywhere, so it is not ported (docs/PORTING.md).
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace ardop::protocol {

class OutboundQueue {
public:
    using Bytes = std::vector<std::uint8_t>;
    /// Called with n for each "BUFFER n" upstream sends.
    using Report = std::function<void(int)>;

    explicit OutboundQueue(Report report = {}) : report_(std::move(report)) {}

    /// AddDataToDataToSend: append; reports queued + being sent.  Empty
    /// data does nothing.
    void add(std::span<const std::uint8_t> data);

    /// GetDataFromQueue: up to `length` bytes from the front, which also
    /// become the data being sent.  Length 0 returns nothing, empties the
    /// being-sent buffer and reports nothing; otherwise reports queued +
    /// being sent.  The caller counts the bytes into Connection.bytesSent.
    Bytes take(int length);

    /// RestoreDataToQueue: put data back at the front (after a failed send
    /// or a mode change) and empty the being-sent buffer; reports queued.
    /// Empty data does nothing.
    void restore(std::span<const std::uint8_t> data);

    /// ClearDataToSend (host PURGEBUFFER, aborts): keep what is being sent
    /// and what is queued for restorePurged(), empty both, report 0.
    void clear();

    /// RestoreBuffer: add() the data clear() last purged, if any.
    void restorePurged();

    /// intDataToSend: bytes waiting (not counting the frame being sent).
    [[nodiscard]] int queued() const noexcept { return static_cast<int>(queue_.size()); }
    /// bytARQDataBeingSent.
    [[nodiscard]] const Bytes& beingSent() const noexcept { return beingSent_; }
    [[nodiscard]] const Bytes& purged() const noexcept { return purged_; }

private:
    void report(int n) const {
        if (report_) report_(n);
    }

    Report report_;
    Bytes queue_;      // bytDataToSend
    Bytes beingSent_;  // bytARQDataBeingSent
    Bytes purged_;     // bytPurgedOBQueue
};

}  // namespace ardop::protocol
