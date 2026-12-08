// The host command set (src/host/command_processor.cpp, upstream's
// ProcessCommandFromHost) driving a live modem: any line a host could send,
// in any order, with time passing and the modem's polls between them, so
// commands land in every state they can reach (ARQCALL, PING, SENDID,
// TWOTONETEST, LISTEN, BREAK, ABORT, the settings commands...).
//
// Input: CR-separated lines, as on the command port (at most 64 per run).
// A line's first byte, if it is below 0x20, is not part of the line: it says
// how much time passes after it (that many hundred milliseconds).
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace std::chrono_literals;
    ardop::fuzz::Station station(ardop::protocol::ProtocolMode::arq);
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    std::size_t start = 0;
    for (int lines = 0; start < text.size() && lines < 64; ++lines) {
        auto end = text.find('\r', start);
        if (end == std::string_view::npos) end = text.size();
        auto line = text.substr(start, end - start);
        start = end + 1;
        auto wait = 100ms;
        if (!line.empty() && static_cast<unsigned char>(line.front()) < 0x20) {
            wait = 100ms * static_cast<unsigned char>(line.front());
            line.remove_prefix(1);
        }
        station.processor.process(line);
        // In 100 ms steps, as MainPoll would see it (at most 3.1 s).
        for (auto waited = 0ms; waited < wait; waited += 100ms) station.advance(100ms);
    }
    // Let anything started run on for a while: repeats, timeouts, IDs.
    for (int i = 0; i < 100; ++i) station.advance(200ms);
    return 0;
}
