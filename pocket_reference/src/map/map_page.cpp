// SPDX-License-Identifier: MIT
#include "map/map_page.hpp"

#include "map/capitals.hpp"
#include "map/fan_out.hpp"
#include "map/map_view.hpp"
#include "world_map_theme_package.hpp" // generated from themes/world_map

#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/status_strip.hpp>
#include <gui_forms/engine/effect_registry/effect_registry.hpp>
#include <gui_forms/resources/application_resources/application_resources.hpp>
#include <gui_forms/theme/stock_anatomies/stock_anatomies.hpp>
#include <gui_forms/theme/theme_compiler/theme_compiler.hpp>
#include <gui_forms/window/window.hpp>

#include <cstddef>
#include <cstdio>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace gf = gui_forms;

namespace pocket_reference::map {
namespace {

constexpr std::string_view status_text_item = "map.status.text";
constexpr std::string_view map_hint = "Capitals of the world. Drag or scroll to pan, use the wheel or pinch to zoom, "
                                      "click a mark to see its capitals.";
constexpr std::string_view map_source = "stx_map: Natural Earth";
constexpr std::string_view theme_refused = "The map's theme was refused: see standard error";

// The stock controls' anatomies and the map's two, which its sheet names.
std::vector<gf::ControlAnatomy> make_page_anatomies() {
    const std::span<const gf::ControlAnatomy> stock = gf::stock_control_anatomies();
    std::vector<gf::ControlAnatomy> joined(stock.begin(), stock.end());
    joined.push_back(MapView::map_anatomy());
    joined.push_back(FanOut::fan_anatomy());
    return joined;
}

std::span<const gf::ControlAnatomy> page_anatomies() {
    static const std::vector<gf::ControlAnatomy> joined = make_page_anatomies();
    return std::span<const gf::ControlAnatomy>(joined.data(), joined.size());
}

// The map's theme over the program's own base. Null when the package is
// refused: the page then keeps its place's theme and says so in its status
// line, and the findings are on standard error.
std::shared_ptr<const gf::Theme> compile_map_theme(gf::ApplicationResources &resources) {
    gf::ThemeCompileOptions options{};
    options.base = gf::ThemeBase::windows_professional;
    options.controls = page_anatomies();
    options.effects = &gf::built_in_effect_registry();
    const gf::ThemeCompileResult compiled =
        resources.compile_theme_package(world_map_theme_package(), gf::ThemeLibrary{}, options);
    for (const gf::ThemeCompileDiagnostic &finding : compiled.diagnostics()) {
        const std::string line = gf::format_theme_diagnostic(finding);
        std::fprintf(stderr, "Pocket Reference: %s\n", line.c_str());
    }
    if (!compiled.succeeded())
        return {};
    return compiled.theme();
}

gf::ToolStripItemSpec status_label(std::string_view id, std::string_view text, bool spring) {
    gf::ToolStripItemSpec item{};
    item.stable_id = std::string(id);
    item.kind = gf::ToolStripItemKind::label;
    item.text = std::string(text);
    item.spring = spring;
    return item;
}

class WorldMapPage final : public gf::Panel, private MapViewListener {
public:
    explicit WorldMapPage(gf::StableId id) : gf::Panel(std::move(id)) {}

    // The theme and the two controls; once.
    void build(gf::Window &window) {
        margin = gf::Insets{};
        const std::shared_ptr<const gf::Theme> theme = compile_map_theme(*window.resources());
        if (theme)
            set_theme_override(theme);
        status_ = gf::make_control<gf::StatusStrip>(gf::StableId("map.status"));
        std::vector<gf::ToolStripItemSpec> items;
        items.push_back(status_label(status_text_item, map_hint, true));
        items.push_back(status_label("map.status.source", theme ? map_source : theme_refused, false));
        (*status_).set_items(std::move(items));
        (*status_).dock = gf::DockStyle::bottom;
        add_child(status_);
        map_ = gf::make_control<MapView>(gf::StableId("map.view"));
        (*map_).margin = gf::Insets{};
        (*map_).dock = gf::DockStyle::fill;
        (*map_).set_listener(this);
        add_child(map_);
    }

protected:
    void on_dispose() noexcept override {
        if (map_)
            (*map_).set_listener(nullptr);
        gf::Panel::on_dispose();
    }

private:
    // MapViewListener
    void map_status(std::string_view text) override {
        const std::string_view shown = text.empty() ? map_hint : text;
        (*status_).set_item_text(status_text_item, std::string(shown));
    }

    void map_capital_chosen(std::size_t capital) override {
        const std::span<const Capital> table = capitals();
        if (capital >= table.size())
            return;
        std::string shown(table[capital].name);
        shown.append(" is the capital of ");
        shown.append(table[capital].country);
        shown.append(".");
        map_status(shown);
    }

    std::shared_ptr<gf::StatusStrip> status_{};
    std::shared_ptr<MapView> map_{};
};

} // namespace

std::shared_ptr<gf::Control> show_world_map(const InterfacePlace &place) {
    const std::shared_ptr<WorldMapPage> page = gf::make_control<WorldMapPage>(gf::StableId("map.page"));
    (*page).build(place.window);
    return page;
}

} // namespace pocket_reference::map
