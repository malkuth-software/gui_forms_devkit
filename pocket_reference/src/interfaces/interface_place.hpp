// SPDX-License-Identifier: MIT
#pragma once
// Where an interface is shown: what InterfaceSpec::show is given to build
// its control tree. The same tree stands in the Showcase layout
// (showcase_view.hpp) or fills a window of its own.
#include <gui_forms/event/delegate/delegate.hpp>
#include <gui_forms/window/window.hpp>

#include <string_view>

namespace pocket_reference {

// Asks the program to open another interface: its id, and what the asking
// page hands over (empty for nothing). Each interface that takes a detail
// says what it reads.
using InterfaceOpener = gui_forms::Delegate<std::string_view, std::string_view>;

struct InterfacePlace final {
    // The window the tree will stand in. The tree is built before it joins
    // the window.
    gui_forms::Window &window;
    // Empty where nothing opens another interface: an off-screen capture and
    // the tests.
    InterfaceOpener open{};
    // What the page that asked for this one handed over; valid during show.
    std::string_view detail{};
};

} // namespace pocket_reference
