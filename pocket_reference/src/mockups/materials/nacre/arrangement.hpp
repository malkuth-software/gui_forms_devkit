#pragma once
#include "layout.hpp"
#include <nacre/geometry.hpp>
namespace soundings_form {
using marsh::Hit;
using nacre::Assembly;
using nacre::Fold;
using nacre::Kind;
using nacre::Point;
constexpr Fold branches[] = {{{385, 76}, {325, 59}, 1.5f, 9},       {{390, 83}, {507, 53}, 1.8f, 12},
                             {{383, 719}, {432, 679}, 2.9f, 10},    {{388, 706}, {497, 690}, 1.2f, 8},
                             {{376, 846}, {328, 963}, 2.8f, 11},    {{329, 961}, {206, 1028}, 2.6f, 14},
                             {{352, 908}, {303, 945}, -1.6f, 8},    {{383, 811}, {367, 944}, 1.9f, 10},
                             {{400, 947}, {532, 880}, 2.4f, 13},    {{431, 981}, {552, 926}, 1.4f, 9},
                             {{64, 989}, {212, 930}, 1.3f, 14},     {{34, 985}, {127, 976}, -.94f, 7},
                             {{299, 321}, {391, 257}, 1.25f, 9},    {{301, 395}, {380, 350}, -1.0f, 9},
                             {{320, 580}, {377, 529}, 1.4f, 9},     {{25, 133}, {88, 74}, 1.28f, 11},
                             {{701, 696}, {805, 715}, 1.5f, 7},     {{680, 684}, {619, 705}, -.86f, 7},
                             {{1064, 676}, {1144, 616}, 1.55f, 10}, {{1132, 664}, {1221, 610}, -1.26f, 10},
                             {{1248, 692}, {1354, 711}, .9f, 7},    {{1407, 691}, {1536, 649}, 1.42f, 14},
                             {{1173, 865}, {1310, 788}, 1.7f, 14},  {{1296, 795}, {1467, 763}, -1.2f, 10},
                             {{1373, 948}, {1535, 862}, 2.f, 13},   {{1388, 961}, {1492, 934}, -.9f, 8},
                             {{781, 56}, {964, 19}, 1.7f, 11},      {{924, 15}, {1066, 72}, 1.1f, 11},
                             {{1086, 63}, {1197, 1}, -1.24f, 15},   {{1418, 67}, {1533, 35}, 1.16f, 11}};

inline nacre::Frame frame() { return {383, 689, 59, 412, {193, 130}, {1109, 623}, branches}; }
// Design coordinates belong to the owning control. Each centre is an
// offset from the control origin, including objects outside its footprint.
// No CSS selector chooses these objects. An assembly can carry several.
inline Assembly attach(const marsh::Part& item) {
    const gui_forms::Rect box = item.bounds;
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
