// The receive guard of plan 05 item 16 (confirmCrcWithParity), a deviation
// from ARDOP_Win 1.0.2.9: a data block whose CRC checks is trusted only if
// its Reed-Solomon parity agrees, and no count may exceed the data
// (upstream's 1.0.3.0 check, 8f6ebc5).  ARDOP 1's CRC-16 (intPoly &H8810) is
// x^4 (x^12 + x^11 + x^7 + 1), and 1.0.2.9 checks it on the raw block before
// Reed-Solomon, so some damaged blocks pass as received.
//
// The two blocks from the 2026-12-08 compatibility runs on the bench
// (ardop-cpp-plan/12-ardopwin-compat-144.md, 12-compat-evidence/) are the
// regression cases: the exact bytes sent and the errors received.  Each is
// checked block by block, then as a whole frame through the receiver, then a
// damaged frame goes through a two-modem ARQ session.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "ardop/core/crc.hpp"
#include "ardop/core/demodulator.hpp"
#include "ardop/core/frame_decoder.hpp"
#include "ardop/core/frame_encoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/frame_receiver.hpp"
#include "ardop/core/modulator.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "support/arq_link.hpp"
#include "support/json.hpp"
#include "support/wav.hpp"

namespace fs = std::filesystem;
using namespace ardop::core;
using ardop::test::fromHex;

namespace {

using Bytes = std::vector<std::uint8_t>;
// One damaged byte: its index in the block (count byte = 0) and the XOR.
// A struct, not std::pair: MSVC warns (C4244, an error here) when a pair's
// uint8_t is built from an int.
struct Error {
    std::size_t at;
    std::uint8_t x;
};
using Errors = std::vector<Error>;

// win->cpp, WGN 10, message 7Y5IZLTHAK38: the 4PSK.500.100.O frame (0x51)
// the receiver NAKed and then accepted.  Carrier 2 came back with six
// single-symbol errors the CRC does not see.
const Bytes kCase1Car1 = fromHex(
    "44ced947c2a72353b8f39f15ed66eeaccbccddea10b69261f6f8196f3db7f8e4"
    "bb73c563cafe8db3f9e791f7c383b2f9a05608d56d963db68c6b85daef05ff23");
const Bytes kCase1Car2 = fromHex(
    "976d7b9675e3c2bfe431e2dbf26a061bac05765d5335012986f3fdef07152464"
    "433ee971efaa1a1414f78d71cd9cd72d41ca393ede712141419186e8de6605f7");
const Errors kCase1Errors{{1, 0x03}, {16, 0x03}, {17, 0xC0}, {38, 0x03}, {46, 0x0C}, {54, 0x30}};

// cpp<->cpp, WGN 40, message SD79NAGNAJEZ: one 16QAM.2000.100 carrier with
// two bit errors 1,016 bits apart, the period of x^12 + x^11 + x^7 + 1: the
// count byte (128 read as 129) and data byte 126.  With the count at 129 the
// block's first CRC byte (0x41) went to the host as data.
const Bytes kCase2Car = fromHex(
    "bc929f7814a7be24dac075c02a2bfd98cca2d42b65abb30cbc4eb5a55823f43a"
    "e96ca8b476d93b6e5daf1ba2f55de0d5164fa838ef2b4797944786ab864afaed"
    "674c0348f036a99b8b0af88dbe5266bf5e647ea468d5fe019083295e7fd335dd"
    "856ab9f1951a6e1e9cc997d7b6f5f5b673f91f34ad2e87fdbe25a56cbaa4bee3");
const Errors kCase2Errors{{0, 0x01}, {127, 0x01}};
constexpr std::uint8_t kQam2000 = 0x74;  // 16QAM.2000.100.E

// One RS block as encodePskQam builds it: count, data (zero padded), CRC16
// with the frame type, 2t parity.
Bytes makeBlock(const Bytes& data, int dataLen, int rsLen, std::uint8_t frameType) {
    Bytes block(static_cast<std::size_t>(dataLen) + 3, 0);
    block[0] = static_cast<std::uint8_t>(data.size());
    std::ranges::copy(data, block.begin() + 1);
    genCrc16FrameType(block, 0, static_cast<std::size_t>(dataLen), frameType);
    ReedSolomon8 rs;
    rs.setMaxCorrections(rsLen / 2);
    return *rs.encode(block);
}

Bytes damaged(Bytes block, const Errors& errors) {
    for (const auto& [i, x] : errors) block.at(i) ^= x;
    return block;
}

// Where carrier `car` starts in an encoded PSK/QAM or multi-carrier 4FSK
// frame: frame type, type XOR session ID, then one block per carrier.
std::size_t carrierOffset(const FrameParameters& info, int car) {
    return 2 + static_cast<std::size_t>(car) * static_cast<std::size_t>(1 + info.dataLength + 2 + info.rsLength);
}

struct Received {
    int frameType = -1;
    DecodedFrame frame;
};
class Collect final : public FrameReceiver::Listener {
public:
    std::vector<Received> frames;
    void frameReceived(int frameType, const DecodedFrame& frame) override { frames.push_back({frameType, frame}); }
};

// Samples through a fresh unconnected receiver, as frame_receiver_tests'
// decode(): 0.5 s of silence, the samples, 1 s of silence, 1024 at a time.
std::vector<Received> receiveSamples(std::span<const std::int16_t> samples, ReceiveSettings settings) {
    const Modulator modulator;
    const auto frozen = std::chrono::steady_clock::time_point{} + std::chrono::hours(24);
    FrameReceiver receiver(Demodulator(modulator.leaderTemplate(), settings, [frozen] { return frozen; }));
    Collect listener;
    std::vector<std::int16_t> padded(6000, 0);
    padded.insert(padded.end(), samples.begin(), samples.end());
    padded.resize(padded.size() + 12000, 0);
    for (std::size_t start = 0; start < padded.size(); start += 1024)
        receiver.process(std::span(padded).subspan(start, std::min<std::size_t>(1024, padded.size() - start)),
                         listener);
    return listener.frames;
}

// An encoded frame, modulated (240 ms leader), through the receiver.
std::vector<Received> receive(const EncodedFrame& encoded, ReceiveSettings settings) {
    const Modulator modulator;
    const auto samples = modulator.modulate(encoded, {240, 0});
    REQUIRE(samples.has_value());
    std::vector<std::int16_t> wave;
    for (const auto s : *samples) wave.push_back(static_cast<std::int16_t>(static_cast<std::uint16_t>(s)));
    return receiveSamples(wave, settings);
}

ReceiveSettings guarded() {
    ReceiveSettings s;
    s.confirmCrcWithParity = true;
    return s;
}

}  // namespace

// ---- Blocks ---------------------------------------------------------------

TEST_CASE("RS isCodeword: an encoded block is a codeword, and with one byte changed anywhere it is not") {
    const auto block = makeBlock(kCase1Car2, 64, 32, 0x51);
    ReedSolomon8 rs;
    rs.setMaxCorrections(16);
    CHECK(rs.isCodeword(block));
    for (std::size_t i = 0; i < block.size(); ++i) {
        auto b = block;
        b[i] ^= 0x01;
        CAPTURE(i);
        CHECK_FALSE(rs.isCodeword(b));
    }
    CHECK_FALSE(ReedSolomon8{}.isCodeword(block));  // t not set
}

TEST_CASE("Bench block 1 (7Y5IZLTHAK38): six symbol errors the CRC misses, which the guard corrects") {
    const auto sent = makeBlock(kCase1Car2, 64, 32, 0x51);
    const auto got = damaged(sent, kCase1Errors);
    // The escape: the damaged block's CRC still checks.
    REQUIRE(checkCrc16FrameType(std::span(got).first(67), 0x51));

    const auto upstream = correctRawDataWithRs(got, 64, 32, 0x51);
    REQUIRE(upstream.has_value());
    CHECK(upstream->ok);
    CHECK(upstream->data == Bytes(got.begin() + 1, got.begin() + 65));  // accepted as received
    CHECK(upstream->data != kCase1Car2);

    const auto guard = correctRawDataWithRs(got, 64, 32, 0x51, true);
    REQUIRE(guard.has_value());
    CHECK(guard->ok);
    CHECK(guard->data == kCase1Car2);
}

TEST_CASE("Bench block 2 (SD79NAGNAJEZ): count 128 read as 129 and one bit, 1,016 bits apart") {
    const auto sent = makeBlock(kCase2Car, 128, 64, kQam2000);
    const auto got = damaged(sent, kCase2Errors);
    REQUIRE(checkCrc16FrameType(std::span(got).first(131), kQam2000));
    REQUIRE(sent[129] == 0x41);  // the CRC's first byte

    const auto upstream = correctRawDataWithRs(got, 128, 64, kQam2000);
    REQUIRE(upstream.has_value());
    CHECK(upstream->ok);
    REQUIRE(upstream->data.size() == 129);  // 128 data bytes and the CRC's first byte
    CHECK(upstream->data.back() == 0x41);
    CHECK(upstream->data[126] == (kCase2Car[126] ^ 0x01));

    const auto guard = correctRawDataWithRs(got, 128, 64, kQam2000, true);
    REQUIRE(guard.has_value());
    CHECK(guard->ok);
    CHECK(guard->data == kCase2Car);
}

TEST_CASE("Guard: errors the CRC misses and RS cannot correct fail the block") {
    // Bench block 1's six data errors plus eleven parity bytes: 17 errors,
    // one more than t = 16.  The CRC still checks, so upstream delivers the
    // damaged data; the guard fails the block (and the ARQ frame is NAKed).
    auto errors = kCase1Errors;
    for (std::size_t i = 0; i < 11; ++i) errors.push_back({67 + 2 * i, 0x5A});
    const auto got = damaged(makeBlock(kCase1Car2, 64, 32, 0x51), errors);
    REQUIRE(checkCrc16FrameType(std::span(got).first(67), 0x51));

    const auto upstream = correctRawDataWithRs(got, 64, 32, 0x51);
    REQUIRE(upstream.has_value());
    CHECK(upstream->ok);
    CHECK(upstream->data != kCase1Car2);

    const auto guard = correctRawDataWithRs(got, 64, 32, 0x51, true);
    REQUIRE(guard.has_value());
    CHECK_FALSE(guard->ok);

    ReedSolomon8 rs;
    rs.setMaxCorrections(16);
    CHECK_FALSE(confirmCrcWithParity(got, 67, rs, 0x51).has_value());
}

TEST_CASE("Guard: what upstream delivers correctly, it delivers the same, except parity damage beyond t") {
    ReedSolomon8 rs;
    rs.setMaxCorrections(16);
    const auto sent = makeBlock(kCase1Car2, 64, 32, 0x51);

    SUBCASE("a clean block") {
        const auto r = correctRawDataWithRs(sent, 64, 32, 0x51, true);
        REQUIRE(r.has_value());
        CHECK(r->ok);
        CHECK(r->data == kCase1Car2);
    }
    SUBCASE("up to t damaged parity bytes: RS corrects them, the data is as received") {
        Errors errors;
        for (std::size_t i = 0; i < 16; ++i) errors.push_back({67 + 2 * i, 0xA5});
        const auto r = correctRawDataWithRs(damaged(sent, errors), 64, 32, 0x51, true);
        REQUIRE(r.has_value());
        CHECK(r->ok);
        CHECK(r->data == kCase1Car2);
    }
    SUBCASE("more than t damaged parity bytes and an intact message: the one loss") {
        // Upstream accepts this block, correctly, on its CRC; the guard
        // cannot tell it from undetected data errors and fails it, so ARQ
        // repeats the frame.  Needs t+1 errors confined to the parity with
        // none in the message (see docs/PORTING.md for how rare that is).
        Errors errors;
        for (std::size_t i = 0; i < 17; ++i) errors.push_back({67 + i, 0xA5});
        const auto got = damaged(sent, errors);
        const auto upstream = correctRawDataWithRs(got, 64, 32, 0x51);
        REQUIRE(upstream.has_value());
        CHECK(upstream->ok);
        CHECK(upstream->data == kCase1Car2);
        const auto guard = correctRawDataWithRs(got, 64, 32, 0x51, true);
        REQUIRE(guard.has_value());
        CHECK_FALSE(guard->ok);
    }
}

namespace {
// `block` with its count byte set to `count`, then CRC and parity made good
// again: what an escaped count error looks like (bench block 2's 129).
Bytes withCount(Bytes block, std::uint8_t count, int dataLen, int rsLen, std::uint8_t frameType) {
    block.resize(static_cast<std::size_t>(dataLen) + 3);
    block[0] = count;
    genCrc16FrameType(block, 0, static_cast<std::size_t>(dataLen), frameType);
    ReedSolomon8 rs;
    rs.setMaxCorrections(rsLen / 2);
    return *rs.encode(block);
}
}  // namespace

TEST_CASE("Guard: a count larger than the data fails the block, as upstream's 1.0.3.0 check") {
    const auto sent = makeBlock(kCase1Car2, 64, 32, 0x51);
    for (const std::uint8_t count : {std::uint8_t{65}, std::uint8_t{66}, std::uint8_t{67}}) {
        CAPTURE(count);
        const auto got = withCount(sent, count, 64, 32, 0x51);
        const auto upstream = correctRawDataWithRs(got, 64, 32, 0x51);
        if (count <= 66) {  // 64 data bytes and one or both CRC bytes
            REQUIRE(upstream.has_value());
            CHECK(upstream->ok);
            CHECK(upstream->data.size() == count);
        } else {
            CHECK_FALSE(upstream.has_value());  // upstream's Array.Copy throws
        }
        const auto guard = correctRawDataWithRs(got, 64, 32, 0x51, true);
        REQUIRE(guard.has_value());
        CHECK_FALSE(guard->ok);
    }
    // A full block is still delivered.
    const auto full = correctRawDataWithRs(withCount(sent, 64, 64, 32, 0x51), 64, 32, 0x51, true);
    REQUIRE(full.has_value());
    CHECK(full->ok);
    CHECK(full->data == kCase1Car2);
}

// ---- Whole frames through the receiver ------------------------------------

TEST_CASE("PSK carrier with a count larger than the data: delivered by upstream, failed by the guard") {
    Bytes data = kCase1Car1;
    data.insert(data.end(), kCase1Car2.begin(), kCase1Car2.end());
    auto encoded = *encodePskQam(0x51, data, kUnconnectedSessionId);
    const auto info = *frameParameters(0x51);
    const auto at = static_cast<std::ptrdiff_t>(carrierOffset(info, 1));
    const auto block = withCount(Bytes(encoded.begin() + at, encoded.begin() + at + 99), 65, 64, 32, 0x51);
    std::ranges::copy(block, encoded.begin() + at);

    const auto upstream = receive(encoded, {});
    REQUIRE(upstream.size() == 1);
    CHECK(upstream[0].frame.ok);
    CHECK(upstream[0].frame.data.size() == 129);

    const auto guard = receive(encoded, guarded());
    REQUIRE(guard.size() == 1);
    CHECK_FALSE(guard[0].frame.ok);
}

TEST_CASE("Bench frame 1 through the receiver: 4PSK.500.100.O with carrier 2 damaged") {
    Bytes data = kCase1Car1;
    data.insert(data.end(), kCase1Car2.begin(), kCase1Car2.end());
    auto encoded = *encodePskQam(0x51, data, kUnconnectedSessionId);
    const auto info = *frameParameters(0x51);
    REQUIRE(info.numCarriers == 2);
    for (const auto& [i, x] : kCase1Errors) encoded.at(carrierOffset(info, 1) + i) ^= x;

    const auto upstream = receive(encoded, {});
    REQUIRE(upstream.size() == 1);
    CHECK(upstream[0].frameType == 0x51);
    CHECK(upstream[0].frame.ok);
    CHECK(upstream[0].frame.data.size() == 128);
    CHECK(upstream[0].frame.data != data);

    const auto guard = receive(encoded, guarded());
    REQUIRE(guard.size() == 1);
    CHECK(guard[0].frame.ok);
    CHECK(guard[0].frame.data == data);
}

TEST_CASE("Bench frame 2 through the receiver: 16QAM.2000.100 with one carrier's count misread") {
    const auto info = *frameParameters(kQam2000);
    REQUIRE(info.numCarriers == 8);
    Bytes data = ardop::test::arq::payload(1024, 9);
    std::ranges::copy(kCase2Car, data.begin() + 4 * 128);  // the bench carrier as carrier 5 of 8
    auto encoded = *encodePskQam(kQam2000, data, kUnconnectedSessionId);
    for (const auto& [i, x] : kCase2Errors) encoded.at(carrierOffset(info, 4) + i) ^= x;

    const auto upstream = receive(encoded, {});
    REQUIRE(upstream.size() == 1);
    CHECK(upstream[0].frame.ok);
    CHECK(upstream[0].frame.data.size() == 1025);  // one byte too many, mid-frame
    CHECK(upstream[0].frame.data[4 * 128 + 128] == 0x41);

    const auto guard = receive(encoded, guarded());
    REQUIRE(guard.size() == 1);
    CHECK(guard[0].frame.ok);
    CHECK(guard[0].frame.data == data);
}

TEST_CASE("Guard on every vector and capture: the same decodes as ARDOP_Win") {
    // The guard can only change a block whose CRC checks but whose parity
    // does not.  On the corpus (clean, noisy and channel captures, ardopcf)
    // every frame must decode exactly as without it.
    const fs::path vectors(ARDOP_VECTOR_DIR);
    int files = 0, dataFiles = 0, frames = 0, okFrames = 0;
    for (const char* dir : {"ardop_win", "ardop_win_noisy", "ardop_win_channel", "ardopcf"}) {
        for (const auto& entry : fs::directory_iterator(vectors / dir)) {
            if (entry.path().extension() != ".wav") continue;
            CAPTURE(entry.path().filename().string());
            const auto wav = ardop::test::readWav(entry.path());
            REQUIRE(wav.has_value());
            ++files;
            const auto upstream = receiveSamples(wav->samples, {});
            // Only data blocks are guarded: skip the second decode otherwise.
            if (std::ranges::none_of(upstream, [](const Received& r) {
                    return r.frameType >= 0 && isDataFrame(static_cast<std::uint8_t>(r.frameType));
                }))
                continue;
            ++dataFiles;
            const auto guard = receiveSamples(wav->samples, guarded());
            REQUIRE(guard.size() == upstream.size());
            for (std::size_t i = 0; i < upstream.size(); ++i) {
                ++frames;
                if (upstream[i].frame.ok) ++okFrames;
                CHECK(guard[i].frameType == upstream[i].frameType);
                CHECK(guard[i].frame.ok == upstream[i].frame.ok);
                CHECK(guard[i].frame.data == upstream[i].frame.data);
            }
        }
    }
    MESSAGE(files << " WAVs, " << dataFiles << " with data frames: " << frames << " frames (" << okFrames
                  << " decoded), identical with the guard");
    CHECK(files > 300);
    CHECK(dataFiles > 150);
}

// ---- ARQ: a damaged frame between two modems -------------------------------

namespace {

using namespace ardop::test::arq;

// The frame type whose name the modem played ("4PSK.500.100.E").
int frameTypeNamed(const std::string& name) {
    for (int t = 0; t < 256; ++t)
        if (frameName(static_cast<std::uint8_t>(t)) == name) return t;
    return -1;
}

// Dibit errors in the data of `block` (not the count byte) that its CRC does
// not see: random tries from a fixed seed, as the channel would make them.
Errors crcEscape(const Bytes& block, std::size_t noRsLen, std::uint8_t frameType, int n, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<std::size_t> pos(1, noRsLen - 3);
    std::uniform_int_distribution<int> dibit(1, 3), shift(0, 3);
    for (int tries = 0; tries < 1'000'000; ++tries) {
        Errors e;
        for (int k = 0; k < n; ++k) {
            const auto i = pos(rng);
            if (std::ranges::any_of(e, [&](const Error& err) { return err.at == i; })) continue;
            e.push_back({i, static_cast<std::uint8_t>(dibit(rng) << (2 * shift(rng)))});
        }
        const auto got = damaged(block, e);
        if (checkCrc16FrameType(std::span(got).first(noRsLen), frameType)) return e;
    }
    FAIL("no escaping pattern found");
    return {};
}

struct Damage {
    bool uncorrectable = false;  // also t + 1 parity bytes: more than RS can correct
};

// A then B connected with `data` queued at A, and A's first data frame
// replaced, before B hears more than its leader, by the same frame with
// errors in carrier 1 that its CRC misses.
struct DamagedSession {
    Link link;
    std::string frameName;
    bool damagedSent = false;

    DamagedSession(bool guard, const Bytes& data, Damage damage)
        : link([&] {
              auto s = stationSettings("W1AW");
              s.confirmCrcWithParity = guard;
              return s;
          }(),
               [&] {
                   auto s = stationSettings("K1ABC");
                   s.confirmCrcWithParity = guard;
                   return s;
               }()) {
        REQUIRE(link.connect(data));
        int plays = link.a.radio.plays;
        REQUIRE(link.runUntil(
            [&] {
                if (link.a.radio.plays == plays) return false;
                plays = link.a.radio.plays;
                const std::string name = link.a.modem.lastWaveName();
                const int type = frameTypeNamed(name);
                if (type < 0 || !isDataFrame(static_cast<std::uint8_t>(type))) return false;
                frameName = name;
                replace(static_cast<std::uint8_t>(type), data, damage);
                return true;
            },
            60s));
    }

    void replace(std::uint8_t type, const Bytes& data, Damage damage) {
        const auto info = *frameParameters(type);
        const auto capacity = static_cast<std::size_t>(info.numCarriers * info.dataLength);
        const Bytes carried(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(std::min(capacity, data.size())));
        const auto sid = generateSessionId("W1AW", "K1ABC");
        auto encoded = *encodeDataFrame(type, carried, sid);
        // The ISS's leader: from the frame's length, then checked by
        // re-modulating the frame it played, sample for sample.
        const Modulator modulator;
        const auto& played = link.a.radio.frame;
        const auto atDefault = *modulator.modulate(encoded, {160, 0});
        const int leaderMs = 160 + (static_cast<int>(played.size()) - static_cast<int>(atDefault.size())) / 12;
        const auto original = *modulator.modulate(encoded, {leaderMs, 0});
        REQUIRE(original.size() == played.size());
        for (std::size_t i = 0; i < played.size(); ++i)
            REQUIRE(static_cast<std::int16_t>(static_cast<std::uint16_t>(original[i])) == played[i]);

        const auto off = carrierOffset(info, 0);
        const auto noRsLen = static_cast<std::size_t>(info.dataLength) + 3;
        const auto blockLen = noRsLen + static_cast<std::size_t>(info.rsLength);
        const Bytes block(encoded.begin() + static_cast<std::ptrdiff_t>(off),
                          encoded.begin() + static_cast<std::ptrdiff_t>(off + blockLen));
        auto errors = crcEscape(block, noRsLen, type, 4, 2026);
        if (damage.uncorrectable)
            for (int k = 0; k <= info.rsLength / 2; ++k)
                errors.push_back({noRsLen + static_cast<std::size_t>(k), 0x96});
        for (const auto& [i, x] : errors) encoded.at(off + i) ^= x;
        const auto patched = *modulator.modulate(encoded, {leaderMs, 0});
        REQUIRE(patched.size() == played.size());
        // Nothing of the frame has been played yet: swap in the damaged one.
        auto& onAir = link.a.radio.onAir;
        const auto playedSoFar = played.size() - onAir.size();
        REQUIRE(playedSoFar == 0);
        std::transform(patched.begin(), patched.end(), onAir.begin(),
                       [](std::int32_t s) { return static_cast<std::int16_t>(static_cast<std::uint16_t>(s)); });
        damagedSent = true;
    }

    // A's data frames in the order played.
    [[nodiscard]] std::vector<std::string> dataFramesSent() const {
        std::vector<std::string> out;
        for (const auto& n : link.a.sent) {
            const int t = frameTypeNamed(n);
            if (t >= 0 && isDataFrame(static_cast<std::uint8_t>(t))) out.push_back(n);
        }
        return out;
    }

    bool finish(std::size_t bytes) {
        return link.runUntil([&] { return link.b.host.arq.size() >= bytes &&
                                          link.a.modem.protocolState() == ProtocolState::idle; }, 240s);
    }
};

}  // namespace

TEST_CASE("ARQ: a damaged frame RS can correct is delivered intact with the guard, damaged without") {
    const auto data = payload(600, 11);
    {
        DamagedSession s(true, data, {});
        MESSAGE("first data frame: " << s.frameName);
        REQUIRE(s.finish(data.size()));
        CHECK(s.link.b.host.arq == data);
        CHECK(s.link.b.sentCount("DataNAK") == 0);  // corrected, not repeated
    }
    {
        DamagedSession s(false, data, {});
        REQUIRE(s.finish(data.size()));
        CHECK(s.link.b.host.arq.size() == data.size());
        CHECK(s.link.b.host.arq != data);  // as ARDOP_Win: the damage reaches the host
    }
}

TEST_CASE("ARQ: a damaged frame RS cannot correct is NAKed and repeated with the guard") {
    const auto data = payload(600, 12);
    {
        DamagedSession s(true, data, {.uncorrectable = true});
        REQUIRE(s.finish(data.size()));
        CHECK(s.link.b.host.arq == data);
        CHECK(s.link.b.sentCount("DataNAK") == 1);
        const auto frames = s.dataFramesSent();
        REQUIRE(frames.size() >= 2);
        CHECK(frames[0] == frames[1]);  // the same frame again, then delivered
    }
    {
        DamagedSession s(false, data, {.uncorrectable = true});
        REQUIRE(s.finish(data.size()));
        CHECK(s.link.b.sentCount("DataNAK") == 0);
        CHECK(s.link.b.host.arq != data);
    }
}
