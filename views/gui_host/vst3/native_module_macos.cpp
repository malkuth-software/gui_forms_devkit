#include "native_module.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

using EntryFunction = bool (*)(CFBundleRef bundle);
using ExitFunction = bool (*)();

constexpr CFIndex message_capacity = 512;

// A Core Foundation object this code made; let go of at the end of its scope.
class FoundationObject final {
public:
    explicit FoundationObject(CFTypeRef object) noexcept : object_(object) {}
    ~FoundationObject() {
        if (object_ != nullptr) {
            CFRelease(object_);
        }
    }
    FoundationObject(const FoundationObject&) = delete;
    FoundationObject& operator=(const FoundationObject&) = delete;

private:
    CFTypeRef object_;
};

[[nodiscard]] std::string message_of(CFErrorRef error) {
    if (error == nullptr) {
        return "The system gave no reason.";
    }
    const CFStringRef text = CFErrorCopyDescription(error);
    const FoundationObject text_owner(text);
    std::array<char, message_capacity> bytes{};
    if (text == nullptr || !CFStringGetCString(text, bytes.data(), message_capacity, kCFStringEncodingUTF8)) {
        return "The system gave no readable reason.";
    }
    return std::string(bytes.data());
}

} // namespace

NativeModule::~NativeModule() { close(); }

Outcome NativeModule::open(const std::filesystem::path& bundle) {
    close();
    const std::string name = bundle.string();
    const CFURLRef place = CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault, reinterpret_cast<const UInt8*>(name.data()), static_cast<CFIndex>(name.size()), true);
    const FoundationObject place_owner(place);
    const CFBundleRef opened = place == nullptr ? nullptr : CFBundleCreate(kCFAllocatorDefault, place);
    if (opened == nullptr) {
        return Outcome::refused("It is not a plug-in bundle.");
    }
    CFErrorRef error = nullptr;
    const bool loaded = CFBundleLoadExecutableAndReturnError(opened, &error);
    const FoundationObject error_owner(error);
    handle_ = opened;
    if (!loaded) {
        const std::string message = message_of(error);
        close();
        return Outcome::refused("The system could not load it: " + message);
    }
    const EntryFunction entry = reinterpret_cast<EntryFunction>(find("bundleEntry"));
    if (entry == nullptr || find("bundleExit") == nullptr) {
        close();
        return Outcome::refused("It is not a VST3 plug-in: its entry functions are missing.");
    }
    entered_ = entry(opened);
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
    const CFStringRef function = CFStringCreateWithCString(kCFAllocatorDefault, name, kCFStringEncodingASCII);
    const FoundationObject function_owner(function);
    if (function == nullptr) {
        return nullptr;
    }
    void* const found = CFBundleGetFunctionPointerForName(static_cast<CFBundleRef>(handle_), function);
    return found;
}

// The system decides when the code itself leaves memory: a bundle that holds
// Objective-C classes never does.
void NativeModule::close() noexcept {
    if (handle_ == nullptr) {
        return;
    }
    const ExitFunction leave = reinterpret_cast<ExitFunction>(find("bundleExit"));
    if (entered_ && leave != nullptr) {
        static_cast<void>(leave());
    }
    CFRelease(static_cast<CFBundleRef>(handle_));
    handle_ = nullptr;
    entered_ = false;
}

std::vector<std::filesystem::path> plug_in_folders() {
    std::vector<std::filesystem::path> folders{};
    const char* const home = std::getenv("HOME");
    if (home != nullptr && *home != '\0') {
        folders.push_back(std::filesystem::path(home) / "Library/Audio/Plug-Ins/VST3");
    }
    folders.emplace_back("/Library/Audio/Plug-Ins/VST3");
    folders.emplace_back("/Network/Library/Audio/Plug-Ins/VST3");
    return folders;
}

} // namespace gui_forms::gui_host::vst3
