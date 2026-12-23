// SPDX-License-Identifier: MIT
#pragma once
// The pump station (exhibit pump-station-desk): line 2's batch
// blending, simulated. Three tanks in a row, feed T-101, mix T-102 and
// product T-103; feed pump P-101 between the first two through V-102,
// transfer pump P-102 between the last two through V-103; the supply valve
// V-101 into T-101 and the dispatch valve V-104 out of T-103; heater H-101
// and agitator M-102 in the mix tank, the heater on a temperature loop
// (TIC-102) in automatic. No user interface type appears here: the window
// (pump_station_desk.hpp) shows the state and sends the commands.
//
// Time is station seconds. step(seconds) integrates in steps of at most one
// second, so the result does not depend on how the caller slices time. The
// model starts at 06:00:00 and is advanced to 06:30:00 when made, so the
// trend holds half an hour; at 06:12:40 P-101 trips (motor overload), the
// line's standing fault, and T-101 falls below its low alarm before that.
//
// Units: a tank's level in percent of its 200 m3; flows in m3/h; a pump's
// speed in percent, 100 % moving 12 m3/h; temperatures in degrees Celsius.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference::exhibits {

inline constexpr double tank_capacity_m3 = 200.0;
inline constexpr double pump_full_flow = 12.0;
inline constexpr double supply_flow = 9.0;
inline constexpr double dispatch_flow = 4.0;
inline constexpr double ambient_temperature = 18.0;
// A tank below this level feeds nothing (the pumps' suction).
inline constexpr double suction_level = 2.0;
// The trend: one sample a station minute, an hour kept.
inline constexpr double trend_period = 60.0;
inline constexpr std::size_t trend_capacity = 60U;
inline constexpr double pump_station_start = 6.0 * 3600.0;
inline constexpr double opened_at = 6.5 * 3600.0;
inline constexpr double trip_time = 6.0 * 3600.0 + 12.0 * 60.0 + 40.0;

struct Tank final {
    std::string_view tag{};
    std::string_view role{};
    double level{};
    double temperature{ambient_temperature};
    double low_alarm{};
    double high_alarm{};
};

struct Pump final {
    std::string_view tag{};
    std::string_view role{};
    double speed{};
    bool running{};
    bool tripped{};
};

struct Valve final {
    std::string_view tag{};
    bool open{};
};

// What the operator can select on the mimic.
enum class Equipment : std::uint8_t { v101, p101, v102, h101, m102, p102, v103, v104, none };

enum class AlarmPriority : std::uint8_t { low, medium, high };

// One alarm: raised at `raised` (station seconds), active while its condition
// holds, acknowledged by the operator. A cleared, acknowledged alarm is
// dropped from the list.
struct Alarm final {
    double raised{};
    std::string tag{};
    std::string description{};
    AlarmPriority priority{AlarmPriority::medium};
    bool active{true};
    bool acknowledged{};
};

// One trend sample: the three levels and the mix temperature.
struct TrendSample final {
    double time{};
    std::array<double, 3> levels{};
    double mix_temperature{};
};

class PumpStationModel final {
  public:
    // At 06:00:00, then advanced to 06:30:00 (opened_at).
    PumpStationModel();

    // Advances `seconds` of station time (at most an hour; more is cut).
    void step(double seconds);

    // Operator commands. Each returns whether it changed anything.
    bool start_line();
    bool stop_all();
    bool acknowledge_all();
    // A click on the mimic's equipment: a pump starts or stops (a tripped
    // pump's trip is reset, and it stays stopped), a valve opens or closes,
    // the heater goes between automatic and off, the agitator starts or
    // stops.
    bool toggle(Equipment equipment);
    void set_setpoint(double celsius);
    void set_automatic(bool automatic);
    void set_pump_speed(std::size_t pump, double percent);
    void set_agitator(bool running);

    [[nodiscard]] double time() const noexcept { return time_; }
    [[nodiscard]] const std::array<Tank, 3> &tanks() const & noexcept { return tanks_; }
    const std::array<Tank, 3> &tanks() const && = delete;
    [[nodiscard]] const std::array<Pump, 2> &pumps() const & noexcept { return pumps_; }
    const std::array<Pump, 2> &pumps() const && = delete;
    [[nodiscard]] const std::array<Valve, 4> &valves() const & noexcept { return valves_; }
    const std::array<Valve, 4> &valves() const && = delete;
    [[nodiscard]] double setpoint() const noexcept { return setpoint_; }
    [[nodiscard]] bool automatic() const noexcept { return automatic_; }
    [[nodiscard]] double heater_output() const noexcept { return heater_output_; }
    [[nodiscard]] bool agitator() const noexcept { return agitator_; }
    // The flows through FT-101 (P-101) and FT-102 (P-102), m3/h.
    [[nodiscard]] double feed_flow() const noexcept;
    [[nodiscard]] double transfer_flow() const noexcept;
    [[nodiscard]] const std::vector<Alarm> &alarms() const & noexcept { return alarms_; }
    const std::vector<Alarm> &alarms() const && = delete;
    // Counts up whenever the alarm list changes (a raise, a clear, an
    // acknowledgement), so a view rebuilds its rows only then.
    [[nodiscard]] std::uint64_t alarm_revision() const noexcept { return alarm_revision_; }
    [[nodiscard]] std::size_t active_alarms() const noexcept;
    [[nodiscard]] std::size_t unacknowledged_alarms() const noexcept;
    // Oldest first, at most trend_capacity.
    [[nodiscard]] const std::vector<TrendSample> &trend() const & noexcept { return trend_; }
    const std::vector<TrendSample> &trend() const && = delete;
    [[nodiscard]] std::uint64_t trend_revision() const noexcept { return trend_revision_; }

    // "P-102  Product transfer pump" and its state ("Running", "Tripped:
    // reset to restart", ...), and the action a toggle takes ("Stop").
    [[nodiscard]] std::string equipment_name(Equipment equipment) const;
    [[nodiscard]] std::string equipment_state(Equipment equipment) const;
    [[nodiscard]] std::string equipment_action(Equipment equipment) const;

  private:
    void advance(double seconds);
    void update_alarms();
    void raise(std::string_view tag, std::string_view description, AlarmPriority priority);
    void clear(std::string_view tag);
    void take_sample();

    std::array<Tank, 3> tanks_{};
    std::array<Pump, 2> pumps_{};
    std::array<Valve, 4> valves_{};
    std::vector<Alarm> alarms_{};
    std::vector<TrendSample> trend_{};
    double time_{pump_station_start};
    double next_sample_{pump_station_start};
    double setpoint_{65.0};
    double heater_output_{};
    bool automatic_{true};
    bool heater_enabled_{true};
    bool agitator_{true};
    bool trip_done_{};
    std::uint64_t alarm_revision_{};
    std::uint64_t trend_revision_{};
};

// "06:30:00" for station seconds.
[[nodiscard]] std::string clock_text(double seconds);
// "28.1" for 28.14 (one decimal).
[[nodiscard]] std::string one_decimal(double value);

} // namespace pocket_reference::exhibits
