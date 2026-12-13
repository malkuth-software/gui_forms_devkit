#pragma once
#include "deck.hpp"
#include "print.hpp"
#include <lettering/lettering.hpp>
#include <memory>
#include <nacre/geometry.hpp>
namespace marsh {
// The studio's printed page at device pixels. `paper` is the stock with
// everything that changes only with the track, the search or the view
// (the wash, the waveform, the rules); `pixels` is the frame: the lit
// sheet with the marks that move (the playhead, the meters, the dials,
// the glows). The lettering is GUI.Forms text over both.
struct Ink final {
    nacre::Viewport view{};
    std::vector<Color> paper, pixels, grain;
    std::unique_ptr<Print> page, frame;
    int cached = -1;
    bool second = true;
    bool zoom = false;
    bool decorated = false;
    std::string filter;
    std::vector<material_text::Label> lettering;
    Ink();
    ~Ink();
    Ink(const Ink&) = delete;
    Ink& operator=(const Ink&) = delete;
    // Sizes every buffer for `v` and bakes the stock's grain at its pitch.
    void resize(const nacre::Viewport& v);
    void prepare(const Controls& c, const Library& library);
    void overlay(const Controls& c, const nacre::Sheet& surface, const nacre::Changes& dirty);
    // Every label the studio shows for `c`, in design units.
    void letter(const Controls& c);
};
} // namespace marsh
