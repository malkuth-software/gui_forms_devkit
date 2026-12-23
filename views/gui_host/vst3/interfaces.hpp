#pragma once

#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/gui/iplugview.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivsthostapplication.h>
#include <pluginterfaces/vst/ivstmessage.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <utility>

// Steinberg's interfaces, used as headers only: an interface's id is taken
// from its header constant, so none of Steinberg's sources is compiled.
// Nothing outside this folder includes this file.
namespace gui_forms::gui_host::vst3 {

inline constexpr std::size_t id_bytes = 16U;

[[nodiscard]] inline bool same_id(const char* left, const char* right) noexcept {
    const bool same = std::memcmp(left, right, id_bytes) == 0;
    return same;
}

// One counted reference to an object of a plug-in.
template <class Interface>
class Held final {
public:
    Held() noexcept = default;
    ~Held() { static_cast<void>(let_go()); }
    Held(Held&& other) noexcept : object_(std::exchange(other.object_, nullptr)) {}
    Held& operator=(Held&& other) noexcept {
        if (this != &other) {
            static_cast<void>(let_go());
            object_ = std::exchange(other.object_, nullptr);
        }
        return *this;
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

    // Takes over a reference that is already counted; null holds nothing.
    [[nodiscard]] static Held adopt(Interface* counted) noexcept {
        Held held{};
        held.object_ = counted;
        return held;
    }

    [[nodiscard]] bool present() const noexcept { return object_ != nullptr; }
    // Only while present.
    [[nodiscard]] Interface& operator*() const noexcept { return *object_; }
    [[nodiscard]] Interface* get() const noexcept { return object_; }
    // Gives the reference back. Returns how many the object says are left.
    std::uint32_t let_go() noexcept {
        Interface* const object = std::exchange(object_, nullptr);
        if (object == nullptr) {
            return 0U;
        }
        const std::uint32_t left = (*object).release();
        return left;
    }
    // Lets the object lie without giving the reference back: its code is not
    // to be called again.
    void forget() noexcept { object_ = nullptr; }

private:
    Interface* object_{};
};

// `object` as another of its interfaces; empty when it has none of that id.
template <class Interface>
[[nodiscard]] Held<Interface> interface_of(Steinberg::FUnknown& object, const Steinberg::TUID& id) noexcept {
    void* found = nullptr;
    if (object.queryInterface(id, &found) != Steinberg::kResultOk || found == nullptr) {
        return Held<Interface>{};
    }
    Held<Interface> held = Held<Interface>::adopt(static_cast<Interface*>(found));
    return held;
}

// Answers queryInterface for an object of this program that has one interface,
// counting the reference it gives.
template <class Interface>
[[nodiscard]] Steinberg::tresult answer(Interface& object, const Steinberg::TUID& own_id, const char* asked,
                                        void** answered) noexcept {
    if (answered == nullptr) {
        return Steinberg::kInvalidArgument;
    }
    *answered = nullptr;
    if (asked == nullptr) {
        return Steinberg::kInvalidArgument;
    }
    if (!same_id(asked, own_id) && !same_id(asked, Steinberg::FUnknown_iid)) {
        return Steinberg::kNoInterface;
    }
    static_cast<void>(object.addRef());
    *answered = &object;
    return Steinberg::kResultOk;
}

// Text a plug-in filled in: up to its first zero, or whole when it has none.
[[nodiscard]] inline std::string text_of(std::span<const char> field) {
    const std::span<const char>::iterator end = std::find(field.begin(), field.end(), '\0');
    return std::string(field.begin(), end);
}

// The same for 16-bit text; what is not a character becomes U+FFFD.
[[nodiscard]] std::string text_of(std::span<const char16_t> field);

// A class's id as 32 hexadecimal digits, the same on every system.
[[nodiscard]] std::string id_text(std::span<const char, id_bytes> id);

} // namespace gui_forms::gui_host::vst3
