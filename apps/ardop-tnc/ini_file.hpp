// ARDOP_Win 1.0.2.9's INIFile: sections of key=value records, read whole
// and written back whole (Flush), so a setting the TNC writes keeps every
// other line the file had (as records: blank lines and comments go).
//
// Reading follows INIFile.Load: a line "[name]" opens a section; any other
// line splitting on '=' into exactly two parts is a record, trimmed.  Lines
// before the first section and repeated sections, which upstream fails on,
// are kept apart here: the former are dropped, the latter merge.  GetRecord
// treats an empty value as missing (the default wins).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ardop::tnc {

class IniFile {
public:
    IniFile() = default;
    /// INIFile.Load from text.
    explicit IniFile(std::string_view text);

    /// Read the file (none: empty, true).  False if it exists but cannot be read.
    bool load(const std::string& path);
    /// INIFile.Flush: rewrite the whole file.  False on a write error.
    bool save(const std::string& path) const;
    /// Flush's text: "\r\n[section]\r\n" then "key=value\r\n" per record, in
    /// the order they were first read or written (CRLF on every platform).
    [[nodiscard]] std::string text() const;

    /// GetRecord: the value, or nullopt when the key is missing or empty.
    [[nodiscard]] std::optional<std::string> record(std::string_view section, std::string_view key) const;
    [[nodiscard]] std::string getString(std::string_view section, std::string_view key, std::string_view fallback) const;
    /// GetInteger: CInt of the value (a number, rounded to even), else the default.
    [[nodiscard]] int getInteger(std::string_view section, std::string_view key, int fallback) const;
    /// CBool of the value ("True"/"False" in any case, or a number: non-zero
    /// is True), else the default.
    [[nodiscard]] bool getBoolean(std::string_view section, std::string_view key, bool fallback) const;

    /// WriteRecord: replace the value in place, or add the record (and the
    /// section) at the end.
    void writeString(std::string_view section, std::string_view key, std::string_view value);
    void writeInteger(std::string_view section, std::string_view key, int value);
    /// Boolean.ToString: "True" / "False".
    void writeBoolean(std::string_view section, std::string_view key, bool value);

private:
    struct Section {
        std::string name;
        std::vector<std::pair<std::string, std::string>> records;
    };
    [[nodiscard]] const Section* find(std::string_view name) const;
    std::vector<Section> sections_;
};

/// Conversions.ToInteger on a string: a decimal number, trimmed, rounded to
/// even; nullopt if it is not one or does not fit.
[[nodiscard]] std::optional<int> vbInteger(std::string_view text);
/// Conversions.ToBoolean on a string.
[[nodiscard]] std::optional<bool> vbBoolean(std::string_view text);

}  // namespace ardop::tnc
