// The engine on a worker thread for the GUI (apps/ardop-tnc/engine_thread):
// the event queue's limits and wake-ups, and a real worker driven over TCP
// whose monitor feed and log reach the "GUI" thread.  Run under TSan too.

#include <doctest/doctest.h>

#include <chrono>
#include <future>
#include <memory>
#include <thread>
#include <variant>

#include "ardop/audio/paced_port.hpp"
#include "engine_thread.hpp"
#include "support/tcp_client.hpp"

using namespace ardop;
using namespace std::chrono_literals;
namespace mon = protocol::monitor;

namespace {

mon::Spectrum line(int tag) {
    mon::Spectrum s;
    s.tuningLow = tag;
    return s;
}

template <class E>
int count(const std::vector<mon::Event>& events) {
    int n = 0;
    for (const auto& e : events) n += std::holds_alternative<E>(e) ? 1 : 0;
    return n;
}

}  // namespace

TEST_CASE("engine thread: the event queue drops old waterfall lines first") {
    tnc::EventQueue q({.events = 100, .spectrumLines = 4, .logLines = 3});
    int notified = 0;
    q.setNotify([&] { ++notified; });
    q.push(mon::State{protocol::ProtocolState::disc});
    for (int k = 0; k < 10; ++k) q.push(line(k));
    q.push(mon::ReceiveLevel{42});
    for (int k = 0; k < 5; ++k) q.pushLog("line " + std::to_string(k));
    CHECK(notified == 1);  // only when it went from empty to not empty

    auto b = q.take();
    REQUIRE(b.events.size() == 6);
    CHECK(std::holds_alternative<mon::State>(b.events.front()));  // other events are kept
    CHECK(std::get<mon::Spectrum>(b.events[1]).tuningLow == 6);   // the latest four lines, in order
    CHECK(std::get<mon::Spectrum>(b.events[4]).tuningLow == 9);
    CHECK(std::holds_alternative<mon::ReceiveLevel>(b.events.back()));
    CHECK(b.dropped == 6);
    REQUIRE(b.log.size() == 3);
    CHECK(b.log.front() == "line 2");

    q.push(line(0));
    CHECK(notified == 2);
    b = q.take();
    CHECK(b.events.size() == 1);
    CHECK(b.dropped == 0);
    CHECK(q.take().events.empty());
}

TEST_CASE("engine thread: when full, the oldest events go") {
    tnc::EventQueue q({.events = 3, .spectrumLines = 3, .logLines = 10});
    for (int level = 0; level < 5; ++level) q.push(mon::ReceiveLevel{level});
    const auto b = q.take();
    REQUIRE(b.events.size() == 3);
    CHECK(std::get<mon::ReceiveLevel>(b.events.front()).level == 2);
    CHECK(b.dropped == 2);
}

TEST_CASE("engine thread: a worker serves the host while the GUI drains its feed") {
    tnc::EventQueue queue;
    std::atomic<int> wakeUps{0};
    queue.setNotify([&] { ++wakeUps; });
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = -1ms;  // wait for CODEC TRUE
    tnc::EngineThread worker(o, std::make_unique<audio::PacedAudioPort>(), queue);
    std::string error;
    REQUIRE(worker.start(error));

    // GUI actions run on the worker.
    std::promise<std::uint16_t> port;
    worker.post([&](tnc::Engine& e) { port.set_value(e.server().commandPort()); });
    auto portFuture = port.get_future();
    REQUIRE(portFuture.wait_for(5s) == std::future_status::ready);
    test::TcpClient host;
    REQUIRE(host.connect(portFuture.get()));
    host.send(std::string("MYCALL W1AW\rCODEC TRUE\r"));

    // The GUI side: drain until the codec is up and the null audio has
    // produced waterfall lines and a receive level.
    std::vector<mon::Event> events;
    std::vector<std::string> log;
    const auto until = [&](auto done) {
        for (int i = 0; i < 500 && !done(); ++i) {
            auto b = queue.take();
            events.insert(events.end(), b.events.begin(), b.events.end());
            log.insert(log.end(), b.log.begin(), b.log.end());
            std::this_thread::sleep_for(10ms);
        }
        return done();
    };
    CHECK(until([&] {
        bool disc = false;
        for (const auto& e : events)
            if (const auto* s = std::get_if<mon::State>(&e)) disc |= s->state == protocol::ProtocolState::disc;
        return disc && count<mon::Spectrum>(events) >= 2 && count<mon::ReceiveLevel>(events) >= 1;
    }));
    CHECK(wakeUps.load() >= 1);
    CHECK_FALSE(worker.finished());

    // CLOSE from the host ends the loop on the worker.
    host.send(std::string("CLOSE\r"));
    CHECK(until([&] { return worker.finished(); }));
    std::this_thread::sleep_for(20ms);
    const auto last = queue.take().log;
    log.insert(log.end(), last.begin(), last.end());
    REQUIRE_FALSE(log.empty());
    CHECK(log.back() == "Closed");
    worker.post([](tnc::Engine&) { FAIL("posted after the loop ended"); });
    worker.stop();
}

TEST_CASE("engine thread: stop() from the GUI ends the loop and joins") {
    tnc::EventQueue queue;
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    auto worker = std::make_unique<tnc::EngineThread>(o, std::make_unique<audio::PacedAudioPort>(), queue);
    std::string error;
    REQUIRE(worker->start(error));
    std::this_thread::sleep_for(30ms);
    worker->stop();
    CHECK(worker->finished());
    worker.reset();  // the destructor after stop() is fine
}

TEST_CASE("engine thread: call() returns a result from the worker, or nothing once it has ended") {
    tnc::EventQueue queue;
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.settings.callsign = "W1AW";
    tnc::EngineThread worker(o, std::make_unique<audio::PacedAudioPort>(), queue);
    std::string error;
    REQUIRE(worker.start(error));
    const auto call = worker.call([](tnc::Engine& e) { return e.modem().settings().callsign; });
    REQUIRE(call);
    CHECK(*call == "W1AW");
    worker.stop();
    CHECK_FALSE(worker.call([](tnc::Engine&) { return 1; }, 200ms));
}
