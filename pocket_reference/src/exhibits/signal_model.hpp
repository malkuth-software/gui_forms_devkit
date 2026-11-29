// SPDX-License-Identifier: MIT
#pragma once
// The signal analyser's instrument (exhibit signal-analyser): four channels
// of synthetic signals, a trigger, an acquisition, a spectrum and the
// measurements, with no user interface type in it (signal_analyser.hpp
// shows them).
//
// The signals are functions of absolute time, so an acquisition at any
// time base samples the same waveforms: CH1 a 1 kHz sine of 2.05 V, CH2 a
// 2.5 kHz pulse train at 40 % duty with first-order edges, CH3 a 10 kHz
// sine of 1.2 V, CH4 an 8.69 kHz ring that decays after each millisecond's
// kick. Each carries noise from the instrument's own generator, seeded, so
// a sequence of acquisitions is the same on every run.
//
// An acquisition takes record_points samples over ten divisions. The
// trigger finds the source's crossing of its level on the chosen slope
// after the acquisition's start; the record is placed so the trigger sits
// `position` divisions right of the centre. In auto mode an acquisition
// with no crossing within a search window runs free; in normal and single
// mode it is not taken. The spectrum is spectrum_points samples of the FFT
// source at spectrum_rate from the trigger, under a Hann window, through an
// iterative radix-2 FFT, in dBV.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pocket_reference::exhibits {

inline constexpr std::size_t channel_count = 4U;
inline constexpr std::size_t record_points = 1000U;
inline constexpr double divisions_across = 10.0;
inline constexpr double divisions_down = 8.0;
inline constexpr std::size_t spectrum_points = 1024U;
inline constexpr double spectrum_rate = 50000.0;
// The time bases (seconds per division) and the vertical scales (volts per
// division) the instrument offers.
inline constexpr std::array<double, 5> time_bases{{50e-6, 100e-6, 200e-6, 500e-6, 1e-3}};
inline constexpr std::array<double, 8> volt_scales{{0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0}};

enum class TriggerSlope : std::uint8_t { rising, falling };
enum class TriggerMode : std::uint8_t { automatic, normal, single };

struct ChannelSettings final {
    bool shown{true};
    std::size_t scale{4U};
    // Where the channel's zero sits, in divisions above the centre.
    double offset{};
};

struct Measurements final {
    bool periodic{};
    double frequency{};
    double period{};
    double peak_to_peak{};
    double rms{};
    double mean{};
    // Negative when no rising edge was found.
    double rise_time{-1.0};
    double duty{-1.0};
};

struct SpectrumPeak final {
    double frequency{};
    double level{};
};

class SignalModel final {
  public:
    // Takes the first acquisition.
    SignalModel();

    // The signal of `channel` at `time` seconds, without noise.
    [[nodiscard]] static double clean_signal(std::size_t channel, double time) noexcept;

    // Takes the next acquisition (the instrument's clock moves on a little
    // each time, so the noise and the free-running phase change). Returns
    // whether one was taken: false in normal or single mode with no trigger.
    bool acquire();
    // Chooses the time base and the scales from the signals (Autoset).
    void autoset();

    [[nodiscard]] std::size_t time_base() const noexcept { return time_base_; }
    void set_time_base(std::size_t index) noexcept;
    [[nodiscard]] double seconds_per_division() const noexcept { return time_bases[time_base_]; }
    [[nodiscard]] double position() const noexcept { return position_; }
    void set_position(double divisions) noexcept;
    [[nodiscard]] std::size_t trigger_source() const noexcept { return trigger_source_; }
    void set_trigger_source(std::size_t channel) noexcept;
    [[nodiscard]] TriggerSlope slope() const noexcept { return slope_; }
    void set_slope(TriggerSlope slope) noexcept { slope_ = slope; }
    [[nodiscard]] double trigger_level() const noexcept { return trigger_level_; }
    void set_trigger_level(double volts) noexcept;
    [[nodiscard]] TriggerMode mode() const noexcept { return mode_; }
    void set_mode(TriggerMode mode) noexcept { mode_ = mode; }
    [[nodiscard]] const ChannelSettings &channel(std::size_t index) const & noexcept { return channels_[index]; }
    const ChannelSettings &channel(std::size_t index) const && = delete;
    void set_shown(std::size_t channel, bool shown) noexcept;
    void set_scale(std::size_t channel, std::size_t scale) noexcept;
    [[nodiscard]] std::size_t spectrum_source() const noexcept { return spectrum_source_; }
    void set_spectrum_source(std::size_t channel) noexcept;

    // The last acquisition: whether it was triggered, and its samples per
    // channel (record_points each, sample_interval() apart, the trigger
    // `position` divisions right of the record's centre).
    [[nodiscard]] bool triggered() const noexcept { return triggered_; }
    [[nodiscard]] const std::vector<double> &samples(std::size_t channel) const & noexcept { return records_[channel]; }
    const std::vector<double> &samples(std::size_t channel) const && = delete;
    [[nodiscard]] double sample_interval() const noexcept;
    [[nodiscard]] std::uint64_t acquisitions() const noexcept { return acquisitions_; }
    // The spectrum's levels in dBV, one per bin from 0 Hz to half the rate
    // (spectrum_points / 2 + 1), and its three highest peaks by frequency.
    [[nodiscard]] const std::vector<double> &spectrum() const & noexcept { return spectrum_; }
    const std::vector<double> &spectrum() const && = delete;
    [[nodiscard]] const std::vector<SpectrumPeak> &peaks() const & noexcept { return peaks_; }
    const std::vector<SpectrumPeak> &peaks() const && = delete;
    [[nodiscard]] static double bin_width() noexcept { return spectrum_rate / static_cast<double>(spectrum_points); }
    // The measurements of `channel` over the last record.
    [[nodiscard]] Measurements measure(std::size_t channel) const;

  private:
    double noise() noexcept;
    [[nodiscard]] bool find_trigger(double from, double window, double step, double &found) const noexcept;
    void take_spectrum(double from);

    std::array<ChannelSettings, channel_count> channels_{{
        ChannelSettings{true, 4U, 1.0},
        ChannelSettings{true, 5U, -0.6},
        ChannelSettings{true, 3U, -2.4},
        ChannelSettings{true, 2U, 0.0},
    }};
    std::array<std::vector<double>, channel_count> records_{};
    std::vector<double> spectrum_{};
    std::vector<SpectrumPeak> peaks_{};
    double clock_{0.0};
    double record_start_{};
    double position_{};
    double trigger_level_{};
    std::uint64_t noise_state_{0x9E3779B97F4A7C15ULL};
    std::uint64_t acquisitions_{};
    std::size_t time_base_{2U};
    std::size_t trigger_source_{};
    std::size_t spectrum_source_{1U};
    TriggerSlope slope_{TriggerSlope::rising};
    TriggerMode mode_{TriggerMode::automatic};
    bool triggered_{};
};

// Three significant figures with an SI prefix: "1.41 V", "578 mV",
// "90.8 µV", "2.50 kHz", "998 µs". "-" for a non-finite value.
[[nodiscard]] std::string engineering(double value, const char *unit);

// The FFT: `real` and `imaginary` (the same power-of-two size) transformed
// in place, iteratively (bit reversal, then the butterflies).
void fast_fourier_transform(std::vector<double> &real, std::vector<double> &imaginary);

} // namespace pocket_reference::exhibits
