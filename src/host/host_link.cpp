// Port of HostInterfaceNoIPWorks's TCP framing (ARDOP_Win 1.0.2.9).

#include "ardop/host/host_link.hpp"

#include <algorithm>
#include <cctype>

namespace ardop::host {

namespace {

std::string trimUpper(std::string_view s) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

std::vector<std::uint8_t> commandBytes(std::string_view text) {
    const auto line = trimUpper(text);
    std::vector<std::uint8_t> out(line.begin(), line.end());
    out.push_back(0x0D);
    return out;
}

std::vector<std::uint8_t> dataBytes(std::string_view tag, std::span<const std::uint8_t> data) {
    const std::size_t count = tag.size() + data.size();
    std::vector<std::uint8_t> out(2 + count);
    out[0] = static_cast<std::uint8_t>((count >> 8) & 0xFF);
    out[1] = static_cast<std::uint8_t>(count & 0xFF);
    const auto afterTag = std::copy(tag.begin(), tag.end(), out.begin() + 2);
    std::copy(data.begin(), data.end(), afterTag);
    return out;
}

void CommandFramer::feed(std::span<const std::uint8_t> bytes) {
    const auto resets = resets_;
    for (const auto b : bytes) {
        if (b == 0x0D) {
            // Copy first: the handler may feed or reset this framer.
            const std::string line = std::move(buffer_);
            buffer_.clear();
            line_(line);
            if (resets_ != resets) return;  // the host was dropped: so is the rest
        } else if (b != 0) {  // GetString skips NULs
            buffer_.push_back(static_cast<char>(b));
        }
    }
}

void DataFramer::feed(std::span<const std::uint8_t> bytes) {
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
    const auto resets = resets_;
    std::size_t start = 0;
    // Do While bytHostIBDataBuffer.Length > 2
    while (buffer_.size() - start > 2) {
        const std::size_t count = (std::size_t{buffer_[start]} << 8) | buffer_[start + 1];
        if (count > buffer_.size() - start - 2) break;  // not a full block yet
        const std::vector<std::uint8_t> block(buffer_.begin() + static_cast<std::ptrdiff_t>(start + 2),
                                              buffer_.begin() + static_cast<std::ptrdiff_t>(start + 2 + count));
        start += 2 + count;
        block_(block);
        // The handler reset the framer (TcpHostServer drops the host when a
        // reply cannot be written): buffer_ is empty and the rest of the
        // read went with the host (review 2026-12-07 I3).
        if (resets_ != resets) return;
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(start));
}

void HostLink::command(std::string_view text) {
    // SendCommandToHost: nothing goes out (and strLastCommandToHost keeps
    // its value) without a command connection.
    const auto bytes = commandBytes(text);
    if (!transport_.writeCommand(bytes)) return;
    lastCommand_.assign(bytes.begin(), bytes.end() - 1);
    if (trace_) trace_("TO Host: " + lastCommand_);
}

void HostLink::data(std::string_view tag, std::span<const std::uint8_t> bytes) {
    (void)transport_.writeData(dataBytes(tag, bytes));
}

}  // namespace ardop::host
