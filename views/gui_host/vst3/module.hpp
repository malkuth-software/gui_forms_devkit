#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../outcome.hpp"
#include "host_objects.hpp"
#include "interfaces.hpp"
#include "native_module.hpp"

namespace gui_forms::gui_host::vst3 {

// A class id as it is kept by this program.
struct ClassId final {
    Steinberg::TUID bytes{};
};

// One audio effect a module says it can make.
struct ModuleClass final {
    ClassId id{};
    std::string name{};
    std::string vendor{};
};

// A loaded plug-in file and its factory. Every object made from it shares it,
// so it is unloaded when the last of them has ended, and never before. An
// object that was given up is never ended, and so keeps it for the life of
// the program. UI thread.
class Module final {
public:
    Module() = default;
    ~Module();
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;

    [[nodiscard]] Outcome open(const std::filesystem::path& bundle);
    // The audio effects it holds, instruments left out.
    [[nodiscard]] std::vector<ModuleClass> effects() const;
    // A new object of a class as `Interface`; empty when the module refuses.
    template <class Interface>
    [[nodiscard]] Held<Interface> make(const ClassId& id, const Steinberg::TUID& interface_id) const noexcept {
        void* made = nullptr;
        if ((*factory_).createInstance(id.bytes, interface_id, &made) != Steinberg::kResultOk || made == nullptr) {
            return Held<Interface>{};
        }
        Held<Interface> held = Held<Interface>::adopt(static_cast<Interface*>(made));
        return held;
    }
    // What its objects are initialised with.
    [[nodiscard]] HostContext& context() & noexcept { return context_; }
    HostContext& context() && = delete;

    // Code of this module crashed or hung: none of it is called again.
    void give_up() noexcept { given_up_ = true; }
    [[nodiscard]] bool given_up() const noexcept { return given_up_; }

private:
    // In this order: the plug-in may call the context until it is unloaded,
    // and the factory is code of the loaded file.
    HostContext context_{};
    NativeModule native_{};
    Held<Steinberg::IPluginFactory> factory_{};
    bool given_up_{};
};

} // namespace gui_forms::gui_host::vst3
