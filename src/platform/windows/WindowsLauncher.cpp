#include "application/Application.hpp"
#include <windows.h>
#include <system_error>
#include <vector>

namespace nova {
static std::filesystem::path executable_path() {
    std::vector<wchar_t> path(512);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (!length)
            throw std::system_error(GetLastError(), std::system_category(), "GetModuleFileNameW");
        if (length < path.size())
            return std::filesystem::path(path.begin(), path.begin() + length);
        path.resize(path.size() * 2);
    }
}

std::filesystem::path installation_directory() {
    return executable_path().parent_path();
}

int launch_library(const std::filesystem::path& home) {
    const auto launcher = home / L"NovaPS3.exe";
    if (!std::filesystem::is_regular_file(launcher))
        throw std::runtime_error("NovaPS3.exe is missing beside nova.exe. Run build-native.ps1 or use --help.");
    if (std::filesystem::equivalent(launcher, executable_path()))
        throw std::runtime_error("NovaPS3.exe points to the console executable.");
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    std::wstring command = L"\"" + launcher.native() + L"\"";
    if (!CreateProcessW(launcher.c_str(), command.data(), nullptr, nullptr, FALSE,
                        0, nullptr, home.c_str(), &startup, &child))
        throw std::system_error(GetLastError(), std::system_category(), "Cannot open NovaPS3.exe");
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return 0;
}
}
