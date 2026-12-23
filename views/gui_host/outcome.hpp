#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

// What an operation that a person asked for came to: it was done, or it was
// refused with a sentence that can be shown to them as it stands.
namespace gui_forms::gui_host {

class Outcome final {
public:
    [[nodiscard]] static Outcome done() { return Outcome(std::nullopt); }
    [[nodiscard]] static Outcome refused(std::string reason) { return Outcome(std::move(reason)); }

    [[nodiscard]] bool succeeded() const noexcept { return !reason_.has_value(); }
    // The sentence of a refusal; empty for a success. Valid while this lives.
    [[nodiscard]] std::string_view reason() const& noexcept {
        if (!reason_.has_value()) {
            return std::string_view{};
        }
        const std::string_view text(*reason_);
        return text;
    }
    std::string_view reason() const&& = delete;

private:
    explicit Outcome(std::optional<std::string> reason) : reason_(std::move(reason)) {}

    std::optional<std::string> reason_{};
};

} // namespace gui_forms::gui_host
