#include "plug_in_format.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <string_view>
#else
#include <cstdlib>
#endif

#include <filesystem>
#include <vector>

// The folders Steinberg's VST3 documentation names for each system. The
// same walk reads them on all three; only where they are differs.
namespace gui_forms::gui_host::vst3 {
namespace {

#if defined(_WIN32)
[[nodiscard]] std::filesystem::path folder_from(const wchar_t* variable) {
    std::array<wchar_t, 1024> text{};
    const DWORD count = ::GetEnvironmentVariableW(variable, text.data(), static_cast<DWORD>(text.size()));
    if (count == 0U || count >= text.size()) {
        return std::filesystem::path{};
    }
    return std::filesystem::path(std::wstring_view(text.data(), count));
}
#else
[[nodiscard]] std::filesystem::path home_folder() {
    const char* const home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        return std::filesystem::path{};
    }
    return std::filesystem::path(home);
}
#endif

} // namespace

std::vector<std::filesystem::path> plug_in_folders() {
    std::vector<std::filesystem::path> folders{};
#if defined(_WIN32)
    const std::filesystem::path own = folder_from(L"LOCALAPPDATA");
    if (!own.empty()) {
        folders.push_back(own / "Programs" / "Common" / "VST3");
    }
    const std::filesystem::path shared = folder_from(L"CommonProgramFiles");
    if (!shared.empty()) {
        folders.push_back(shared / "VST3");
    }
#elif defined(__APPLE__)
    const std::filesystem::path home = home_folder();
    if (!home.empty()) {
        folders.push_back(home / "Library/Audio/Plug-Ins/VST3");
    }
    folders.emplace_back("/Library/Audio/Plug-Ins/VST3");
    folders.emplace_back("/Network/Library/Audio/Plug-Ins/VST3");
#else
    const std::filesystem::path home = home_folder();
    if (!home.empty()) {
        folders.push_back(home / ".vst3");
    }
    folders.emplace_back("/usr/local/lib64/vst3");
    folders.emplace_back("/usr/local/lib/vst3");
    folders.emplace_back("/usr/lib64/vst3");
    folders.emplace_back("/usr/lib/vst3");
#endif
    return folders;
}

} // namespace gui_forms::gui_host::vst3
