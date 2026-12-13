#include "study.hpp"
#include <stdexcept>

namespace marsh {
void Controls::activate(const Hit command, const int index) {
    switch (command) {
    case Hit::track:
    case Hit::previous:
    case Hit::next:
        track = command == Hit::track ? index : (track + (command == Hit::next ? 1 : 5)) % 6;
        mix = saved[track];
        playhead = 0;
        break;
    case Hit::play:
        playing = !playing;
        break;
    case Hit::reset:
        mix = Mix{};
        break;
    case Hit::apply:
        saved[track] = mix;
        flash = 1;
        break;
    default:
        break;
    }
}
void Controls::tick(float dt) {
    flash = std::max(0.f, flash - dt);
    noticeTime = std::max(0.f, noticeTime - dt);
}
} // namespace marsh
