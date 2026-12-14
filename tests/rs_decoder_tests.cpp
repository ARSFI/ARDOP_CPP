// RS decoder and CorrectRawDataWithRS against ARDOP_Win: the rs-table cases
// (ReedSoloman8.RSDecode itself) and the RS-damaged frame vectors.

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "ardop/core/frame_decoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "support/json.hpp"

namespace fs = std::filesystem;
using namespace ardop::core;
using ardop::test::fromHex;
using ardop::test::Json;
using ardop::test::toHex;

namespace {
std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}
}  // namespace

TEST_CASE("RS decode matches ReedSoloman8.RSDecode on every rs-table case") {
    const auto table =
        Json::parse(slurp(fs::path(ARDOP_VECTOR_DIR) / "ardop_win_rs" / "rs_decode_cases.json"));
    const auto& cases = table["cases"].array;
    REQUIRE(cases.size() == 999);
    int miscorrected = 0;
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto& c = cases[i];
        CAPTURE(i);
        CAPTURE(c["t"].asInt());
        CAPTURE(c["errors"].asInt());
        ReedSolomon8 rs;
        rs.setMaxCorrections(c["t"].asInt());
        const auto decoded = rs.decode(fromHex(c["receivedHex"].string));
        CHECK(toHex(decoded.data) == c["decodedHex"].string);
        CHECK(decoded.corrected == c["corrected"].boolean);
        if (c["messageHex"].kind == Json::Kind::String && decoded.corrected &&
            toHex(decoded.data) != c["messageHex"].string)
            ++miscorrected;
    }
    CHECK(miscorrected == 35);  // upstream "corrects" these to a wrong codeword
}

TEST_CASE("RS decode corrects up to t errors anywhere") {
    ReedSolomon8 rs;
    rs.setMaxCorrections(8);
    std::vector<std::uint8_t> message(64);
    for (std::size_t i = 0; i < message.size(); ++i) message[i] = static_cast<std::uint8_t>(i * 37 + 5);
    const auto codeword = *rs.encode(message);
    for (std::size_t first = 0; first + 8 <= codeword.size(); first += 9) {
        auto received = codeword;
        for (std::size_t k = 0; k < 8; ++k) received[first + k] ^= static_cast<std::uint8_t>(0xA5 + k);
        const auto decoded = rs.decode(received);
        CHECK(decoded.corrected);
        CHECK(decoded.data == message);
    }
    CHECK(rs.decode(std::vector<std::uint8_t>(16)).data.empty());  // shorter than 2t + 1
    ReedSolomon8 unset;
    CHECK(unset.decode(codeword).data.empty());
}

TEST_CASE("CorrectRawDataWithRS on every RS block of the ARDOP_Win data vectors") {
    const fs::path dir = fs::path(ARDOP_VECTOR_DIR) / "ardop_win";
    int frames = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        const auto json = Json::parse(slurp(entry.path()));
        const std::string kind = json["kind"].string;
        if (kind.rfind("data", 0) != 0) continue;
        CAPTURE(entry.path().filename().string());
        const auto type = static_cast<std::uint8_t>(json["frameType"].asInt());
        const auto info = frameParameters(type);
        REQUIRE(info.has_value());
        const auto encoded = fromHex(json["encodedHex"].string);
        const auto payload = fromHex(json["payloadHex"].string);

        // One block per carrier; the 600-byte 600 baud frame has three.
        const bool split = info->dataLength >= 600;
        const int blocks = split ? 3 : info->numCarriers;
        const int dataLen = split ? info->dataLength / 3 : info->dataLength;
        const int rsLen = split ? info->rsLength / 3 : info->rsLength;
        const auto blockLen = static_cast<std::size_t>(dataLen + 3 + rsLen);
        REQUIRE(encoded.size() == 2 + static_cast<std::size_t>(blocks) * blockLen);

        std::vector<std::uint8_t> joined;
        bool allOk = true;
        for (int b = 0; b < blocks; ++b) {
            const auto block = std::span(encoded).subspan(2 + static_cast<std::size_t>(b) * blockLen, blockLen);
            const auto r = correctRawDataWithRs(block, dataLen, rsLen, type);
            REQUIRE(r.has_value());
            allOk = allOk && r->ok;
            if (r->ok) joined.insert(joined.end(), r->data.begin(), r->data.end());
        }
        // Byte level (no demodulator errors): every block at the RS limit
        // corrects, and every block one byte past it fails.
        if (kind == "data-rs-excess") {
            CHECK_FALSE(allOk);
        } else {
            CHECK(allOk);
            CHECK(joined == payload);
        }
        ++frames;
    }
    CHECK(frames == 108);
}

TEST_CASE("CorrectRawDataWithRS edge cases") {
    // A clean block with a count byte past the block throws upstream.
    std::vector<std::uint8_t> block(3 + 16 + 8, 0);
    CHECK_FALSE(correctRawDataWithRs(std::span(block).first(10), 16, 8, 0x48).has_value());
    // Garbage that neither checks nor corrects: raw data back, not ok.
    for (std::size_t i = 0; i < block.size(); ++i) block[i] = static_cast<std::uint8_t>(i * 91 + 3);
    const auto r = correctRawDataWithRs(block, 16, 8, 0x48);
    REQUIRE(r.has_value());
    CHECK_FALSE(r->ok);
    CHECK(r->data == std::vector<std::uint8_t>(block.begin() + 1, block.begin() + 17));
}

// Issue 34 (the nightly fuzz runs of 2026-12-13 and 2026-12-14): blocks whose
// CRC checks as received with a count byte past the block.  ARDOP 1's CRC is
// weak enough that a fuzzer finds them in minutes.  Upstream's Array.Copy
// throws; here the block has no answer without the guard, and fails with it.
TEST_CASE("CorrectRawDataWithRS: a CRC match with a count past the block (issue 34)") {
    struct Case {
        std::uint8_t frameType;
        const char* blockHex;  // the start of the block; the rest is zeros
    };
    const Case cases[] = {
        {0x50, "50afaf"},
        {0x70, "b15252525252525252525252525252525252520000016a525252520000000000000000"},
    };
    for (const auto& c : cases) {
        CAPTURE(int{c.frameType});
        const auto info = frameParameters(c.frameType);
        REQUIRE(info.has_value());
        REQUIRE(info->dataLength == 64);
        REQUIRE(info->rsLength == 32);
        std::vector<std::uint8_t> raw(static_cast<std::size_t>(info->dataLength + 3 + info->rsLength), 0);
        const auto start = fromHex(c.blockHex);
        std::copy(start.begin(), start.end(), raw.begin());
        REQUIRE(raw[0] > info->dataLength + 2);

        CHECK_FALSE(correctRawDataWithRs(raw, info->dataLength, info->rsLength, c.frameType).has_value());

        const auto guard = correctRawDataWithRs(raw, info->dataLength, info->rsLength, c.frameType, true);
        REQUIRE(guard.has_value());
        CHECK_FALSE(guard->ok);
        CHECK(guard->data == std::vector<std::uint8_t>(raw.begin() + 1, raw.begin() + 1 + info->dataLength));
    }
}
