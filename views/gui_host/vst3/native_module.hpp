#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "../outcome.hpp"

// A VST3 bundle as the system loads it: one implementation for each of
// Windows, macOS and Linux (native_module_*.cpp). UI thread.
namespace gui_forms::gui_host::vst3 {

class NativeModule final {
public:
    NativeModule() = default;
    // Closes it.
    ~NativeModule();
    NativeModule(const NativeModule&) = delete;
    NativeModule& operator=(const NativeModule&) = delete;

    // Loads the part of `bundle` that is for this system and calls its entry
    // function. A refusal leaves nothing loaded.
    [[nodiscard]] Outcome open(const std::filesystem::path& bundle);
    // A function the module exports; null when it has none of that name.
    [[nodiscard]] void* find(const char* name) const noexcept;
    // Calls the exit function, if the entry function succeeded, and unloads.
    // Nothing the module made may be alive.
    void close() noexcept;

private:
    // The system's handle: HMODULE, CFBundleRef, or what dlopen gave.
    void* handle_{};
    bool entered_{};
};

// Where this system keeps its VST3 plug-ins, a person's own folder first.
[[nodiscard]] std::vector<std::filesystem::path> plug_in_folders();

} // namespace gui_forms::gui_host::vst3
