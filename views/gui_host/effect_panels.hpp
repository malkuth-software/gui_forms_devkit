#pragma once

#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/event.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include <stxlib/optional.hpp>

#include "effect.hpp"

// The two panels about effects, each shown in the window's modal layer: the
// list an effect is added from, and an effect's parameters.
namespace gui_forms::gui_host {

class AddEffectPanel final : public Panel {
public:
    explicit AddEffectPanel(StableId stable_id);

    // The effects found so far; the chosen one stays chosen.
    void show_effects(std::vector<EffectDescription> effects);
    // What the search is doing or came to.
    void show_status(std::string_view status);
    // While a search runs its button stops it.
    void show_searching(bool searching);
    // The chosen effect; null when none is.
    [[nodiscard]] const EffectDescription* chosen() const& noexcept;
    const EffectDescription* chosen() const&& = delete;

    [[nodiscard]] Event<>& add_asked() noexcept { return add_asked_; }
    [[nodiscard]] Event<>& search_asked() noexcept { return search_asked_; }
    [[nodiscard]] Event<>& file_asked() noexcept { return file_asked_; }
    [[nodiscard]] Event<>& cancel_asked() noexcept { return cancel_asked_; }

    [[nodiscard]] Size measure(Size available) override;

private:
    void on_selection();
    void on_add();
    void on_search();
    void on_file();
    void on_cancel();

    std::vector<EffectDescription> effects_{};
    std::shared_ptr<ListBox> list_{};
    std::shared_ptr<Label> status_{};
    std::shared_ptr<Button> search_{};
    std::shared_ptr<Button> add_{};
    Event<> add_asked_{};
    Event<> search_asked_{};
    Event<> file_asked_{};
    Event<> cancel_asked_{};
};

class ParameterPanel final : public Panel {
public:
    explicit ParameterPanel(StableId stable_id);

    // Shows the parameters of `effect`, which is kept until close_effect.
    void show_effect(std::string_view name, std::shared_ptr<Effect> effect);
    void close_effect() noexcept;
    // Reads the chosen parameter's value again, after a change made elsewhere.
    void refresh();

    [[nodiscard]] Event<>& close_asked() noexcept { return close_asked_; }

    [[nodiscard]] Size measure(Size available) override;

private:
    void on_selection();
    void on_value(double value);
    void on_close();
    void show_value();
    [[nodiscard]] const EffectParameter* chosen() const noexcept;

    std::shared_ptr<Effect> effect_{};
    std::vector<EffectParameter> parameters_{};
    std::shared_ptr<Label> title_{};
    std::shared_ptr<ListBox> list_{};
    std::shared_ptr<TrackBar> value_{};
    std::shared_ptr<Label> reading_{};
    // Whether the track bar is being set from the effect, not by a person.
    bool filling_{};
    Event<> close_asked_{};
};

} // namespace gui_forms::gui_host
