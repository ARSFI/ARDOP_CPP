// The host link's stream parsers (src/host/host_link.cpp): CommandFramer and
// DataFramer fed what a host could write, split into reads of any size, with
// the handler sometimes resetting the framer from inside its own callback,
// as TcpHostServer does when a reply cannot be written and it drops the host
// (review 2026-12-07 I3: that reset once left DataFramer::feed reading past
// its cleared buffer).
//
// Input: a control byte, then the stream.  Control bit 0: which framer;
// bits 1-7: the read size (1..127 bytes).  Each delivered line or block
// takes one more byte from the stream's tail as "reset now?".
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string_view>
#include <vector>

#include "ardop/host/host_link.hpp"
#include "fuzz_input.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    ardop::fuzz::Input in(data, size);
    const auto control = in.byte();
    const bool commandPort = (control & 1) != 0;
    const std::size_t readSize = std::max<std::size_t>(1, control >> 1);
    const auto stream = in.remaining();
    // Reset decisions come from the end of the stream, so they vary with
    // the input without changing how the start of it is framed.
    std::size_t decision = stream.size();
    auto resetNow = [&] { return decision > 0 && (stream[--decision] & 0x0F) == 0; };

    std::size_t delivered = 0;
    if (commandPort) {
        ardop::host::CommandFramer* self = nullptr;
        ardop::host::CommandFramer framer([&](std::string_view line) {
            ++delivered;
            for (const char c : line)
                if (c == '\r' || c == '\0') std::abort();  // a line never carries its CR or a NUL
            if (resetNow()) self->reset();
        });
        self = &framer;
        for (std::size_t at = 0; at < stream.size(); at += readSize)
            framer.feed(stream.subspan(at, std::min(readSize, stream.size() - at)));
        if (framer.pending() > stream.size()) std::abort();
    } else {
        ardop::host::DataFramer* self = nullptr;
        ardop::host::DataFramer framer([&](std::span<const std::uint8_t> block) {
            ++delivered;
            if (block.size() > 0xFFFF) std::abort();  // the count is 16 bits
            volatile std::uint8_t sink = 0;
            for (const auto b : block) sink = static_cast<std::uint8_t>(sink ^ b);  // every byte readable
            if (resetNow()) self->reset();
        });
        self = &framer;
        for (std::size_t at = 0; at < stream.size(); at += readSize)
            framer.feed(stream.subspan(at, std::min(readSize, stream.size() - at)));
        if (framer.pending() > stream.size()) std::abort();
    }
    (void)delivered;
    return 0;
}
