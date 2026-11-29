// SPDX-License-Identifier: MIT
#include "signal_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

constexpr double two_pi = 6.283185307179586;
// Each channel's noise, volts (the sum of two uniform draws, so at most
// twice this).
constexpr std::array<double, channel_count> noise_amplitude{{0.018, 0.015, 0.01, 0.008}};
// How far an acquisition looks for its trigger, seconds, and at what step.
constexpr double trigger_window = 0.02;
constexpr double trigger_step = 1e-6;

double pulse(double time) noexcept {
    constexpr double period = 400e-6;
    constexpr double high_time = 0.4 * period;
    constexpr double edge = 4.4e-6;
    constexpr double low = -0.05;
    constexpr double high = 3.4;
    const double phase = time - std::floor(time / period) * period;
    if (phase < high_time)
        return high + (low - high) * std::exp(-phase / edge);
    return low + (high - low) * std::exp(-(phase - high_time) / edge);
}

double ring(double time) noexcept {
    constexpr double period = 1e-3;
    const double phase = time - std::floor(time / period) * period;
    return 0.48 * std::exp(-phase / 180e-6) * std::sin(two_pi * 8690.0 * phase);
}

bool louder(const SpectrumPeak &left, const SpectrumPeak &right) noexcept { return left.level > right.level; }
bool lower(const SpectrumPeak &left, const SpectrumPeak &right) noexcept { return left.frequency < right.frequency; }

} // namespace

SignalModel::SignalModel() {
    for (std::vector<double> &record : records_)
        record.assign(record_points, 0.0);
    spectrum_.assign(spectrum_points / 2U + 1U, -120.0);
    static_cast<void>(acquire());
}

double SignalModel::clean_signal(std::size_t channel, double time) noexcept {
    switch (channel) {
    case 0U:
        return 2.05 * std::sin(two_pi * 1000.0 * time);
    case 1U:
        return pulse(time);
    case 2U:
        return 1.2 * std::sin(two_pi * 10000.0 * time);
    case 3U:
        return ring(time);
    default:
        return 0.0;
    }
}

double SignalModel::noise() noexcept {
    std::uint64_t state = noise_state_;
    state ^= state >> 12U;
    state ^= state << 25U;
    state ^= state >> 27U;
    noise_state_ = state;
    const std::uint64_t mixed = state * 0x2545F4914F6CDD1DULL;
    const double unit = static_cast<double>(mixed >> 11U) * (1.0 / 9007199254740992.0);
    return unit * 2.0 - 1.0;
}

double SignalModel::sample_interval() const noexcept {
    return seconds_per_division() * divisions_across / static_cast<double>(record_points);
}

void SignalModel::set_time_base(std::size_t index) noexcept { time_base_ = std::min(index, time_bases.size() - 1U); }

void SignalModel::set_position(double divisions) noexcept {
    if (std::isfinite(divisions))
        position_ = std::clamp(divisions, -divisions_across / 2.0, divisions_across / 2.0);
}

void SignalModel::set_trigger_source(std::size_t channel) noexcept {
    if (channel < channel_count)
        trigger_source_ = channel;
}

void SignalModel::set_trigger_level(double volts) noexcept {
    if (std::isfinite(volts))
        trigger_level_ = std::clamp(volts, -20.0, 20.0);
}

void SignalModel::set_shown(std::size_t channel, bool shown) noexcept {
    if (channel < channel_count)
        channels_[channel].shown = shown;
}

void SignalModel::set_scale(std::size_t channel, std::size_t scale) noexcept {
    if (channel < channel_count)
        channels_[channel].scale = std::min(scale, volt_scales.size() - 1U);
}

void SignalModel::set_spectrum_source(std::size_t channel) noexcept {
    if (channel < channel_count)
        spectrum_source_ = channel;
}

bool SignalModel::find_trigger(double from, double window, double step, double &found) const noexcept {
    double previous = clean_signal(trigger_source_, from);
    const std::size_t steps = static_cast<std::size_t>(window / step);
    for (std::size_t index = 1U; index <= steps; ++index) {
        const double time = from + static_cast<double>(index) * step;
        const double value = clean_signal(trigger_source_, time);
        const bool crossed = slope_ == TriggerSlope::rising
                                 ? previous < trigger_level_ && value >= trigger_level_
                                 : previous > trigger_level_ && value <= trigger_level_;
        if (crossed) {
            const double fraction = (trigger_level_ - previous) / (value - previous);
            found = time - step + step * std::clamp(fraction, 0.0, 1.0);
            return true;
        }
        previous = value;
    }
    return false;
}

bool SignalModel::acquire() {
    // The instrument's clock moves on by an irregular amount, so a free
    // run lands at a different phase each time.
    clock_ += 0.0371 + 0.0000173 * static_cast<double>(acquisitions_ % 7U);
    const double interval = sample_interval();
    double trigger = 0.0;
    const bool found = find_trigger(clock_, trigger_window, std::min(interval, trigger_step), trigger);
    if (!found && mode_ != TriggerMode::automatic)
        return false;
    triggered_ = found;
    const double trigger_at = found ? trigger : clock_ + interval * static_cast<double>(record_points) / 2.0;
    record_start_ = trigger_at - (divisions_across / 2.0 + position_) * seconds_per_division();
    for (std::size_t channel = 0U; channel < channel_count; ++channel) {
        std::vector<double> &record = records_[channel];
        record.resize(record_points);
        for (std::size_t index = 0U; index < record_points; ++index) {
            const double time = record_start_ + static_cast<double>(index) * interval;
            record[index] = clean_signal(channel, time) + noise_amplitude[channel] * (noise() + noise());
        }
    }
    take_spectrum(trigger_at);
    ++acquisitions_;
    return true;
}

void SignalModel::take_spectrum(double from) {
    std::vector<double> real(spectrum_points, 0.0);
    std::vector<double> imaginary(spectrum_points, 0.0);
    double window_sum = 0.0;
    const double last = static_cast<double>(spectrum_points - 1U);
    for (std::size_t index = 0U; index < spectrum_points; ++index) {
        const double weight = 0.5 - 0.5 * std::cos(two_pi * static_cast<double>(index) / last);
        const double time = from + static_cast<double>(index) / spectrum_rate;
        const double value =
            clean_signal(spectrum_source_, time) + noise_amplitude[spectrum_source_] * (noise() + noise());
        real[index] = value * weight;
        window_sum += weight;
    }
    fast_fourier_transform(real, imaginary);
    const std::size_t bins = spectrum_points / 2U + 1U;
    spectrum_.resize(bins);
    for (std::size_t bin = 0U; bin < bins; ++bin) {
        const double magnitude = std::hypot(real[bin], imaginary[bin]) / window_sum;
        // A sine's peak amplitude is twice its bin's magnitude; its RMS that
        // over the square root of two. The DC bin is its own value.
        const double rms = bin == 0U ? magnitude : magnitude * 2.0 / std::sqrt(2.0);
        spectrum_[bin] = 20.0 * std::log10(std::max(rms, 1e-6));
    }
    peaks_.clear();
    std::vector<SpectrumPeak> candidates;
    for (std::size_t bin = 2U; bin + 1U < bins; ++bin) {
        if (spectrum_[bin] >= spectrum_[bin - 1U] && spectrum_[bin] > spectrum_[bin + 1U] && spectrum_[bin] > -40.0)
            candidates.push_back(SpectrumPeak{static_cast<double>(bin) * bin_width(), spectrum_[bin]});
    }
    std::sort(candidates.begin(), candidates.end(), louder);
    for (std::size_t index = 0U; index < candidates.size() && index < 3U; ++index)
        peaks_.push_back(candidates[index]);
    std::sort(peaks_.begin(), peaks_.end(), lower);
}

Measurements SignalModel::measure(std::size_t channel) const {
    Measurements result{};
    if (channel >= channel_count || records_[channel].empty())
        return result;
    const std::vector<double> &record = records_[channel];
    const double interval = sample_interval();
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    double sum = 0.0;
    double squares = 0.0;
    for (const double value : record) {
        low = std::min(low, value);
        high = std::max(high, value);
        sum += value;
        squares += value * value;
    }
    const double count = static_cast<double>(record.size());
    result.mean = sum / count;
    result.rms = std::sqrt(squares / count);
    result.peak_to_peak = high - low;
    if (!(result.peak_to_peak > 1e-6))
        return result;
    // Rising crossings of the middle, with a tenth of the swing as
    // hysteresis so the noise does not count.
    const double middle = (high + low) / 2.0;
    const double hysteresis = result.peak_to_peak * 0.1;
    std::vector<double> rising;
    bool above = record.front() > middle;
    std::size_t last_below = record.front() <= middle ? 0U : record.size();
    for (std::size_t index = 0U; index < record.size(); ++index) {
        const double value = record[index];
        if (value <= middle)
            last_below = index;
        if (!above && value > middle + hysteresis / 2.0) {
            above = true;
            if (last_below + 1U < record.size()) {
                const double before = record[last_below];
                const double after = record[last_below + 1U];
                const double fraction = after != before ? (middle - before) / (after - before) : 0.0;
                rising.push_back((static_cast<double>(last_below) + std::clamp(fraction, 0.0, 1.0)) * interval);
            }
        } else if (above && value < middle - hysteresis / 2.0) {
            above = false;
        }
    }
    if (rising.size() >= 2U) {
        result.periodic = true;
        result.period = (rising.back() - rising.front()) / static_cast<double>(rising.size() - 1U);
        result.frequency = 1.0 / result.period;
        // The duty over whole periods.
        const std::size_t first = static_cast<std::size_t>(std::ceil(rising.front() / interval));
        const std::size_t last = std::min(record.size(), static_cast<std::size_t>(std::floor(rising.back() / interval)));
        std::size_t high_samples = 0U;
        for (std::size_t index = first; index < last; ++index) {
            if (record[index] > middle)
                ++high_samples;
        }
        if (last > first)
            result.duty = static_cast<double>(high_samples) / static_cast<double>(last - first);
    }
    // The rise time of the first rising edge: from its tenth to its ninth
    // tenth of the swing.
    if (!rising.empty()) {
        const double tenth = low + result.peak_to_peak * 0.1;
        const double ninth = low + result.peak_to_peak * 0.9;
        const std::size_t centre = std::min(record.size() - 1U, static_cast<std::size_t>(rising.front() / interval));
        std::size_t start = centre;
        while (start > 0U && record[start] > tenth)
            --start;
        std::size_t end = centre;
        while (end + 1U < record.size() && record[end] < ninth)
            ++end;
        if (record[start] <= tenth && record[end] >= ninth && end > start)
            result.rise_time = static_cast<double>(end - start) * interval;
    }
    return result;
}

void SignalModel::autoset() {
    // Each channel's swing over ten milliseconds picks its scale (the
    // smallest that keeps the swing within three divisions); the trigger
    // source's crossings pick the time base (the shortest that shows two
    // periods); the trigger level goes to the source's middle.
    constexpr double span = 0.01;
    constexpr double step = 1e-6;
    const std::size_t steps = static_cast<std::size_t>(span / step);
    double source_low = 0.0;
    double source_high = 0.0;
    for (std::size_t channel = 0U; channel < channel_count; ++channel) {
        double low = std::numeric_limits<double>::infinity();
        double high = -std::numeric_limits<double>::infinity();
        for (std::size_t index = 0U; index < steps; ++index) {
            const double value = clean_signal(channel, clock_ + static_cast<double>(index) * step);
            low = std::min(low, value);
            high = std::max(high, value);
        }
        std::size_t scale = volt_scales.size() - 1U;
        for (std::size_t candidate = 0U; candidate < volt_scales.size(); ++candidate) {
            if ((high - low) / volt_scales[candidate] <= 3.0) {
                scale = candidate;
                break;
            }
        }
        channels_[channel].scale = scale;
        if (channel == trigger_source_) {
            source_low = low;
            source_high = high;
        }
    }
    const double middle = (source_low + source_high) / 2.0;
    std::size_t crossings = 0U;
    double previous = clean_signal(trigger_source_, clock_);
    for (std::size_t index = 1U; index < steps; ++index) {
        const double value = clean_signal(trigger_source_, clock_ + static_cast<double>(index) * step);
        if (previous < middle && value >= middle)
            ++crossings;
        previous = value;
    }
    const double frequency = static_cast<double>(crossings) / span;
    time_base_ = time_bases.size() - 1U;
    for (std::size_t candidate = 0U; candidate < time_bases.size(); ++candidate) {
        if (time_bases[candidate] * divisions_across * frequency >= 2.0) {
            time_base_ = candidate;
            break;
        }
    }
    trigger_level_ = std::round(middle * 100.0) / 100.0;
    position_ = 0.0;
    mode_ = TriggerMode::automatic;
    static_cast<void>(acquire());
}

std::string engineering(double value, const char *unit) {
    if (!std::isfinite(value))
        return "-";
    static constexpr std::array<const char *, 8> prefixes{{"p", "n", "µ", "m", "", "k", "M", "G"}};
    const double magnitude = std::fabs(value);
    int group = 0;
    if (magnitude > 0.0)
        group = static_cast<int>(std::floor(std::log10(magnitude) / 3.0));
    group = std::clamp(group, -4, 3);
    double scaled = value / std::pow(1000.0, group);
    int decimals = 2;
    if (std::fabs(scaled) >= 100.0)
        decimals = 0;
    else if (std::fabs(scaled) >= 10.0)
        decimals = 1;
    // 999.6 rounds to 1000: the next prefix up.
    const double rounded = std::round(std::fabs(scaled) * std::pow(10.0, decimals)) / std::pow(10.0, decimals);
    if (rounded >= 1000.0 && group < 3) {
        ++group;
        scaled /= 1000.0;
        decimals = 2;
    }
    std::array<char, 48> text{};
    std::snprintf(text.data(), text.size(), "%.*f %s%s", decimals, scaled,
                  prefixes[static_cast<std::size_t>(group + 4)], unit);
    return std::string(text.data());
}

void fast_fourier_transform(std::vector<double> &real, std::vector<double> &imaginary) {
    const std::size_t size = real.size();
    if (size < 2U || imaginary.size() != size || (size & (size - 1U)) != 0U)
        return;
    // Bit reversal.
    for (std::size_t index = 1U, reversed = 0U; index < size; ++index) {
        std::size_t bit = size >> 1U;
        for (; (reversed & bit) != 0U; bit >>= 1U)
            reversed ^= bit;
        reversed ^= bit;
        if (index < reversed) {
            std::swap(real[index], real[reversed]);
            std::swap(imaginary[index], imaginary[reversed]);
        }
    }
    // The butterflies, a stage per doubling.
    for (std::size_t length = 2U; length <= size; length <<= 1U) {
        const double angle = -two_pi / static_cast<double>(length);
        const double step_real = std::cos(angle);
        const double step_imaginary = std::sin(angle);
        for (std::size_t start = 0U; start < size; start += length) {
            double turn_real = 1.0;
            double turn_imaginary = 0.0;
            for (std::size_t offset = 0U; offset < length / 2U; ++offset) {
                const std::size_t even = start + offset;
                const std::size_t odd = even + length / 2U;
                const double odd_real = real[odd] * turn_real - imaginary[odd] * turn_imaginary;
                const double odd_imaginary = real[odd] * turn_imaginary + imaginary[odd] * turn_real;
                real[odd] = real[even] - odd_real;
                imaginary[odd] = imaginary[even] - odd_imaginary;
                real[even] += odd_real;
                imaginary[even] += odd_imaginary;
                const double next_real = turn_real * step_real - turn_imaginary * step_imaginary;
                turn_imaginary = turn_real * step_imaginary + turn_imaginary * step_real;
                turn_real = next_real;
            }
        }
    }
}

} // namespace pocket_reference::exhibits
