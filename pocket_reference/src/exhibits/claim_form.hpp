// SPDX-License-Identifier: MIT
#pragma once
// Exhibit claim-form: a motor insurance claim's intake (claim_rules.hpp).
// A header with the claim's reference and draft state, a banner listing
// what still needs attention, and six pages: Policyholder (masked policy
// number and telephone, date of birth, contact preferences), Incident (date
// and time of the loss, where, what happened, a third party's details
// enabled by its check box), Vehicle and damage (registration and an item
// grid whose cost cells refuse anything but money, with the total),
// Witnesses (add and remove), Documents (what is attached) and Review (the
// claim as text). Save draft, Back, Next and Submit claim at the foot.
//
// Behaviour: each change re-checks the claim and rewrites the banner only
// when its text changes; Submit with issues opens the first one's page and
// focuses its field; a complete claim submits and the form says so.
// Nothing is laid out per keystroke.
#include <gui_forms/control/control/control.hpp>
#include <gui_forms/types/geometry/geometry.hpp>
#include <gui_forms/window/window.hpp>

#include <memory>
#include <string_view>

namespace pocket_reference::exhibits {

inline constexpr std::string_view claim_form_id = "claim-form";
inline constexpr gui_forms::Size claim_form_size{1020.0, 700.0};

// The exhibit's control tree, for the window or place it is shown in.
[[nodiscard]] std::shared_ptr<gui_forms::Control> make_claim_form_root();
// The exhibit's window, laid out at its size.
[[nodiscard]] std::unique_ptr<gui_forms::Window> make_claim_form();

} // namespace pocket_reference::exhibits
