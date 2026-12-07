#include "ini_file.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <locale>
#include <sstream>

#include "ardop/core/vb.hpp"

namespace ardop::tnc {

namespace {

std::string_view trim(std::string_view s) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::optional<double> number(std::string_view text) {
    text = trim(text);
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    if (text.empty()) return std::nullopt;
    // A decimal number only (no exponent, hex, inf or nan); parsed in the
    // classic locale (from_chars on double needs macOS 26).
    if (text.find_first_not_of("+-.0123456789") != std::string_view::npos) return std::nullopt;
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    if (in.fail() || in.peek() != std::char_traits<char>::eof() || !std::isfinite(v)) return std::nullopt;
    return v;
}

}  // namespace

std::optional<int> vbInteger(std::string_view text) {
    const auto v = number(text);
    if (!v) return std::nullopt;
    const double r = vb::round(*v);
    if (r < std::numeric_limits<int>::min() || r > std::numeric_limits<int>::max()) return std::nullopt;  // OverflowException
    return static_cast<int>(r);
}

std::optional<bool> vbBoolean(std::string_view text) {
    const auto u = upper(trim(text));
    if (u == "TRUE") return true;
    if (u == "FALSE") return false;
    if (const auto v = number(text)) return *v != 0;
    return std::nullopt;
}

IniFile::IniFile(std::string_view text) {
    std::istringstream lines{std::string(text)};
    Section* current = nullptr;
    for (std::string raw; std::getline(lines, raw);) {
        const auto line = trim(raw);
        if (line.starts_with('[') && line.ends_with(']')) {
            std::string name(line);
            std::erase(name, '[');
            std::erase(name, ']');
            const auto it = std::ranges::find(sections_, name, &Section::name);
            current = it != sections_.end() ? &*it : &sections_.emplace_back(Section{name, {}});
            continue;
        }
        if (std::ranges::count(line, '=') != 1 || current == nullptr) continue;  // Split("="c).Length = 2
        const auto eq = line.find('=');
        const std::string key(trim(line.substr(0, eq)));
        if (key.empty()) continue;
        // Dictionary.Add throws on a repeated key; the first one stands.
        if (std::ranges::find(current->records, key, &std::pair<std::string, std::string>::first) !=
            current->records.end())
            continue;
        current->records.emplace_back(key, std::string(trim(line.substr(eq + 1))));
    }
}

bool IniFile::load(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        *this = IniFile();
        return true;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream text;
    text << file.rdbuf();
    *this = IniFile(text.str());
    return true;
}

bool IniFile::save(const std::string& path) const {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file << text();
    return static_cast<bool>(file.flush());
}

std::string IniFile::text() const {
    std::string out;
    for (const auto& s : sections_) {
        out += "\r\n[" + s.name + "]\r\n";  // AppendLine(vbCrLf & "[" & name & "]")
        for (const auto& [key, value] : s.records) out += key + "=" + value + "\r\n";
    }
    return out;
}

const IniFile::Section* IniFile::find(std::string_view name) const {
    const auto it = std::ranges::find(sections_, name, &Section::name);
    return it != sections_.end() ? &*it : nullptr;
}

std::optional<std::string> IniFile::record(std::string_view section, std::string_view key) const {
    const auto* s = find(section);
    if (s == nullptr) return std::nullopt;
    const auto it = std::ranges::find(s->records, key, &std::pair<std::string, std::string>::first);
    if (it == s->records.end() || it->second.empty()) return std::nullopt;
    return it->second;
}

std::string IniFile::getString(std::string_view section, std::string_view key, std::string_view fallback) const {
    return record(section, key).value_or(std::string(fallback));
}

int IniFile::getInteger(std::string_view section, std::string_view key, int fallback) const {
    const auto r = record(section, key);
    return r ? vbInteger(*r).value_or(fallback) : fallback;
}

bool IniFile::getBoolean(std::string_view section, std::string_view key, bool fallback) const {
    const auto r = record(section, key);
    return r ? vbBoolean(*r).value_or(fallback) : fallback;
}

void IniFile::writeString(std::string_view section, std::string_view key, std::string_view value) {
    auto it = std::ranges::find(sections_, section, &Section::name);
    if (it == sections_.end()) it = sections_.insert(sections_.end(), Section{std::string(section), {}});
    auto& records = it->records;
    const auto r = std::ranges::find(records, key, &std::pair<std::string, std::string>::first);
    if (r != records.end())
        r->second = value;  // Remove then Add reuses the freed entry: the order holds
    else
        records.emplace_back(std::string(key), std::string(value));
}

void IniFile::writeInteger(std::string_view section, std::string_view key, int value) {
    writeString(section, key, std::to_string(value));
}

void IniFile::writeBoolean(std::string_view section, std::string_view key, bool value) {
    writeString(section, key, value ? "True" : "False");
}

}  // namespace ardop::tnc
