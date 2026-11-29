// SPDX-License-Identifier: MIT
#pragma once
// The claim form's rules (exhibit claim-form): what a motor claim needs
// before it can be submitted, with no user interface type in it. The form
// (claim_form.hpp) gathers the fields into ClaimFields on each change and
// shows check_claim's issues in its banner; Submit goes to the first one.
//
// Today is fixed (claim_today), so the exhibit reads the same on every day:
// the policyholder must be 17 or over on it, and the loss cannot be after
// it or more than a year before it.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pocket_reference::exhibits {

struct ClaimDate final {
    std::int32_t year{2026};
    std::uint8_t month{11U};
    std::uint8_t day{28U};
};

inline constexpr ClaimDate claim_today{2026, 11U, 28U};
inline constexpr double minimum_age = 17.0;

// The pages, in their order on the form.
enum class ClaimPage : std::uint8_t { policyholder, incident, vehicle, witnesses, documents, review };

struct ClaimFields final {
    bool policy_complete{};
    bool phone_complete{};
    std::string first_name{};
    std::string last_name{};
    std::string email{};
    std::string postcode{};
    ClaimDate birth{1986, 4U, 12U};
    ClaimDate loss{2026, 11U, 24U};
    std::string location{};
    std::string description{};
    std::string registration{};
    // Each damaged item's cost as typed; the form keeps the column's text.
    std::vector<std::string> item_costs{};
    bool confirmed{};
};

// One thing to fix: the control that holds it (its stable id), its page,
// and what to do.
struct ClaimIssue final {
    std::string_view field{};
    ClaimPage page{ClaimPage::policyholder};
    std::string message{};
};

[[nodiscard]] std::vector<ClaimIssue> check_claim(const ClaimFields &fields);

// Days since 1970-01-01 (proleptic Gregorian).
[[nodiscard]] std::int64_t day_number(ClaimDate date) noexcept;
// Whole years from `birth` to `on`.
[[nodiscard]] int age_on(ClaimDate birth, ClaimDate on) noexcept;
// "123.45" and "1,234.50" (thousands commas allowed) read as money; refuses
// a negative, more than two decimals, or anything else. `pence` gets the
// amount in pence.
[[nodiscard]] bool read_money(std::string_view text, std::int64_t &pence) noexcept;
// "£1,234.50".
[[nodiscard]] std::string money_text(std::int64_t pence);
// Whether `text` looks like name@example.com: one @, something before it,
// and a dot with something on each side after it.
[[nodiscard]] bool plausible_email(std::string_view text) noexcept;

} // namespace pocket_reference::exhibits
