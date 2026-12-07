// Minimal JSON reader for the vector sidecars (docs/VECTORS.md).  Test
// support only: it accepts standard JSON and nothing clever (\u escapes are
// kept only for ASCII).
#pragma once

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ardop::test {

struct Json {
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Json> array;
    // Object members as parallel vectors: std::pair<std::string, Json> would
    // need Json complete here (libstdc++ checks).
    std::vector<std::string> keys;
    std::vector<Json> values;

    [[nodiscard]] const Json* find(std::string_view key) const {
        for (std::size_t i = 0; i < keys.size(); ++i)
            if (keys[i] == key) return &values[i];
        return nullptr;
    }
    [[nodiscard]] const Json& operator[](std::string_view key) const {
        if (const Json* v = find(key)) return *v;
        throw std::out_of_range("JSON key not found: " + std::string(key));
    }
    [[nodiscard]] int asInt() const { return static_cast<int>(number); }

    static Json parse(std::string_view text) {
        Parser p{text, 0};
        Json v = p.value();
        p.skipSpace();
        if (p.pos != text.size()) throw std::runtime_error("trailing data after JSON value");
        return v;
    }

private:
    struct Parser {
        std::string_view s;
        std::size_t pos;

        void skipSpace() {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) ++pos;
        }
        char peek() {
            skipSpace();
            if (pos >= s.size()) throw std::runtime_error("unexpected end of JSON");
            return s[pos];
        }
        void expect(char c) {
            if (peek() != c) throw std::runtime_error(std::string("expected '") + c + "' in JSON");
            ++pos;
        }
        bool consume(std::string_view word) {
            if (s.substr(pos, word.size()) != word) return false;
            pos += word.size();
            return true;
        }
        std::string str() {
            expect('"');
            std::string out;
            while (pos < s.size() && s[pos] != '"') {
                char c = s[pos++];
                if (c == '\\' && pos < s.size()) {
                    const char e = s[pos++];
                    switch (e) {
                        case 'n': c = '\n'; break;
                        case 't': c = '\t'; break;
                        case 'r': c = '\r'; break;
                        case 'b': c = '\b'; break;
                        case 'f': c = '\f'; break;
                        case 'u': {
                            const auto code = std::strtoul(std::string(s.substr(pos, 4)).c_str(), nullptr, 16);
                            pos += 4;
                            c = code < 0x80 ? static_cast<char>(code) : '?';
                            break;
                        }
                        default: c = e; break;  // \" \\ \/
                    }
                }
                out.push_back(c);
            }
            expect('"');
            return out;
        }
        Json value() {
            Json v;
            const char c = peek();
            if (c == '{') {
                v.kind = Kind::Object;
                ++pos;
                if (peek() == '}') { ++pos; return v; }
                for (;;) {
                    std::string key = str();
                    expect(':');
                    v.keys.push_back(std::move(key));
                    v.values.push_back(value());
                    if (peek() == ',') { ++pos; continue; }
                    expect('}');
                    return v;
                }
            }
            if (c == '[') {
                v.kind = Kind::Array;
                ++pos;
                if (peek() == ']') { ++pos; return v; }
                for (;;) {
                    v.array.push_back(value());
                    if (peek() == ',') { ++pos; continue; }
                    expect(']');
                    return v;
                }
            }
            if (c == '"') {
                v.kind = Kind::String;
                v.string = str();
                return v;
            }
            if (consume("true")) { v.kind = Kind::Bool; v.boolean = true; return v; }
            if (consume("false")) { v.kind = Kind::Bool; return v; }
            if (consume("null")) return v;
            const std::string rest(s.substr(pos, 64));
            char* end = nullptr;
            v.number = std::strtod(rest.c_str(), &end);
            if (end == rest.c_str()) throw std::runtime_error("bad JSON value");
            v.kind = Kind::Number;
            pos += static_cast<std::size_t>(end - rest.c_str());
            return v;
        }
    };
};

/// "0BF4" -> {0x0B, 0xF4}.
inline std::vector<std::uint8_t> fromHex(std::string_view hex) {
    std::vector<std::uint8_t> out;
    out.reserve(hex.size() / 2);
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2)
        out.push_back(static_cast<std::uint8_t>(std::strtoul(std::string(hex.substr(i, 2)).c_str(), nullptr, 16)));
    return out;
}

inline std::string toHex(const std::vector<std::uint8_t>& bytes) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(2 * bytes.size());
    for (const std::uint8_t b : bytes) {
        out.push_back(digits[b >> 4]);
        out.push_back(digits[b & 0x0F]);
    }
    return out;
}

}  // namespace ardop::test
