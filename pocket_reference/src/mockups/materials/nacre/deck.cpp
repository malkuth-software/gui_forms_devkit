#include "deck.hpp"
#include <bit>
#include <cstdio>
#include <stdexcept>

namespace marsh {
namespace gf = gui_forms;
namespace {
constexpr unsigned rate = 48000;
constexpr std::uint64_t cursor_mask = (1ULL << 25) - 1;
constexpr std::uint64_t epoch_mask = ~cursor_mask;
static_assert(std::atomic<std::uint64_t>::is_always_lock_free && std::atomic<float>::is_always_lock_free);
void analyse(Take& t) {
    const std::span<const float> data = (*t.clip).samples();
    const std::size_t n = data.size() / 2;
    if (n < 1080 || n >= cursor_mask) {
        throw std::runtime_error("unsupported length");
    }
    for (std::size_t x = 0; x < 1080; ++x) {
        for (std::size_t k = x * n / 1080; k < (x + 1) * n / 1080; ++k) {
            for (unsigned ch = 0; ch < 2; ++ch) {
                const float v = data[2 * k + ch];
                Band& w = t.trace[ch][x];
                w.lo = std::min(w.lo, v);
                w.hi = std::max(w.hi, v);
                t.peak = std::max(t.peak, std::abs(v));
            }
        }
    }
}
struct Coeff {
    float l = 1, r = 1, high = 0, low = 1;
};
Coeff settings(const Mix& m, const Take& t) {
    const float gain =
        std::pow(10.f, (18 * m.gain - 9) / 20) * (m.normal ? .88f / std::max(t.peak, .01f) : 1.f);
    const float phase = 1.57079632679f * m.pan;
    return {gain * std::cos(phase), gain * std::sin(phase),
            std::exp(-6.2831853f * (20 + 1240 * sq(m.high)) / rate),
            1 - std::exp(-6.2831853f * (1000 + 16000 * sq(m.low)) / rate)};
}
struct Filter {
    float slow[2]{}, fast[2]{};
    void apply(std::span<const float> src, std::span<float> dst, const Coeff& c) noexcept {
        for (std::size_t i = 0; i < dst.size(); i += 2) {
            for (unsigned h = 0; h < 2; ++h) {
                slow[h] += (1 - c.high) * (src[i + h] - slow[h]);
                fast[h] += c.low * ((src[i + h] - slow[h]) - fast[h]);
            }
            dst[i] = std::clamp(fast[0] * c.l, -1.f, 1.f);
            dst[i + 1] = std::clamp(fast[1] * c.r, -1.f, 1.f);
        }
    }
};
} // namespace
// Immutable clips and their envelopes outlive the device. A seek and its
// track number travel in one word. The callback alone owns its filter and
// sample cursor. Reports from the previous seek are ignored by the UI.
struct Source final : gf::AudioGenerator {
    Library library{};
    std::atomic<std::uint64_t> command{0}, report{0};
    std::atomic<float> left{0}, right{0}, high{0}, low{0}, meterL{0}, meterR{0};
    std::atomic<bool> loop{false};
    std::uint64_t active = 0;
    std::size_t cursor = 0;
    Filter filter{};
    void render(std::span<float> dst) noexcept override {
        const std::uint64_t word = command.load(std::memory_order_acquire);
        if (active != word) {
            active = word;
            cursor = word & cursor_mask;
            filter = Filter{};
        }
        const Take& t = library[(active >> 25) & 7];
        const std::span<const float> pcm = (*t.clip).samples();
        const std::size_t frames = pcm.size() / 2;
        const bool repeat = loop.load(std::memory_order_relaxed);
        const Coeff c{left.load(), right.load(), high.load(), low.load()};
        std::size_t out = 0;
        const std::size_t end = repeat ? std::size_t(frames * loopEnd) : frames;
        const std::size_t begin = std::size_t(frames * loopStart);
        while (out < dst.size()) {
            if (cursor >= end) {
                if (!repeat) {
                    break;
                }
                cursor = begin;
            }
            const std::size_t count = std::min((dst.size() - out) / 2, end - cursor);
            if (count == 0) {
                break;
            }
            filter.apply(pcm.subspan(2 * cursor, 2 * count), dst.subspan(out, 2 * count), c);
            out += 2 * count;
            cursor += count;
        }
        std::fill(dst.begin() + out, dst.end(), 0.f);
        float a = 0, b = 0;
        for (std::size_t k = 0; k + 1 < dst.size(); k += 2) {
            a = std::max(a, std::abs(dst[k]));
            b = std::max(b, std::abs(dst[k + 1]));
        }
        meterL.store(a);
        meterR.store(b);
        report.store((active & epoch_mask) | cursor, std::memory_order_release);
    }
};
Deck::Deck(const std::filesystem::path& dir) : source(std::make_shared<Source>()) {
    constexpr const char* files[]{"marsh.ogg", "pool.ogg", "grass.ogg", "buoy.ogg", "forest.ogg", "rain.ogg"};
    for (std::size_t i = 0; i < 6; ++i) {
        Take& t = (*source).library[i];
        gf::AudioClipResult loaded = gf::AudioClip::load_ogg(dir / files[i]);
        if (!loaded.clip) {
            throw std::runtime_error(files[i]);
        }
        t.clip = std::move(loaded.clip);
        analyse(t);
        if ((*t.clip).frames() != rate * lengths[i]) {
            throw std::runtime_error("wrong recording duration");
        }
    }
}
Deck::~Deck() {
    if (opened) {
        output.shutdown();
    }
}
const Library& Deck::library() const& { return (*source).library; }
void Deck::sync(Controls& m, bool seek) {
    Source& stream = *source;
    const Take& t = stream.library[m.track];
    const Coeff g = settings(m.mix, t);
    stream.left.store(g.l);
    stream.right.store(g.r);
    stream.high.store(g.high);
    stream.low.store(g.low);
    stream.loop.store(m.loop);
    if (m.playing && !running) {
        if (m.playhead >= 1) {
            m.playhead = 0;
        }
        seek = true;
    }
    if (m.loop && m.playing && (m.playhead < loopStart || m.playhead >= loopEnd)) {
        m.playhead = loopStart;
        seek = true;
    }
    if (seek || !requested) {
        const std::uint64_t pos = std::uint64_t(std::llround(double(m.playhead) * (*t.clip).frames()));
        requested = (((requested >> 28) + 1) << 28) | (std::uint64_t(m.track) << 25) | pos;
        stream.command.store(requested, std::memory_order_release);
    }
    if (m.playing && !opened) {
        if (output.open() == gf::AudioStatus::ok) {
            opened = output.generator(source, voice) == gf::AudioStatus::ok;
            if (!opened) {
                output.shutdown();
            }
        }
        if (!opened) {
            m.playing = false;
            m.notice = "Audio device unavailable";
            m.noticeTime = 4;
        }
    }
    if (m.playing && !running) {
        running = voice.play() == gf::AudioStatus::ok;
        if (!running) {
            m.playing = false;
            m.notice = "Playback unavailable";
            m.noticeTime = 4;
        }
    } else if (!m.playing && running) {
        static_cast<void>(voice.pause());
        running = false;
    }
}
void Deck::poll(Controls& m) {
    if (!running) {
        m.meters = {};
        return;
    }
    const Source& stream = *source;
    const std::uint64_t report = stream.report.load(std::memory_order_acquire);
    if ((report & epoch_mask) != (requested & epoch_mask)) {
        return;
    }
    const std::size_t n = (*stream.library[m.track].clip).frames();
    m.playhead = float(double(report & cursor_mask) / double(n));
    m.meters[0] = std::max(.89f * m.meters[0], stream.meterL.load());
    m.meters[1] = std::max(.89f * m.meters[1], stream.meterR.load());
    if ((report & cursor_mask) >= n && !m.loop) {
        m.playing = false;
        sync(m, false);
    }
}
bool Deck::export_wave(const Controls& m, const std::filesystem::path& path, bool region) const {
    static_assert(std::endian::native == std::endian::little);
    const Take& t = library()[m.track];
    const std::span<const float> data = (*t.clip).samples();
    const std::size_t frames = data.size() / 2;
    const std::size_t start = region ? std::size_t(frames * loopStart) : 0;
    const std::size_t end = region ? std::size_t(frames * loopEnd) : frames;
    const std::uint32_t bytes = std::uint32_t((end - start) * 4);
    const std::uint32_t header[]{0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16,   0x00020001,
                                 rate,       4 * rate,   0x00100004, 0x61746164, bytes};
    std::FILE* f = std::fopen(path.c_str(), "wbx");
    if (!f) {
        return false;
    }
    bool ok = std::fwrite(header, 1, sizeof header, f) == sizeof header;
    std::array<std::int16_t, 4096> pcm{};
    std::array<float, 4096> block{};
    Filter filter{};
    const Coeff g = settings(m.mix, t);
    for (std::size_t i = start * 2; ok && i < end * 2; i += block.size()) {
        const std::size_t n = std::min(block.size(), 2 * end - i);
        filter.apply(data.subspan(i, n), std::span<float>(block).first(n), g);
        for (std::size_t k = 0; k < n; ++k) {
            pcm[k] = std::int16_t(std::lround(block[k] * 32767));
        }
        ok = std::fwrite(pcm.data(), sizeof(std::int16_t), n, f) == n;
    }
    return std::fclose(f) == 0 && ok;
}
} // namespace marsh
