#include "debug_log.hpp"

#include <cstdio>
#include <filesystem>
#include <system_error>

namespace ardop::tnc {

std::string debugLogPath(const std::string& dir, std::chrono::system_clock::time_point now) {
    using namespace std::chrono;
    const year_month_day ymd{floor<days>(now)};
    char name[48];
    std::snprintf(name, sizeof name, "ARDOP_WinTNC_Debug_%04d%02u%02u.log", static_cast<int>(ymd.year()),
                  static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()));
    return (std::filesystem::path(dir) / name).string();
}

std::string formatDebugLine(std::string_view text, std::chrono::system_clock::time_point now,
                            std::string_view product) {
    using namespace std::chrono;
    if (text.empty()) return "\r\n[" + std::string(product) + "]\r\n";
    const auto day = floor<days>(now);
    const hh_mm_ss hms{floor<milliseconds>(now - day)};
    char stamp[24];
    std::snprintf(stamp, sizeof stamp, " %02d:%02d:%02d.%03d ", static_cast<int>(hms.hours().count()),
                  static_cast<int>(hms.minutes().count()), static_cast<int>(hms.seconds().count()),
                  static_cast<int>(hms.subseconds().count()));
    std::string line(stamp);
    line.append(text);
    line += "\r\n";
    return line;
}

bool DebugLog::write(std::string_view text, std::chrono::system_clock::time_point now) {
    if (dir_.empty()) return false;
    const auto wanted = debugLogPath(dir_, now);
    if (wanted != path_ || !file_.is_open()) {
        file_.close();
        path_ = wanted;
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        const bool fresh =
            !std::filesystem::exists(wanted, ec) || std::filesystem::file_size(wanted, ec) == 0;
        file_.open(std::filesystem::path(wanted), std::ios::binary | std::ios::app);
        if (!file_) return false;
        if (fresh) file_ << "\xEF\xBB\xBF";
    }
    file_ << formatDebugLine(text, now, product_);
    return static_cast<bool>(file_.flush());
}

}  // namespace ardop::tnc
