// Frame catalogue, CRC16, callsign packing, Reed-Solomon encoding and the
// frame encoders against ARDOP_Win 1.0.2.9:
// - tests/vectors/ardop_win/*.json: encodedHex of the 137 frame vectors;
// - tests/vectors/ardop_win_encoder/encoder_cases.json: 1726 edge cases
//   from `ardopwin-harness encode-table`.

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

#include "ardop/core/callsign.hpp"
#include "ardop/core/crc.hpp"
#include "ardop/core/frame_encoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "support/json.hpp"

namespace fs = std::filesystem;
using namespace ardop::core;
using ardop::test::fromHex;
using ardop::test::Json;
using ardop::test::toHex;

namespace {

Json load(const fs::path& path) {
    std::ifstream file(path);
    std::ostringstream text;
    text << file.rdbuf();
    return Json::parse(text.str());
}

const Json& encoderCases() {
    static const Json cases = load(fs::path(ARDOP_VECTOR_DIR) / "ardop_win_encoder" / "encoder_cases.json");
    return cases;
}

std::uint8_t u8(const Json& v) { return static_cast<std::uint8_t>(v.asInt()); }

// Upstream's result: encodedHex, or null when it returned Nothing or threw.
std::optional<std::string> expected(const Json& row, const char* key = "encodedHex") {
    const Json& v = row[key];
    if (v.kind == Json::Kind::Null) return std::nullopt;
    return v.string;
}

std::optional<std::string> hexOf(const std::optional<EncodedFrame>& frame) {
    if (!frame) return std::nullopt;
    return toHex(*frame);
}

std::optional<std::string> hexOf(const std::optional<Packed6>& packed) {
    if (!packed) return std::nullopt;
    return toHex(std::vector<std::uint8_t>(packed->begin(), packed->end()));
}

}  // namespace

TEST_CASE("Frame catalogue matches FrameInfo.vb") {
    CHECK(validFrameTypes().size() == 121);
    CHECK(validIssFrameTypes().size() == 81);
    CHECK(frameName(0x00) == "DataNAK");
    CHECK(frameName(0x1F) == "DataNAK");
    CHECK(frameName(0xE7) == "DataACK");
    CHECK(frameName(0x3F).empty());
    CHECK(frameName(0xD0) == "SOUND2K");
    CHECK_FALSE(frameParameters(0xD0).has_value());
    CHECK(frameCode("4FSK.2000.600S.O") == 0x7D);
    CHECK(frameCode("no such frame") == 0);
    CHECK(isDataFrame(0x40));
    CHECK_FALSE(isDataFrame(0x30));
    CHECK(isShortControlFrame(0x2E));
    CHECK_FALSE(isShortControlFrame(0x30));

    // CInt(1.005 * n), ties to even.
    CHECK(samplesToComplete(0x48) == 22190);    // 1.005 * 22080 = 22190.4
    CHECK(samplesToComplete(0x44) == 47396);    // 1.005 * (120 + 141120 \ 3) = 47396.4
    CHECK(samplesToComplete(0x7A) == 61024);    // 1.005 * 60720 = 61023.6
    CHECK(samplesToComplete(0x23) == 0);
    CHECK(samplesToComplete(0x3F) == -1);

    CHECK(computeTypeParity(0x00) == 1);
    CHECK(computeTypeParity(0xFF) == 1);
    CHECK(computeTypeParity(0x40) == 0);

    CHECK(dataModes(2000, 0).size() == 4);
    CHECK(dataModes(2000, 100).size() == 7);
    CHECK(shiftUpThresholds(500, 100).size() == dataModes(500, 100).size());
    CHECK(dataModes(300, 100).empty());
    CHECK(allDataModes().size() == 18);
}

TEST_CASE("Frame parameters agree with the vectors") {
    const fs::path dir = fs::path(ARDOP_VECTOR_DIR) / "ardop_win";
    int checked = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        const Json v = load(entry.path());
        if (v["kind"].string != "data") continue;
        CAPTURE(entry.path().filename().string());
        const auto ft = u8(v["frameType"]);
        const auto p = frameParameters(ft);
        REQUIRE(p.has_value());
        const Json& params = v["parameters"];
        CHECK(p->name == v["frameName"].string);
        CHECK(modulationName(p->modulation) == params["modulation"].string);
        CHECK(p->numCarriers == params["carriers"].asInt());
        CHECK(p->baud == params["baud"].asInt());
        CHECK(p->dataLength == params["dataLength"].asInt());
        CHECK(p->rsLength == params["rsLength"].asInt());
        CHECK(p->odd == ((ft & 1) != 0));
        ++checked;
    }
    CHECK(checked == 36);
}

TEST_CASE("Every frame vector re-encodes to the same bytes") {
    const fs::path dir = fs::path(ARDOP_VECTOR_DIR) / "ardop_win";
    int checked = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json") continue;
        const Json v = load(entry.path());
        const std::string& kind = v["kind"].string;
        if (kind.starts_with("data-rs")) continue;  // modulated from deliberately corrupted bytes
        CAPTURE(entry.path().filename().string());
        const auto ft = u8(v["frameType"]);
        const auto sid = u8(v["sessionIdentifier"]);
        const std::string& name = v["frameName"].string;
        const Json& p = v["parameters"];

        std::optional<EncodedFrame> got;
        if (kind == "data") {
            got = encodeDataFrame(ft, fromHex(v["payloadHex"].string), sid);
        } else if (name.starts_with("DataACK")) {
            got = encodeDataAck(p["quality"].asInt(), sid);
        } else if (name.starts_with("DataNAK")) {
            got = encodeDataNak(p["quality"].asInt(), sid);
        } else if (kind == "control") {
            got = encodeControl(ft, sid);
        } else if (name == "IDFrame") {
            got = encodeIdFrame(p["callsign"].string, p["gridSquare"].string);
        } else if (name.starts_with("ConReq")) {
            got = encodeConRequest(p["caller"].string, p["target"].string, p["bandwidth"].string);
        } else if (name.starts_with("ConAck")) {
            got = encodeConAckWithTiming(ft, p["receivedLeaderMs"].asInt(), sid);
        } else if (name == "Ping") {
            got = encodePing(p["caller"].string, p["target"].string);
        } else if (name == "PingAck") {
            got = encodePingAck(ft, p["snDb"].asInt(), p["quality"].asInt());
        } else {
            FAIL("no encoder for " << name);
        }
        CHECK(hexOf(got) == expected(v));
        ++checked;
    }
    CHECK(checked == 65);
}

TEST_CASE("CRC16 accepts each data block only under its own frame type") {
    const Json& cases = encoderCases();
    int checked = 0;
    for (const Json& row : cases["data"].array) {
        const auto want = expected(row);
        if (!want) continue;
        const auto ft = u8(row["frameType"]);
        const auto p = frameParameters(ft);
        REQUIRE(p.has_value());
        const auto bytes = fromHex(*want);
        const std::size_t dataLen = p->dataLength >= 600 ? 200 : static_cast<std::size_t>(p->dataLength);
        const std::span<const std::uint8_t> block(bytes.data() + 2, dataLen + 3);
        CAPTURE(*want);
        CHECK(checkCrc16FrameType(block, ft));
        CHECK_FALSE(checkCrc16FrameType(block, static_cast<std::uint8_t>(ft ^ 1)));
        ++checked;
    }
    CHECK(checked > 300);
}

TEST_CASE("Data frame encoders match upstream on partial, full and oversized payloads") {
    for (const Json& row : encoderCases()["data"].array) {
        const auto ft = u8(row["frameType"]);
        const auto payload = fromHex(row["payloadHex"].string);
        CAPTURE(frameName(ft));
        CAPTURE(payload.size());
        CAPTURE(row["sessionId"].asInt());
        CHECK(hexOf(encodeDataFrame(ft, payload, u8(row["sessionId"]))) == expected(row));
    }
}

TEST_CASE("Control, ACK, NAK, ConAck and PingAck encoders match upstream") {
    const Json& cases = encoderCases();
    for (const Json& row : cases["control"].array) {
        CAPTURE(row["frameType"].asInt());
        CHECK(hexOf(encodeControl(u8(row["frameType"]), u8(row["sessionId"]))) == expected(row));
    }
    for (const Json& row : cases["dataAck"].array) {
        CAPTURE(row["quality"].asInt());
        CHECK(hexOf(encodeDataAck(row["quality"].asInt(), u8(row["sessionId"]))) == expected(row));
    }
    for (const Json& row : cases["dataNak"].array) {
        CAPTURE(row["quality"].asInt());
        CHECK(hexOf(encodeDataNak(row["quality"].asInt(), u8(row["sessionId"]))) == expected(row));
    }
    for (const Json& row : cases["conAck"].array) {
        CAPTURE(row["frameType"].asInt());
        CAPTURE(row["receivedLeaderMs"].asInt());
        CHECK(hexOf(encodeConAckWithTiming(u8(row["frameType"]), row["receivedLeaderMs"].asInt(),
                                           u8(row["sessionId"]))) == expected(row));
    }
    for (const Json& row : cases["pingAck"].array) {
        CAPTURE(row["frameType"].asInt());
        CAPTURE(row["snDb"].asInt());
        CAPTURE(row["quality"].asInt());
        CHECK(hexOf(encodePingAck(u8(row["frameType"]), row["snDb"].asInt(), row["quality"].asInt())) ==
              expected(row));
    }
}

TEST_CASE("ConReq, Ping and ID encoders match upstream, quirks included") {
    const Json& cases = encoderCases();
    for (const Json& row : cases["conRequest"].array) {
        CAPTURE(row["caller"].string);
        CAPTURE(row["target"].string);
        CAPTURE(row["bandwidth"].string);
        CHECK(hexOf(encodeConRequest(row["caller"].string, row["target"].string, row["bandwidth"].string)) ==
              expected(row));
    }
    for (const Json& row : cases["ping"].array) {
        CAPTURE(row["caller"].string);
        CAPTURE(row["target"].string);
        CHECK(hexOf(encodePing(row["caller"].string, row["target"].string)) == expected(row));
    }
    for (const Json& row : cases["idFrame"].array) {
        CAPTURE(row["callsign"].string);
        CAPTURE(row["gridSquare"].string);
        if (row["gridSquare"].kind == Json::Kind::Null) {
            CHECK_FALSE(expected(row).has_value());  // a Nothing grid: upstream returns Nothing
            continue;
        }
        CHECK(hexOf(encodeIdFrame(row["callsign"].string, row["gridSquare"].string)) == expected(row));
    }
}

TEST_CASE("Callsign and grid packing match upstream") {
    const Json& cases = encoderCases();
    for (const Json& row : cases["callsigns"].array) {
        const std::string& text = row["text"].string;
        CAPTURE(text);
        CHECK(isValidCallsignSyntax(text) == row["valid"].boolean);
        const auto packed = compressCallsign(text);
        CHECK(hexOf(packed) == expected(row, "compressedHex"));
        if (packed) CHECK(decompressCallsign(*packed) == row["decompressed"].string);
    }
    for (const Json& row : cases["grids"].array) {
        const std::string& text = row["text"].string;
        CAPTURE(text);
        const auto packed = compressGridSquare(text);
        CHECK(hexOf(packed) == expected(row, "compressedHex"));
        if (packed) CHECK(decompressGridSquare(*packed) == row["decompressed"].string);
    }
}

TEST_CASE("Reed-Solomon encoder limits") {
    ReedSolomon8 rs;
    const std::vector<std::uint8_t> message(10, 0x55);
    CHECK_FALSE(rs.encode(message).has_value());  // t not set
    rs.setMaxCorrections(0);
    CHECK(rs.maxCorrections() == 0);  // ignored, as upstream
    rs.setMaxCorrections(128);
    CHECK(rs.maxCorrections() == 0);
    rs.setMaxCorrections(2);
    const auto coded = rs.encode(message);
    REQUIRE(coded.has_value());
    CHECK(coded->size() == 14);
    CHECK(std::equal(message.begin(), message.end(), coded->begin()));
    CHECK_FALSE(rs.encode(std::vector<std::uint8_t>(252, 0)).has_value());  // > 255 - 4
    CHECK(rs.encode(std::vector<std::uint8_t>(251, 0)).has_value());
}
