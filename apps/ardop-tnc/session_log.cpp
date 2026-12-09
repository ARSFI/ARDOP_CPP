#include "session_log.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace ardop::tnc {

namespace {

struct UtcParts {
    int year, month, day, hour, minute, second;
};

UtcParts utcParts(std::chrono::system_clock::time_point t) {
    using namespace std::chrono;
    const auto day = floor<days>(t);
    const year_month_day ymd{day};
    const hh_mm_ss hms{floor<seconds>(t - day)};
    return {static_cast<int>(ymd.year()),
            static_cast<int>(static_cast<unsigned>(ymd.month())),
            static_cast<int>(static_cast<unsigned>(ymd.day())),
            static_cast<int>(hms.hours().count()),
            static_cast<int>(hms.minutes().count()),
            static_cast<int>(hms.seconds().count())};
}

}  // namespace

std::string sessionLogVersion(std::string_view version) {
    return std::string(version.substr(0, version.find_first_of("-+")));
}

std::string sessionLogPath(const std::string& dir, std::chrono::system_clock::time_point now) {
    const auto u = utcParts(now);
    char name[48];
    std::snprintf(name, sizeof name, "ARDOP_WinTNC_ARQSession_%04d%02d%02d.log", u.year, u.month, u.day);
    return (std::filesystem::path(dir) / name).string();
}

std::string formatSessionStats(const protocol::SessionStats& block, std::chrono::system_clock::time_point now,
                               std::string_view version) {
    const auto u = utcParts(now);
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%04d-%02d-%02d %02d:%02d:%02d", u.year, u.month, u.day, u.hour, u.minute,
                  u.second);
    const std::string prefix = std::string(stamp) + " [" + sessionLogVersion(version) + "] ";
    std::string out;
    for (const auto& line : block) {
        if (line.timeTag) out += prefix;
        out += line.text;
        out += "\r\n";
    }
    return out;
}

bool appendSessionStats(const std::string& dir, const protocol::SessionStats& block,
                        std::chrono::system_clock::time_point now, std::string_view version) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto path = sessionLogPath(dir, now);
    const bool fresh = !std::filesystem::exists(path, ec) || std::filesystem::file_size(path, ec) == 0;
    std::ofstream file(path, std::ios::binary | std::ios::app);
    if (!file) return false;
    if (fresh) file << "\xEF\xBB\xBF";
    file << formatSessionStats(block, now, version);
    return static_cast<bool>(file.flush());
}

}  // namespace ardop::tnc
