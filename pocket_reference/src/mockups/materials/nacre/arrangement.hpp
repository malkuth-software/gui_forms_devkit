#pragma once
#include "design_geometry.hpp"
#include "layout.hpp"
#include <nacre/geometry.hpp>
namespace soundings_form {
using marsh::Hit;
using nacre::Assembly;
using nacre::Kind;
using nacre::Point;
// Design coordinates belong to the owning control. Each centre is an
// offset from the control origin, including objects outside its footprint.
// No CSS selector chooses these objects. An assembly can carry several.
// `box` is where the sheet's grid laid the control out, in design units.
// The material response (finish, tension) is the theme's and the height
// (Style::elevation) the form's relief depth: the studio sets both.
inline Assembly attach(const marsh::Part& item, gui_forms::Rect box) {
    Assembly a{};
    a.origin = {float(box.x), float(box.y)};
    a.at = {float(box.width / 2), float(box.height / 2)};
    switch (item.hit) {
    case Hit::file:
    case Hit::edit:
    case Hit::listen:
    case Hit::view:
        a.reach = {item.hit == Hit::listen ? 108.f : 102.f, 64};
        a.at.y = 30;
        break;
    case Hit::previous:
        a.styleClass = "nacre-soft";
        a.at = {74, 54};
        a.reach = {157, 109};
        a.add({Kind::mound, a.at, {76, 48}, 0, -1, 0, 2.6f, 58});
        a.add({Kind::crease, {74, 121}, {85, 21}});
        break;
    case Hit::play:
        a.styleClass = "nacre-raised";
        a.at = {81, 54};
        a.reach = {179, 130};
        a.add({Kind::mound, a.at, {99, 66}, 0, 0, 0, 8.7f, 94});
        a.add({Kind::crease, {81, 128}, {118, 21}});
        break;
    case Hit::next:
        a.styleClass = "nacre-soft";
        a.at = {70, 54};
        a.reach = {157, 109};
        a.add({Kind::mound, a.at, {76, 48}, 0, 1, 0, 2.2f, 62});
        a.add({Kind::crease, {70, 121}, {85, 21}});
        break;
    case Hit::loop:
        a.styleClass = "nacre-soft";
        a.at = {65, 54};
        a.reach = {149, 109};
        a.add({Kind::mound, a.at, {76, 48}, 0, 0, 0, 2.8f, 74});
        a.add({Kind::crease, {65, 121}, {85, 21}});
        break;
    case Hit::reset:
    case Hit::apply:
        a.styleClass = "nacre-medium";
        a.at = {item.hit == Hit::reset ? 87.f : 81.f, 50};
        a.reach = {159, 97};
        a.add({Kind::mound, a.at, {81, 42}, 0, 0, .36f});
        break;
    case Hit::gain:
    case Hit::pan:
        a.at = {0, item.hit == Hit::gain ? 28.f : 27.f};
        a.reach = {78, 52};
        a.travel = float(box.width);
        a.styleClass = "nacre-runner";
        a.add({Kind::rail, {-30, a.at.y}, {a.travel + 60, 6}});
        a.add({Kind::cap, a.at, {19, 19}, a.travel});
        break;
    case Hit::normal:
        a.at = {32, 32};
        a.reach = {107, 82};
        a.styleClass = "nacre-toggle";
        a.add({Kind::stud, {32, 33}, {25, 26}});
        break;
    case Hit::high:
    case Hit::low:
        a.at = {56, 51};
        a.reach = {97, 97};
        a.styleClass = "nacre-precision";
        a.add({Kind::cap, a.at, {36, 36}});
        break;
    case Hit::track:
        a.at = {195, 69};
        a.reach = {336, 134};
        a.styleClass = "nacre-weight";
        a.add({Kind::weight, {197, 69}, {111, 63}});
        break;
    default:
        break;
    }
    return a;
}
} // namespace soundings_form
