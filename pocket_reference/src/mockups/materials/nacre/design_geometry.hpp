#pragma once
// The studio's form-level geometry: the sheet's frame (spine, lip, rim,
// bank, slot, divider) and its 30 creases, in the fixed 1536 x 1024 design
// space. This table is the only place they are written. They are visual
// geometry that shapes the form but are not controls; they move to
// form-declared registered geometry (a frame of wells and seams, and fold
// elements placed by relative references) in layout stages G1 to G3. The
// sheet reads them only through nacre::Frame, which Sheet::reset takes.
// Sheet::prepare still writes the envelopes of the spine, lip and rim
// creases against this page (their amplitude ranges in design units);
// those constants move with this table.
#include <nacre/geometry.hpp>
namespace soundings_form {
using nacre::Fold;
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
} // namespace soundings_form
