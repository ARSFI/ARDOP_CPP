#include "ardop/rig/serial_port.hpp"

#include <cctype>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#endif

namespace ardop::rig {

bool isSerialPortName(std::string_view name) noexcept {
#ifdef _WIN32
    return name.starts_with("COM");
#else
    return name.starts_with("COM") || name.starts_with("/");
#endif
}

#ifdef _WIN32

std::string resolveSerialPortName(std::string_view name) {
    if (name.starts_with("\\\\.\\")) return std::string(name);
    return "\\\\.\\" + std::string(name);
}

namespace {

std::string lastErrorText() {
    const DWORD code = GetLastError();
    char* text = nullptr;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   code, 0, reinterpret_cast<LPSTR>(&text), 0, nullptr);
    std::string out = text ? text : "error " + std::to_string(code);
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
}

class WinSerialPort final : public SerialPort {
public:
    explicit WinSerialPort(HANDLE h) : h_(h) {}
    ~WinSerialPort() override { CloseHandle(h_); }
    WinSerialPort(const WinSerialPort&) = delete;
    WinSerialPort& operator=(const WinSerialPort&) = delete;
    bool setDtr(bool on) override { return EscapeCommFunction(h_, on ? SETDTR : CLRDTR) != 0; }
    bool setRts(bool on) override { return EscapeCommFunction(h_, on ? SETRTS : CLRRTS) != 0; }

private:
    HANDLE h_;
};

}  // namespace

std::unique_ptr<SerialPort> openSerialPort(const std::string& name, const SerialSettings& settings,
                                           std::string& error) {
    const auto path = resolveSerialPortName(name);
    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        error = lastErrorText();
        return nullptr;
    }
    DCB dcb{};
    dcb.DCBlength = sizeof dcb;
    if (!GetCommState(h, &dcb)) {
        error = lastErrorText();
        CloseHandle(h);
        return nullptr;
    }
    dcb.BaudRate = static_cast<DWORD>(settings.baud);
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = settings.stopBits == 2 ? TWOSTOPBITS : ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fDtrControl = settings.dtr ? DTR_CONTROL_ENABLE : DTR_CONTROL_DISABLE;
    dcb.fRtsControl = settings.rts ? RTS_CONTROL_ENABLE : RTS_CONTROL_DISABLE;
    if (!SetCommState(h, &dcb)) {
        error = lastErrorText();
        CloseHandle(h);
        return nullptr;
    }
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);  // DiscardInBuffer / DiscardOutBuffer
    return std::make_unique<WinSerialPort>(h);
}

#else

namespace {

bool equalIgnoringCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

}  // namespace

std::string resolveSerialPortName(std::string_view name) {
    std::string path(name);
    struct stat st{};
    if (!name.starts_with("/") || ::stat(path.c_str(), &st) == 0) return path;
    // Walk the path, spelling each part as its directory entry does when
    // only the case differs (on a case-insensitive volume "/DEV" exists,
    // but the device directory under it may not be).
    std::string out;
    std::size_t pos = 1;
    while (pos <= name.size()) {
        const auto slash = name.find('/', pos);
        const auto part = name.substr(pos, slash == std::string_view::npos ? std::string_view::npos : slash - pos);
        const auto dir = out.empty() ? std::string("/") : out;
        std::string entry(part);
        if (DIR* d = part.empty() ? nullptr : ::opendir(dir.c_str())) {
            bool exact = false;
            while (const dirent* e = ::readdir(d)) {
                if (part == e->d_name) {
                    exact = true;
                    break;
                }
                if (entry == part && equalIgnoringCase(e->d_name, part)) entry = e->d_name;
            }
            if (exact) entry = part;
            ::closedir(d);
        }
        std::string next = out + "/" + entry;
        out = std::move(next);
        if (slash == std::string_view::npos) break;
        pos = slash + 1;
    }
    return out;
}

namespace {

std::string errnoText(int code) { return std::strerror(code); }

bool speedFor(int baud, speed_t& speed) {
    switch (baud) {
        case 1200: speed = B1200; return true;
        case 2400: speed = B2400; return true;
        case 4800: speed = B4800; return true;
        case 9600: speed = B9600; return true;
        case 19200: speed = B19200; return true;
        case 38400: speed = B38400; return true;
        case 57600: speed = B57600; return true;
        case 115200: speed = B115200; return true;
        default: return false;
    }
}

class PosixSerialPort final : public SerialPort {
public:
    explicit PosixSerialPort(int fd) : fd_(fd) {}
    ~PosixSerialPort() override { ::close(fd_); }
    PosixSerialPort(const PosixSerialPort&) = delete;
    PosixSerialPort& operator=(const PosixSerialPort&) = delete;
    bool setDtr(bool on) override { return line(TIOCM_DTR, on); }
    bool setRts(bool on) override { return line(TIOCM_RTS, on); }

private:
    bool line(int bit, bool on) const { return ::ioctl(fd_, on ? TIOCMBIS : TIOCMBIC, &bit) == 0; }
    int fd_;
};

}  // namespace

std::unique_ptr<SerialPort> openSerialPort(const std::string& name, const SerialSettings& settings,
                                           std::string& error) {
    if (!name.starts_with("/")) {
        error = name + " is not a device path (use e.g. /dev/ttyUSB0)";
        return nullptr;
    }
    speed_t speed{};
    if (!speedFor(settings.baud, speed)) {
        error = "unsupported baud rate " + std::to_string(settings.baud);
        return nullptr;
    }
    const auto path = resolveSerialPortName(name);
    // Non-blocking so a port waiting for carrier does not hang the open.
    const int fd = ::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        error = path + ": " + errnoText(errno);
        return nullptr;
    }
    auto port = std::make_unique<PosixSerialPort>(fd);
    termios tio{};
    if (::tcgetattr(fd, &tio) != 0) {
        error = path + ": not a serial port (" + errnoText(errno) + ")";
        return nullptr;
    }
    ::cfmakeraw(&tio);
    tio.c_cflag |= CLOCAL | CREAD | HUPCL;  // HUPCL: the lines drop (unkey) on close
    tio.c_cflag &= ~static_cast<tcflag_t>(CRTSCTS | PARENB | CSTOPB | CSIZE);
    tio.c_cflag |= CS8;
    if (settings.stopBits == 2) tio.c_cflag |= CSTOPB;
    tio.c_iflag &= ~static_cast<tcflag_t>(IXON | IXOFF | IXANY);
    ::cfsetispeed(&tio, speed);
    ::cfsetospeed(&tio, speed);
    if (::tcsetattr(fd, TCSANOW, &tio) != 0) {
        error = path + ": " + errnoText(errno);
        return nullptr;
    }
    ::tcflush(fd, TCIOFLUSH);  // DiscardInBuffer / DiscardOutBuffer
    // Opening raises DTR and RTS; set them as asked.  A device without
    // modem lines (a pseudo-terminal) refuses: that shows when keying.
    port->setDtr(settings.dtr);
    port->setRts(settings.rts);
    return port;
}

#endif

}  // namespace ardop::rig
