#include "native_module.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

using EntryFunction = bool(__stdcall*)();
using ExitFunction = bool(__stdcall*)();

// The folders of a bundle whose code this process can load, best first.
#if defined(_M_ARM64EC)
constexpr std::array<std::string_view, 3> machine_folders{"arm64ec-win", "arm64x-win", "x86_64-win"};
#elif defined(_M_ARM64) || defined(__aarch64__)
constexpr std::array<std::string_view, 2> machine_folders{"arm64-win", "arm64x-win"};
#elif defined(_M_X64) || defined(__x86_64__)
constexpr std::array<std::string_view, 1> machine_folders{"x86_64-win"};
#else
constexpr std::array<std::string_view, 1> machine_folders{"x86-win"};
#endif

// Keeps the system from showing a dialog of its own when a plug-in needs a
// library that is not there; the refusal says it instead.
class QuietLoading final {
public:
    QuietLoading() noexcept { static_cast<void>(::SetThreadErrorMode(SEM_FAILCRITICALERRORS, &before_)); }
    ~QuietLoading() { static_cast<void>(::SetThreadErrorMode(before_, nullptr)); }
    QuietLoading(const QuietLoading&) = delete;
    QuietLoading& operator=(const QuietLoading&) = delete;

private:
    DWORD before_{};
};

// The library to load: inside a bundle, or the older single file itself.
// Empty when a bundle has none for this machine.
[[nodiscard]] std::filesystem::path library_of(const std::filesystem::path& bundle) {
    std::error_code error{};
    if (std::filesystem::is_regular_file(bundle, error)) {
        return bundle;
    }
    for (const std::string_view folder : machine_folders) {
        std::filesystem::path library = bundle / "Contents" / folder / bundle.filename();
        if (std::filesystem::is_regular_file(library, error)) {
            return library;
        }
    }
    return std::filesystem::path{};
}

[[nodiscard]] std::filesystem::path folder_from(const wchar_t* variable) {
    std::array<wchar_t, 1024> text{};
    const DWORD count = ::GetEnvironmentVariableW(variable, text.data(), static_cast<DWORD>(text.size()));
    if (count == 0U || count >= text.size()) {
        return std::filesystem::path{};
    }
    return std::filesystem::path(std::wstring_view(text.data(), count));
}

} // namespace

NativeModule::~NativeModule() { close(); }

Outcome NativeModule::open(const std::filesystem::path& bundle) {
    close();
    std::filesystem::path library = library_of(bundle);
    if (library.empty()) {
        return Outcome::refused("It holds no plug-in for this machine (" + std::string(machine_folders[0]) + ").");
    }
    library.make_preferred();
    {
        const QuietLoading quiet{};
        // The plug-in's own folder comes first when its libraries are found.
        handle_ = ::LoadLibraryExW(library.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    }
    if (handle_ == nullptr) {
        const DWORD error = ::GetLastError();
        return Outcome::refused("The system could not load it (error " + std::to_string(error) + ").");
    }
    // Both functions are optional on Windows.
    const EntryFunction entry = reinterpret_cast<EntryFunction>(find("InitDll"));
    entered_ = entry == nullptr || entry();
    if (!entered_) {
        close();
        return Outcome::refused("The plug-in refused to start.");
    }
    return Outcome::done();
}

void* NativeModule::find(const char* name) const noexcept {
    if (handle_ == nullptr) {
        return nullptr;
    }
    void* const found = reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(handle_), name));
    return found;
}

void NativeModule::close() noexcept {
    if (handle_ == nullptr) {
        return;
    }
    const ExitFunction leave = reinterpret_cast<ExitFunction>(find("ExitDll"));
    if (entered_ && leave != nullptr) {
        static_cast<void>(leave());
    }
    static_cast<void>(::FreeLibrary(static_cast<HMODULE>(handle_)));
    handle_ = nullptr;
    entered_ = false;
}

std::vector<std::filesystem::path> plug_in_folders() {
    std::vector<std::filesystem::path> folders{};
    const std::filesystem::path own = folder_from(L"LOCALAPPDATA");
    if (!own.empty()) {
        folders.push_back(own / "Programs" / "Common" / "VST3");
    }
    const std::filesystem::path shared = folder_from(L"CommonProgramFiles");
    if (!shared.empty()) {
        folders.push_back(shared / "VST3");
    }
    return folders;
}

} // namespace gui_forms::gui_host::vst3
