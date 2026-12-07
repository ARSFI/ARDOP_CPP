// The host link: HostInterfaceNoIPWorks's framing (split and joined
// writes, as TCP delivers them) and the TCP server end to end, with a
// Modem and CommandProcessor behind it and a scripted host in front.

#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <vector>

#include "ardop/host/command_processor.hpp"
#include "ardop/host/host_link.hpp"
#include "ardop/host/tcp_server.hpp"
#include "ardop/protocol/modem.hpp"
#include "support/tcp_client.hpp"

using namespace ardop::host;
using namespace ardop::protocol;
using namespace std::chrono_literals;
using ardop::test::pollUntil;
using ardop::test::TcpClient;

namespace {

std::vector<std::uint8_t> bytes(std::string_view s) { return {s.begin(), s.end()}; }
std::string text(const std::vector<std::uint8_t>& b) { return {b.begin(), b.end()}; }

struct FakeTransport final : LinkTransport {
    bool cmd = true, dat = true;
    std::vector<std::uint8_t> commandOut, dataOut;
    bool commandConnected() const override { return cmd; }
    bool dataConnected() const override { return dat; }
    bool writeCommand(std::span<const std::uint8_t> b) override {
        if (!cmd) return false;
        commandOut.insert(commandOut.end(), b.begin(), b.end());
        return true;
    }
    bool writeData(std::span<const std::uint8_t> b) override {
        if (!dat) return false;
        dataOut.insert(dataOut.end(), b.begin(), b.end());
        return true;
    }
};

}  // namespace

TEST_CASE("Host link: command lines end in CR, whatever the reads") {
    std::vector<std::string> lines;
    CommandFramer f([&](std::string_view l) { lines.emplace_back(l); });
    const auto all = bytes("MYCALL K1ABC\rstate\r\nLISTEN TRUE\r");
    SUBCASE("one read") { f.feed(all); }
    SUBCASE("byte by byte") {
        for (const auto b : all) f.feed(std::span(&b, 1));
    }
    SUBCASE("split mid line") {
        f.feed(std::span(all).first(5));
        CHECK(lines.empty());
        f.feed(std::span(all).subspan(5));
    }
    // The LF after a CR starts the next line; ToUpper.Trim removes it.
    CHECK(lines == std::vector<std::string>{"MYCALL K1ABC", "state", "\nLISTEN TRUE"});
    CHECK(f.pending() == 0);
}

TEST_CASE("Host link: NULs are dropped, an unterminated line waits") {
    std::vector<std::string> lines;
    CommandFramer f([&](std::string_view l) { lines.emplace_back(l); });
    const std::uint8_t in[] = {'A', 0, 'B', 'O', 'R', 'T', 0x0D, 'S', 'T'};
    f.feed(in);
    CHECK(lines == std::vector<std::string>{"ABORT"});
    CHECK(f.pending() == 2);
}

TEST_CASE("Host link: data blocks are counted, big-endian") {
    std::vector<std::string> blocks;
    DataFramer f([&](std::span<const std::uint8_t> b) { blocks.emplace_back(b.begin(), b.end()); });
    std::vector<std::uint8_t> all = {0, 5, 'H', 'E', 'L', 'L', 'O', 0, 3, 'A', 'B', 'C'};
    std::vector<std::uint8_t> big(2 + 300, 'x');
    big[0] = 1;
    big[1] = 44;  // 300
    all.insert(all.end(), big.begin(), big.end());
    SUBCASE("one read") { f.feed(all); }
    SUBCASE("byte by byte") {
        for (const auto b : all) f.feed(std::span(&b, 1));
    }
    REQUIRE(blocks.size() == 3);
    CHECK(blocks[0] == "HELLO");
    CHECK(blocks[1] == "ABC");
    CHECK(blocks[2] == std::string(300, 'x'));
    CHECK(f.pending() == 0);
}

TEST_CASE("Host link: an empty block waits for a following byte, as upstream's Length > 2") {
    int count = 0;
    std::size_t last = 99;
    DataFramer f([&](std::span<const std::uint8_t> b) { ++count, last = b.size(); });
    const std::uint8_t empty[] = {0, 0};
    f.feed(empty);
    CHECK(count == 0);
    const std::uint8_t next[] = {0, 1, 'Z'};
    f.feed(next);
    CHECK(count == 2);
    CHECK(last == 1);
}

// Review 2026-12-07 I3: TcpHostServer drops the host (and resets both
// framers) from inside a callback when a reply cannot be written.  The
// framer must stop there: the rest of that read came from the dropped host.
TEST_CASE("Host link: a framer reset from its own callback stops there") {
    SUBCASE("data") {
        std::vector<std::string> blocks;
        DataFramer* self = nullptr;
        DataFramer f([&](std::span<const std::uint8_t> b) {
            blocks.emplace_back(b.begin(), b.end());
            if (blocks.size() == 1) self->reset();  // what dropHost() does
        });
        self = &f;
        const std::vector<std::uint8_t> in = {0, 4, 'A', 'A', 'A', 'A', 0, 4, 'B', 'B', 'B', 'B', 0, 1};
        f.feed(in);
        CHECK(blocks == std::vector<std::string>{"AAAA"});
        CHECK(f.pending() == 0);
        const std::vector<std::uint8_t> next = {0, 2, 'O', 'K'};  // the next host
        f.feed(next);
        CHECK(blocks == std::vector<std::string>{"AAAA", "OK"});
    }
    SUBCASE("commands") {
        std::vector<std::string> lines;
        CommandFramer* self = nullptr;
        CommandFramer f([&](std::string_view l) {
            lines.emplace_back(l);
            if (lines.size() == 1) self->reset();
        });
        self = &f;
        f.feed(bytes("DATATOSEND 0\rLISTEN TRUE\rPART"));
        CHECK(lines == std::vector<std::string>{"DATATOSEND 0"});
        CHECK(f.pending() == 0);
        f.feed(bytes("STATE\r"));
        CHECK(lines == std::vector<std::string>{"DATATOSEND 0", "STATE"});
    }
}

TEST_CASE("Host link: what goes to the host") {
    CHECK(text(commandBytes("  newstate disc ")) == "NEWSTATE DISC\r");
    const std::uint8_t data[] = {1, 2, 3};
    CHECK(dataBytes("ARQ", data) == std::vector<std::uint8_t>{0, 6, 'A', 'R', 'Q', 1, 2, 3});
    const std::vector<std::uint8_t> long_(70000, 7);
    const auto framed = dataBytes("FEC", long_);
    CHECK(framed[0] == ((70003 >> 8) & 0xFF));  // the count wraps, as upstream's two CByte
    CHECK(framed[1] == (70003 & 0xFF));
    CHECK(framed.size() == 70005);
}

TEST_CASE("Host link: HostLink is the Modem's sink") {
    FakeTransport t;
    HostLink link(t);
    CHECK(link.hostConnected());
    link.command("buffer 0");
    const std::uint8_t d[] = {'h', 'i'};
    link.data("FEC", d);
    CHECK(text(t.commandOut) == "BUFFER 0\r");
    CHECK(text(t.dataOut) == std::string("\0\x05" "FEChi", 7));
    CHECK(link.lastCommand() == "BUFFER 0");
    t.dat = false;
    CHECK_FALSE(link.hostConnected());  // NEWSTATE needs both ports
    t.cmd = false;
    link.command("PTT TRUE");
    CHECK(link.lastCommand() == "BUFFER 0");  // not sent, not recorded
}

namespace {

struct Radio final : Transmitter {
    bool play(std::span<const std::int16_t>) override { return true; }
};

// The TNC behind the TCP server: Modem, CommandProcessor, HostLink.
struct Tnc final : TcpHostServer::Handler {
    TimePoint t = TimePoint{} + 24h;
    Radio radio;
    Environment env;
    HostSettings hostSettings;
    TcpHostServer server;
    HostLink link{server};
    Modem modem;
    CommandProcessor processor{modem, link, env, hostSettings};
    int connects = 0, losses = 0;

    explicit Tnc(TcpHostServer::Options options = {"127.0.0.1", 0})
        : server(std::move(options), *this), modem(settings(), link, radio, [this] { return t; }) {
        std::string error;
        REQUIRE_MESSAGE(server.listen(error), error);
        modem.codecStarted();
    }
    static Settings settings() {
        Settings s;
        s.callsign = "W1AW";
        return s;
    }
    void commandLine(std::string_view line) override { processor.process(line); }
    void dataBlock(std::span<const std::uint8_t> block) override { modem.outbound().add(block); }
    void hostConnected() override { ++connects; }
    void hostLost() override { ++losses; }
    void step() { server.poll(5ms); }
};

// Read from `c` until `want` has arrived.
bool receive(Tnc& tnc, TcpClient& c, std::string& got, std::string_view want) {
    return pollUntil([&] {
        tnc.step();
        const auto b = c.drain();
        got.append(b.begin(), b.end());
    }, [&] { return got.find(want) != std::string::npos; });
}

}  // namespace

TEST_CASE("Host link: a host on TCP talks to the TNC") {
    Tnc tnc;
    REQUIRE(tnc.server.commandPort() != 0);
    REQUIRE(tnc.server.dataPort() != 0);
    TcpClient cmd, data;
    REQUIRE(cmd.connect(tnc.server.commandPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.server.commandConnected(); }));
    CHECK(tnc.connects == 1);
    REQUIRE(data.connect(tnc.server.dataPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.link.hostConnected(); }));

    std::string got;
    cmd.send("myca");
    tnc.step();
    cmd.send("ll\rSTATE\rprotocolmode arq\r");
    REQUIRE(receive(tnc, cmd, got, "PROTOCOLMODE NOW ARQ\r"));
    CHECK(got == "MYCALL W1AW\rSTATE DISC\rPROTOCOLMODE NOW ARQ\r");

    // Data from the host is queued: the TNC answers BUFFER on the command port.
    got.clear();
    const std::uint8_t block[] = {0, 4, 'a', 'b', 'c', 'd'};
    data.send(block);
    REQUIRE(receive(tnc, cmd, got, "BUFFER 4\r"));
    CHECK(tnc.modem.outbound().queued() == 4);

    // Received data goes out on the data port with its count and tag.
    const std::uint8_t payload[] = {'x', 'y'};
    tnc.link.data("ARQ", payload);
    std::string onData;
    REQUIRE(receive(tnc, data, onData, "ARQxy"));
    CHECK(onData == std::string("\0\x05" "ARQxy", 7));
}

TEST_CASE("Host link: the host closing its command port is reported (upstream then exits)") {
    Tnc tnc;
    TcpClient cmd;
    REQUIRE(cmd.connect(tnc.server.commandPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.server.commandConnected(); }));
    cmd.close();
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.losses == 1; }));
    CHECK_FALSE(tnc.server.commandConnected());
}

// Review 2026-12-07 P5: what a host can make the TNC hold is bounded.
TEST_CASE("Host link: a command line that never ends drops the host") {
    TcpHostServer::Options o{"127.0.0.1", 0};
    o.maxCommandLine = 100;
    Tnc tnc(o);
    TcpClient cmd;
    REQUIRE(cmd.connect(tnc.server.commandPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.server.commandConnected(); }));
    cmd.send(std::string(100, 'A'));  // at the limit: held
    for (int i = 0; i < 5; ++i) tnc.step();
    CHECK(tnc.server.commandConnected());
    cmd.send("A");
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.losses == 1; }));
    CHECK_FALSE(tnc.server.commandConnected());
}

TEST_CASE("Host link: a host that stops reading its data port loses it") {
    TcpHostServer::Options o{"127.0.0.1", 0};
    o.maxQueued = 64 * 1024;
    Tnc tnc(o);
    TcpClient cmd, data;
    REQUIRE(cmd.connect(tnc.server.commandPort()));
    REQUIRE(data.connect(tnc.server.dataPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.link.hostConnected(); }));
    // The host never reads: the socket buffers fill, then the queue.
    const std::vector<std::uint8_t> block(60000, 'x');
    for (int i = 0; i < 2000 && tnc.server.dataConnected(); ++i) tnc.link.data("ARQ", block);
    CHECK_FALSE(tnc.server.dataConnected());
    CHECK(tnc.server.commandConnected());  // as a failed data write: that port only
    CHECK(tnc.losses == 0);
}

TEST_CASE("Host link: a second host replaces the first on both ports") {
    Tnc tnc;
    TcpClient cmd1, data1, cmd2;
    REQUIRE(cmd1.connect(tnc.server.commandPort()));
    REQUIRE(data1.connect(tnc.server.dataPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.link.hostConnected(); }));
    REQUIRE(cmd2.connect(tnc.server.commandPort()));
    REQUIRE(pollUntil([&] { tnc.step(); }, [&] { return tnc.connects == 2; }));
    // TerminateHostLink closed the first host's command and data streams.
    REQUIRE(pollUntil([&] {
        tnc.step();
        (void)cmd1.drain();
        (void)data1.drain();
    }, [&] { return cmd1.closed && data1.closed; }));
    CHECK(tnc.losses == 0);
    CHECK_FALSE(tnc.link.hostConnected());  // until the new host opens its data port
    std::string got;
    cmd2.send("STATE\r");
    REQUIRE(receive(tnc, cmd2, got, "STATE DISC\r"));
}

TEST_CASE("Host link: a port in use is an error") {
    Tnc first;
    struct Quiet final : TcpHostServer::Handler {
        void commandLine(std::string_view) override {}
        void dataBlock(std::span<const std::uint8_t>) override {}
    } quiet;
    TcpHostServer second({"127.0.0.1", first.server.commandPort()}, quiet);
    std::string error;
    CHECK_FALSE(second.listen(error));
    CHECK_FALSE(error.empty());
    TcpHostServer bad({"localhost", 0}, quiet);  // IPAddress.Parse takes only an address
    CHECK_FALSE(bad.listen(error));
}
