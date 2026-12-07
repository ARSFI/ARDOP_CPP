// ARDOP_Win.exe: stands in for ARDOP_Win in a Winlink Express install and
// starts ardop-cpp there (launcher.hpp).  It waits for the program and
// returns its exit code; the program is in a job object that ends it when
// the launcher ends, however Winlink Express stops the launcher.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "launcher.hpp"

namespace {

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

int fail(const std::wstring& text) {
    MessageBoxW(nullptr, text.c_str(), L"ARDOP_CPP launcher", MB_OK | MB_ICONERROR);
    return 1;
}

std::wstring lastError() {
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   GetLastError(), 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::wstring s = text ? text : L"";
    LocalFree(text);
    return s;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    namespace fs = std::filesystem;
    std::vector<wchar_t> self(32768);
    const DWORD length = GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
    if (length == 0 || length >= self.size()) return fail(L"Cannot find the launcher's own folder.");
    const fs::path folder = fs::path(std::wstring(self.data(), length)).parent_path();

    // The program: as ardop-cpp.target names it, else ardop-gui.exe here.
    fs::path program = folder / ardop::launcher::kDefaultTarget;
    if (std::ifstream file(folder / ardop::launcher::kTargetFileName, std::ios::binary); file) {
        std::ostringstream text;
        text << file.rdbuf();
        if (const auto named = ardop::launcher::targetFromFile(text.str()); !named.empty()) {
            program = fs::path(wide(named));
            if (program.is_relative()) program = folder / program;
        }
    }
    std::error_code ec;
    if (!fs::is_regular_file(program, ec))
        return fail(L"Cannot find the ARDOP_CPP program:\n" + program.wstring() + L"\n\nInstall ARDOP_CPP, or name it in " +
                    (folder / ardop::launcher::kTargetFileName).wstring() + L".");

    std::wstring commandLine = wide(ardop::launcher::programCommandLine(
        utf8(program.wstring()), utf8(folder.wstring()), ardop::launcher::argumentsAfterProgram(utf8(GetCommandLineW()))));

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return fail(L"Cannot create a job object: " + lastError());
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);

    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    GetStartupInfoW(&startup);  // the window state Winlink Express asked for
    startup.lpReserved = nullptr;
    startup.cbReserved2 = 0;  // the C runtime's inherited handles: none are passed
    startup.lpReserved2 = nullptr;
    startup.dwFlags &= ~static_cast<DWORD>(STARTF_USESTDHANDLES);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        nullptr, &startup, &child))
        return fail(L"Cannot start " + program.wstring() + L": " + lastError());
    // If this fails the program still runs; it just outlives a killed launcher.
    (void)AssignProcessToJobObject(job, child.hProcess);
    ResumeThread(child.hThread);
    CloseHandle(child.hThread);
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hProcess);
    CloseHandle(job);
    return static_cast<int>(code);
}
