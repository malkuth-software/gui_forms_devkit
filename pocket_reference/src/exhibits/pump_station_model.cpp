// SPDX-License-Identifier: MIT
#include "pump_station_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

constexpr std::size_t feed = 0U;
constexpr std::size_t mix = 1U;
constexpr std::size_t product = 2U;
constexpr std::size_t feed_pump = 0U;
constexpr std::size_t transfer_pump = 1U;
constexpr std::size_t supply_valve = 0U;
constexpr std::size_t feed_valve = 1U;
constexpr std::size_t transfer_valve = 2U;
constexpr std::size_t dispatch_valve = 3U;

// The mix tank's heat balance: degrees a second per percent of heater
// output, and the loss to the room per degree above it.
constexpr double heating_rate = 0.00012;
constexpr double loss_rate = 0.00002;
// The temperature loop's proportional gain, percent per degree.
constexpr double loop_gain = 20.0;
constexpr double alarm_hysteresis = 2.0;

// Percent of a tank a second for a flow in m3/h.
double percent_per_second(double flow) noexcept {
    const double rate = flow / 3600.0 / tank_capacity_m3 * 100.0;
    return rate;
}

// The tank's liquid volume in m3 (at least a litre, so mixing is bounded).
double volume_of(const Tank &tank) noexcept {
    const double volume = std::max(0.001, tank.level / 100.0 * tank_capacity_m3);
    return volume;
}

// A temperature after `volume` m3 at `incoming` degrees mixes into a tank
// of `held` m3 at `current`.
double mixed(double current, double held, double incoming, double volume) noexcept {
    const double result = (current * held + incoming * volume) / (held + volume);
    return result;
}

} // namespace

PumpStationModel::PumpStationModel() {
    tanks_[feed] = Tank{"T-101", "FEED", 41.0, ambient_temperature, 30.0, 95.0};
    tanks_[mix] = Tank{"T-102", "MIX", 38.0, 20.0, 10.0, 92.0};
    tanks_[product] = Tank{"T-103", "PRODUCT", 36.0, 24.0, 5.0, 90.0};
    pumps_[feed_pump] = Pump{"P-101", "Feed pump", 100.0, true, false};
    pumps_[transfer_pump] = Pump{"P-102", "Product transfer pump", 45.0, true, false};
    valves_[supply_valve] = Valve{"V-101", false};
    valves_[feed_valve] = Valve{"V-102", true};
    valves_[transfer_valve] = Valve{"V-103", true};
    valves_[dispatch_valve] = Valve{"V-104", true};
    trend_.reserve(trend_capacity);
    step(opened_at - pump_station_start);
}

double PumpStationModel::feed_flow() const noexcept {
    const Pump &pump = pumps_[feed_pump];
    const bool moving = pump.running && !pump.tripped && valves_[feed_valve].open &&
                        tanks_[feed].level > suction_level && tanks_[mix].level < 100.0;
    const double flow = moving ? pump_full_flow * pump.speed / 100.0 : 0.0;
    return flow;
}

double PumpStationModel::transfer_flow() const noexcept {
    const Pump &pump = pumps_[transfer_pump];
    const bool moving = pump.running && !pump.tripped && valves_[transfer_valve].open &&
                        tanks_[mix].level > suction_level && tanks_[product].level < 100.0;
    const double flow = moving ? pump_full_flow * pump.speed / 100.0 : 0.0;
    return flow;
}

void PumpStationModel::step(double seconds) {
    double left = std::clamp(seconds, 0.0, 3600.0);
    while (left > 0.0) {
        const double slice = std::min(1.0, left);
        advance(slice);
        left -= slice;
    }
}

// One slice of at most a second: the trip, the flows, the heat, then the
// alarms and the trend.
void PumpStationModel::advance(double seconds) {
    if (!trip_done_ && time_ + seconds >= trip_time) {
        trip_done_ = true;
        pumps_[feed_pump].tripped = true;
        pumps_[feed_pump].running = false;
        raise("P-101", "Feed pump tripped: motor overload", AlarmPriority::high);
    }
    const double into_mix = feed_flow();
    const double into_product = transfer_flow();
    const double supply = valves_[supply_valve].open && tanks_[feed].level < 100.0 ? supply_flow : 0.0;
    const double dispatch =
        valves_[dispatch_valve].open && tanks_[product].level > suction_level ? dispatch_flow : 0.0;
    // Temperatures mix before the levels move, from the volumes held.
    const double feed_volume = into_mix / 3600.0 * seconds;
    const double product_volume = into_product / 3600.0 * seconds;
    tanks_[mix].temperature =
        mixed(tanks_[mix].temperature, volume_of(tanks_[mix]), tanks_[feed].temperature, feed_volume);
    tanks_[product].temperature =
        mixed(tanks_[product].temperature, volume_of(tanks_[product]), tanks_[mix].temperature, product_volume);
    tanks_[feed].level += percent_per_second(supply - into_mix) * seconds;
    tanks_[mix].level += percent_per_second(into_mix - into_product) * seconds;
    tanks_[product].level += percent_per_second(into_product - dispatch) * seconds;
    for (Tank &tank : tanks_)
        tank.level = std::clamp(tank.level, 0.0, 100.0);
    // The loop: in automatic the output follows the error; in manual it is
    // held where the operator left it. The heater is off with an empty tank.
    if (automatic_)
        heater_output_ = heater_enabled_ ? std::clamp((setpoint_ - tanks_[mix].temperature) * loop_gain, 0.0, 100.0)
                                         : 0.0;
    const double output = tanks_[mix].level > suction_level ? heater_output_ : 0.0;
    const double gain = heating_rate * output;
    const double loss = loss_rate * (tanks_[mix].temperature - ambient_temperature);
    tanks_[mix].temperature += (gain - loss) * seconds;
    time_ += seconds;
    update_alarms();
    if (time_ >= next_sample_) {
        take_sample();
        next_sample_ += trend_period;
    }
}

void PumpStationModel::update_alarms() {
    const Tank &feed_tank = tanks_[feed];
    if (feed_tank.level < feed_tank.low_alarm)
        raise("LT-101", "Feed tank level low", AlarmPriority::medium);
    else if (feed_tank.level >= feed_tank.low_alarm + alarm_hysteresis)
        clear("LT-101");
    const Tank &mix_tank = tanks_[mix];
    if (mix_tank.level < mix_tank.low_alarm)
        raise("LT-102", "Mix tank level low: heater held off", AlarmPriority::high);
    else if (mix_tank.level >= mix_tank.low_alarm + alarm_hysteresis)
        clear("LT-102");
    if (mix_tank.temperature > setpoint_ + 8.0)
        raise("TT-102", "Mix temperature above setpoint", AlarmPriority::medium);
    else if (mix_tank.temperature <= setpoint_ + 8.0 - alarm_hysteresis)
        clear("TT-102");
    const Tank &product_tank = tanks_[product];
    if (product_tank.level > product_tank.high_alarm)
        raise("LT-103", "Product tank level high", AlarmPriority::high);
    else if (product_tank.level <= product_tank.high_alarm - alarm_hysteresis)
        clear("LT-103");
}

void PumpStationModel::raise(std::string_view tag, std::string_view description, AlarmPriority priority) {
    for (const Alarm &alarm : alarms_)
        if (alarm.tag == tag && alarm.active)
            return;
    Alarm alarm{};
    alarm.raised = time_;
    alarm.tag = std::string(tag);
    alarm.description = std::string(description);
    alarm.priority = priority;
    alarms_.push_back(std::move(alarm));
    ++alarm_revision_;
}

// The condition went away: the alarm goes inactive, and leaves the list
// once acknowledged. The trip stays until the pump is reset.
void PumpStationModel::clear(std::string_view tag) {
    for (std::size_t index = 0U; index < alarms_.size(); ++index) {
        Alarm &alarm = alarms_[index];
        if (alarm.tag != tag || !alarm.active)
            continue;
        alarm.active = false;
        if (alarm.acknowledged)
            alarms_.erase(alarms_.begin() + static_cast<std::ptrdiff_t>(index));
        ++alarm_revision_;
        return;
    }
}

void PumpStationModel::take_sample() {
    TrendSample sample{};
    sample.time = time_;
    for (std::size_t index = 0U; index < tanks_.size(); ++index)
        sample.levels[index] = tanks_[index].level;
    sample.mix_temperature = tanks_[mix].temperature;
    if (trend_.size() == trend_capacity)
        trend_.erase(trend_.begin());
    trend_.push_back(sample);
    ++trend_revision_;
}

bool PumpStationModel::start_line() {
    bool changed = false;
    for (Pump &pump : pumps_) {
        if (!pump.running && !pump.tripped) {
            pump.running = true;
            changed = true;
        }
    }
    if (!heater_enabled_) {
        heater_enabled_ = true;
        changed = true;
    }
    return changed;
}

bool PumpStationModel::stop_all() {
    bool changed = false;
    for (Pump &pump : pumps_) {
        if (pump.running) {
            pump.running = false;
            changed = true;
        }
    }
    if (heater_enabled_) {
        heater_enabled_ = false;
        changed = true;
    }
    if (agitator_) {
        agitator_ = false;
        changed = true;
    }
    return changed;
}

bool PumpStationModel::acknowledge_all() {
    bool changed = false;
    std::vector<Alarm> kept{};
    kept.reserve(alarms_.size());
    for (Alarm &alarm : alarms_) {
        if (!alarm.acknowledged) {
            alarm.acknowledged = true;
            changed = true;
        }
        if (alarm.active)
            kept.push_back(alarm);
        else
            changed = true;
    }
    alarms_ = std::move(kept);
    if (changed)
        ++alarm_revision_;
    return changed;
}

bool PumpStationModel::toggle(Equipment equipment) {
    switch (equipment) {
    case Equipment::p101:
    case Equipment::p102: {
        const std::size_t which = equipment == Equipment::p101 ? feed_pump : transfer_pump;
        Pump &pump = pumps_[which];
        if (pump.tripped) {
            pump.tripped = false;
            clear(pump.tag);
            return true;
        }
        pump.running = !pump.running;
        return true;
    }
    case Equipment::v101:
    case Equipment::v102:
    case Equipment::v103:
    case Equipment::v104: {
        const std::size_t which = static_cast<std::size_t>(equipment == Equipment::v101   ? supply_valve
                                                           : equipment == Equipment::v102 ? feed_valve
                                                           : equipment == Equipment::v103 ? transfer_valve
                                                                                          : dispatch_valve);
        valves_[which].open = !valves_[which].open;
        return true;
    }
    case Equipment::h101:
        heater_enabled_ = !heater_enabled_;
        if (!automatic_ && !heater_enabled_)
            heater_output_ = 0.0;
        return true;
    case Equipment::m102:
        agitator_ = !agitator_;
        return true;
    case Equipment::none:
        return false;
    }
    // An equipment value outside the enumeration selects nothing.
    return false;
}

void PumpStationModel::set_setpoint(double celsius) { setpoint_ = std::clamp(celsius, 20.0, 95.0); }

void PumpStationModel::set_automatic(bool automatic) { automatic_ = automatic; }

void PumpStationModel::set_pump_speed(std::size_t pump, double percent) {
    if (pump < pumps_.size())
        pumps_[pump].speed = std::clamp(percent, 0.0, 100.0);
}

void PumpStationModel::set_agitator(bool running) { agitator_ = running; }

std::size_t PumpStationModel::active_alarms() const noexcept {
    std::size_t count = 0U;
    for (const Alarm &alarm : alarms_)
        if (alarm.active)
            ++count;
    return count;
}

std::size_t PumpStationModel::unacknowledged_alarms() const noexcept {
    std::size_t count = 0U;
    for (const Alarm &alarm : alarms_)
        if (!alarm.acknowledged)
            ++count;
    return count;
}

std::string PumpStationModel::equipment_name(Equipment equipment) const {
    switch (equipment) {
    case Equipment::v101:
        return "V-101  Supply valve";
    case Equipment::p101:
        return "P-101  Feed pump";
    case Equipment::v102:
        return "V-102  Feed valve";
    case Equipment::h101:
        return "H-101  Mix heater";
    case Equipment::m102:
        return "M-102  Agitator";
    case Equipment::p102:
        return "P-102  Product transfer pump";
    case Equipment::v103:
        return "V-103  Transfer valve";
    case Equipment::v104:
        return "V-104  Dispatch valve";
    case Equipment::none:
        return "Nothing selected";
    }
    return "Nothing selected";
}

std::string PumpStationModel::equipment_state(Equipment equipment) const {
    switch (equipment) {
    case Equipment::p101:
    case Equipment::p102: {
        const Pump &pump = pumps_[equipment == Equipment::p101 ? feed_pump : transfer_pump];
        if (pump.tripped)
            return "Tripped: reset to clear the trip";
        return pump.running ? "Running at " + one_decimal(pump.speed) + " %" : "Stopped";
    }
    case Equipment::v101:
        return valves_[supply_valve].open ? "Open" : "Closed";
    case Equipment::v102:
        return valves_[feed_valve].open ? "Open" : "Closed";
    case Equipment::v103:
        return valves_[transfer_valve].open ? "Open" : "Closed";
    case Equipment::v104:
        return valves_[dispatch_valve].open ? "Open" : "Closed";
    case Equipment::h101:
        if (!heater_enabled_)
            return "Off";
        return std::string(automatic_ ? "Automatic" : "Manual") + ", output " + one_decimal(heater_output_) + " %";
    case Equipment::m102:
        return agitator_ ? "Running" : "Stopped";
    case Equipment::none:
        return "Click a pump, valve, the heater or the agitator";
    }
    return {};
}

std::string PumpStationModel::equipment_action(Equipment equipment) const {
    switch (equipment) {
    case Equipment::p101:
    case Equipment::p102: {
        const Pump &pump = pumps_[equipment == Equipment::p101 ? feed_pump : transfer_pump];
        if (pump.tripped)
            return "Reset trip";
        return pump.running ? "Stop" : "Start";
    }
    case Equipment::v101:
    case Equipment::v102:
    case Equipment::v103:
    case Equipment::v104:
        return equipment_state(equipment) == "Open" ? "Close" : "Open";
    case Equipment::h101:
        return heater_enabled_ ? "Switch off" : "Switch on";
    case Equipment::m102:
        return agitator_ ? "Stop" : "Start";
    case Equipment::none:
        return "Select";
    }
    return "Select";
}

std::string clock_text(double seconds) {
    const long whole = static_cast<long>(std::floor(seconds));
    const long day = whole % 86400L;
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "%02ld:%02ld:%02ld", day / 3600L, day / 60L % 60L, day % 60L);
    return std::string(text.data());
}

std::string one_decimal(double value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%.1f", value);
    return std::string(text.data());
}

} // namespace pocket_reference::exhibits
