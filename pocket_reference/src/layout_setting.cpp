// SPDX-License-Identifier: MIT
#include "layout_setting.hpp"

#include <stxlib/settings.hpp>
#include <stxlib/text_view.hpp>

#include <utility>

namespace pocket_reference {
namespace {

namespace gf = gui_forms;

constexpr std::string_view settings_identity = "com.malkuthsoft.pocketreference";
// Whether the window shows the Showcase layout.
constexpr stxlib::TextView showcase_key = "window.showcase";

} // namespace

std::optional<WindowLayout> layout_named(std::string_view name) noexcept {
    if (name == "reference")
        return WindowLayout::reference;
    if (name == "showcase")
        return WindowLayout::showcase;
    return std::nullopt;
}

LayoutSetting LayoutSetting::open() noexcept {
    LayoutSetting setting{};
    stxlib::OperationResult<gf::SettingsPlan> created = gf::SettingsPlan::create(settings_identity);
    if (created.failed())
        return setting;
    gf::SettingsPlan plan = std::move(created).take_value();
    if (plan.preferences().add_boolean(showcase_key, false).failed())
        return setting;
    stxlib::OperationResult<gf::Settings> opened = gf::Settings::open(std::move(plan));
    if (opened.failed())
        return setting;
    setting.settings_ = std::move(opened).take_value();
    return setting;
}

WindowLayout LayoutSetting::kept() noexcept {
    const bool showcase = settings_.valid() && settings_.preferences().boolean(showcase_key);
    return showcase ? WindowLayout::showcase : WindowLayout::reference;
}

bool LayoutSetting::keep(WindowLayout layout) noexcept {
    if (!settings_.valid())
        return false;
    // Another running copy may have saved since: its choice is read first, so
    // that this write is not refused as stale.
    static_cast<void>(settings_.reload_if_changed());
    const bool showcase = layout == WindowLayout::showcase;
    const bool written =
        settings_.preferences().set_boolean(showcase_key, showcase).succeeded() && settings_.save().succeeded();
    return written;
}

} // namespace pocket_reference
