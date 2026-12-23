#include "native_module.hpp"

#include <dlfcn.h>
#include <sys/utsname.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

using EntryFunction = bool (*)(void* library);
using ExitFunction = bool (*)();

// The folder of a bundle that is for this machine: "x86_64-linux".
[[nodiscard]] std::string machine_folder() {
    utsname names{};
    if (::uname(&names) != 0) {
        return std::string{};
    }
    return std::string(names.machine) + "-linux";
}

[[nodiscard]] std::string loader_message() {
    const char* const text = ::dlerror();
    if (text == nullptr) {
        return "The system gave no reason.";
    }
    return std::string(text);
}

} // namespace

NativeModule::~NativeModule() { close(); }

Outcome NativeModule::open(const std::filesystem::path& bundle) {
    close();
    const std::string machine = machine_folder();
    std::filesystem::path library = bundle / "Contents" / machine / bundle.stem();
    library += ".so";
    std::error_code error{};
    if (machine.empty() || !std::filesystem::is_regular_file(library, error)) {
        return Outcome::refused("It holds no plug-in for this machine (" + machine + ").");
    }
    handle_ = ::dlopen(library.c_str(), RTLD_LAZY | RTLD_LOCAL);
    if (handle_ == nullptr) {
        return Outcome::refused("The system could not load it: " + loader_message());
    }
    const EntryFunction entry = reinterpret_cast<EntryFunction>(find("ModuleEntry"));
    if (entry == nullptr || find("ModuleExit") == nullptr) {
        close();
        return Outcome::refused("It is not a VST3 plug-in: its entry functions are missing.");
    }
    entered_ = entry(handle_);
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
    void* const found = ::dlsym(handle_, name);
    return found;
}

void NativeModule::close() noexcept {
    if (handle_ == nullptr) {
        return;
    }
    const ExitFunction leave = reinterpret_cast<ExitFunction>(find("ModuleExit"));
    if (entered_ && leave != nullptr) {
        static_cast<void>(leave());
    }
    static_cast<void>(::dlclose(handle_));
    handle_ = nullptr;
    entered_ = false;
}

std::vector<std::filesystem::path> plug_in_folders() {
    std::vector<std::filesystem::path> folders{};
    const char* const home = std::getenv("HOME");
    if (home != nullptr && *home != '\0') {
        folders.push_back(std::filesystem::path(home) / ".vst3");
    }
    folders.emplace_back("/usr/local/lib64/vst3");
    folders.emplace_back("/usr/local/lib/vst3");
    folders.emplace_back("/usr/lib64/vst3");
    folders.emplace_back("/usr/lib/vst3");
    return folders;
}

} // namespace gui_forms::gui_host::vst3
