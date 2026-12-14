#include "greeter.hpp"

#include <gui_forms/event.hpp>

#include <string>

namespace {{namespace}} {

Greeter::Greeter()
    : root(gui_forms::make_control<gui_forms::FlexPanel>(gui_forms::StableId("{{app}}.root"))),
      greeting(gui_forms::make_control<gui_forms::Label>(gui_forms::StableId("{{app}}.greeting"),
                                                         "Type a name, then press Greet.")),
      entry(gui_forms::make_control<gui_forms::FlexPanel>(gui_forms::StableId("{{app}}.entry"))),
      name(gui_forms::make_control<gui_forms::TextBox>(gui_forms::StableId("{{app}}.name"))),
      greet(gui_forms::make_control<gui_forms::Button>(gui_forms::StableId("{{app}}.greet"), "Greet")),
      greeted(gui_forms::make_control<gui_forms::ListBox>(gui_forms::StableId("{{app}}.greeted"))) {
    // One column: the label, the name and its button in a row, and the list,
    // which takes the height left. Each control takes its size from its
    // content, so a translation or a larger text scale reflows the window.
    const gui_forms::LengthPercentage gap{gui_forms::LogicalLength{12.0}, 0.0};
    (*root).flex_direction = gui_forms::FlexDirection::column;
    (*root).row_gap = gap;
    (*root).padding = gui_forms::Insets{.left = 20.0, .top = 20.0, .right = 20.0, .bottom = 20.0};
    (*entry).column_gap = gap;
    (*entry).align_items = gui_forms::LayoutAlignment::baseline;
    (*entry).add_child(name);
    (*entry).add_child(greet);
    (*root).add_child(greeting);
    (*root).add_child(entry);
    (*root).add_child(greeted);
    gui_forms::FlexItemLayout grows{};
    grows.flex.grow = gui_forms::FlexFactor{1.0};
    (*entry).set_item_layout(*name, grows);
    (*root).set_item_layout(*greeted, grows);
    gui_forms::on((*greet).clicked(), *this, &Greeter::on_greet);
}

void Greeter::on_greet() {
    // Properties are cells: `.read()` reads, assignment writes (and raises
    // the change), and the list's items are edited in place.
    const std::string person = (*name).text.read();
    if (person.empty()) {
        (*greeting).text = "Type a name first.";
        return;
    }
    (*greeting).text = "Hello, " + person + "!";
    (*greeted).items.append(person);
}

} // namespace {{namespace}}
