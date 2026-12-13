#pragma once
#include "study.hpp"
#include <atomic>
#include <filesystem>
#include <gui_forms/audio/audio.hpp>
#include <memory>
namespace marsh {
struct Band {
    float lo = 0, hi = 0;
};
using Trace = std::array<std::array<Band, 1080>, 2>;
using Recording = gui_forms::AudioClip;
struct Take {
    std::shared_ptr<const Recording> clip;
    Trace trace{};
    float peak = 0;
};
using Library = std::array<Take, 6>;
struct Source;
class Deck final {
    std::shared_ptr<Source> source;
    gui_forms::AudioEngine output;
    gui_forms::AudioVoice voice;
    std::uint64_t requested = 0;
    bool opened = false, running = false;

  public:
    explicit Deck(const std::filesystem::path& dir);
    ~Deck();
    void sync(Controls& c, bool seek);
    void poll(Controls& c);
    [[nodiscard]] const Library& library() const&;
    const Library& library() const&& = delete;
    [[nodiscard]] bool export_wave(const Controls& c, const std::filesystem::path& path, bool region) const;
};
} // namespace marsh
