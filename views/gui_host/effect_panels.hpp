#pragma once

#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/event.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <stxlib/optional.hpp>

#include "effect.hpp"
#include "patch_history.hpp"

// The two panels about effects, each shown in the window's modal layer: the
// list an effect is added from, and an effect's parameters.
namespace gui_forms::gui_host {

// How close together the wheel's steps on a parameter must come to be one
// undo step: the wheel has no end of its own.
inline constexpr std::chrono::milliseconds step_join{600};

class AddEffectPanel final : public Panel {
public:
    static constexpr bool initialize_tree_after_construction = true;
    explicit AddEffectPanel(StableId stable_id);
    // Adds the children once make_control holds the panel.
    void initialize_control_tree();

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
    static constexpr bool initialize_tree_after_construction = true;
    explicit ParameterPanel(StableId stable_id);
    // Adds the children once make_control holds the panel.
    void initialize_control_tree();

    // Shows the parameters of `effect`, the copy behind the node `key`,
    // which is kept until close_effect.
    void show_effect(std::string_view name, std::string_view key, std::shared_ptr<Effect> effect);
    void close_effect() noexcept;
    // Reads the chosen parameter's value again, after a change made elsewhere.
    void refresh();
    // After refresh: the reading says the effect did not take `asked`.
    void show_refused(double asked);
    // The node and the copy shown; empty and null when none.
    [[nodiscard]] std::string_view key() const noexcept { return key_; }
    [[nodiscard]] const Effect* effect() const noexcept { return effect_.get(); }

    [[nodiscard]] Event<>& close_asked() noexcept { return close_asked_; }
    // A person moved the value: the change asked for, and whether it is a
    // movement of a drag. Steps of the keys on one parameter, while a key is
    // held, are one drag that ends when it is let go; steps of the wheel,
    // each within step_join of the last, are one drag: a whole turn of the
    // wheel is one undo step. The panel sets nothing itself;
    // refresh shows what was set.
    [[nodiscard]] Event<const ValueChange&, bool>& value_set() noexcept { return value_set_; }
    // The drag ended, or the pointer was taken from it.
    [[nodiscard]] Event<>& drag_ended() noexcept { return drag_ended_; }

    [[nodiscard]] Size measure(Size available) override;

private:
    void on_selection();
    void on_scroll(const RangeScrollEvent& scroll);
    void on_capture_changed();
    void on_close();
    void show_value();
    [[nodiscard]] const EffectParameter* chosen() const noexcept;

    void end_steps();
    void on_key_down(KeyEventArgs& key);
    void on_key_up(KeyEventArgs& key);
    void on_focus(bool focused);

    std::string key_{};
    std::shared_ptr<Effect> effect_{};
    // The steps under way, of the wheel or the keys: the parameter, and when
    // the last came.
    bool stepping_{};
    // An arrow key is down on the control: its steps join until it is let
    // go, or the control loses focus.
    bool key_held_{};
    std::uint32_t stepping_parameter_{};
    std::chrono::steady_clock::time_point last_step_{};
    std::vector<EffectParameter> parameters_{};
    std::shared_ptr<Label> title_{};
    std::shared_ptr<ListBox> list_{};
    std::shared_ptr<TrackBar> value_{};
    std::shared_ptr<Label> reading_{};
    Event<> close_asked_{};
    Event<const ValueChange&, bool> value_set_{};
    Event<> drag_ended_{};
};

} // namespace gui_forms::gui_host
