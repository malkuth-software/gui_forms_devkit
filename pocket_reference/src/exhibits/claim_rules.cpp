// SPDX-License-Identifier: MIT
#include "claim_rules.hpp"

#include <array>
#include <cstdio>
#include <utility>

namespace pocket_reference::exhibits {
namespace {

bool blank(std::string_view text) noexcept {
    for (const char c : text) {
        if (c != ' ' && c != '\t')
            return false;
    }
    return true;
}

void add(std::vector<ClaimIssue> &issues, std::string_view field, ClaimPage page, std::string message) {
    issues.push_back(ClaimIssue{field, page, std::move(message)});
}

} // namespace

std::int64_t day_number(ClaimDate date) noexcept {
    // Howard Hinnant's days_from_civil.
    const std::int64_t month = date.month;
    const std::int64_t year = static_cast<std::int64_t>(date.year) - (month <= 2 ? 1 : 0);
    const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
    const std::int64_t year_of_era = year - era * 400;
    const std::int64_t day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + date.day - 1;
    const std::int64_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 719468;
}

int age_on(ClaimDate birth, ClaimDate on) noexcept {
    int years = on.year - birth.year;
    if (on.month < birth.month || (on.month == birth.month && on.day < birth.day))
        --years;
    return years;
}

bool read_money(std::string_view text, std::int64_t &pence) noexcept {
    std::size_t at = 0U;
    while (at < text.size() && text[at] == ' ')
        ++at;
    if (at < text.size() && text[at] == '\xC2' && at + 1U < text.size() && text[at + 1U] == '\xA3')
        at += 2U; // a leading pound sign
    std::int64_t whole = 0;
    std::size_t digits = 0U;
    for (; at < text.size() && (text[at] == ',' || (text[at] >= '0' && text[at] <= '9')); ++at) {
        if (text[at] == ',')
            continue;
        whole = whole * 10 + (text[at] - '0');
        ++digits;
        if (whole > 100000000)
            return false;
    }
    std::int64_t fraction = 0;
    std::size_t decimals = 0U;
    if (at < text.size() && text[at] == '.') {
        for (++at; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at) {
            fraction = fraction * 10 + (text[at] - '0');
            ++decimals;
        }
        if (decimals == 0U || decimals > 2U)
            return false;
    }
    while (at < text.size() && text[at] == ' ')
        ++at;
    if (digits == 0U || at != text.size())
        return false;
    if (decimals == 1U)
        fraction *= 10;
    pence = whole * 100 + fraction;
    return true;
}

std::string money_text(std::int64_t pence) {
    const std::int64_t whole = pence / 100;
    const std::int64_t fraction = pence % 100;
    std::string digits = std::to_string(whole);
    std::string grouped;
    for (std::size_t index = 0U; index < digits.size(); ++index) {
        if (index > 0U && (digits.size() - index) % 3U == 0U)
            grouped.push_back(',');
        grouped.push_back(digits[index]);
    }
    std::array<char, 8> tail{};
    std::snprintf(tail.data(), tail.size(), ".%02d", static_cast<int>(fraction));
    return "£" + grouped + tail.data();
}

bool plausible_email(std::string_view text) noexcept {
    const std::size_t at = text.find('@');
    if (at == std::string_view::npos || at == 0U || text.find('@', at + 1U) != std::string_view::npos)
        return false;
    if (text.find(' ') != std::string_view::npos)
        return false;
    const std::string_view domain = text.substr(at + 1U);
    const std::size_t dot = domain.rfind('.');
    return dot != std::string_view::npos && dot > 0U && dot + 1U < domain.size();
}

std::vector<ClaimIssue> check_claim(const ClaimFields &fields) {
    std::vector<ClaimIssue> issues;
    if (!fields.policy_complete)
        add(issues, "claim.policy", ClaimPage::policyholder, "Enter the policy number as MX-000000-00.");
    if (blank(fields.first_name))
        add(issues, "claim.first", ClaimPage::policyholder, "Enter the first name.");
    if (blank(fields.last_name))
        add(issues, "claim.last", ClaimPage::policyholder, "Enter the last name.");
    if (!fields.phone_complete)
        add(issues, "claim.phone", ClaimPage::policyholder, "Enter all ten digits of the number.");
    if (!plausible_email(fields.email))
        add(issues, "claim.email", ClaimPage::policyholder, "Enter an address like name@example.com.");
    if (blank(fields.postcode))
        add(issues, "claim.postcode", ClaimPage::policyholder, "Enter the postcode.");
    if (age_on(fields.birth, claim_today) < static_cast<int>(minimum_age))
        add(issues, "claim.birth", ClaimPage::policyholder, "The policyholder must be 17 or over.");
    const std::int64_t today = day_number(claim_today);
    const std::int64_t loss = day_number(fields.loss);
    if (loss > today)
        add(issues, "claim.loss", ClaimPage::incident, "The date of loss cannot be after today.");
    else if (today - loss > 365)
        add(issues, "claim.loss", ClaimPage::incident, "A loss more than a year ago needs a call to the team.");
    if (blank(fields.location))
        add(issues, "claim.location", ClaimPage::incident, "Say where it happened.");
    if (blank(fields.description))
        add(issues, "claim.description", ClaimPage::incident, "Describe what happened.");
    if (blank(fields.registration))
        add(issues, "claim.registration", ClaimPage::vehicle, "Enter the vehicle's registration.");
    if (fields.item_costs.empty()) {
        add(issues, "claim.items", ClaimPage::vehicle, "List at least one damaged item.");
    } else {
        for (std::size_t index = 0U; index < fields.item_costs.size(); ++index) {
            std::int64_t pence = 0;
            if (!read_money(fields.item_costs[index], pence) || pence == 0) {
                add(issues, "claim.items", ClaimPage::vehicle,
                    "Give item " + std::to_string(index + 1U) + " a cost, like 120.00.");
                break;
            }
        }
    }
    if (!fields.confirmed)
        add(issues, "claim.confirm", ClaimPage::policyholder, "Confirm the details are correct.");
    return issues;
}

} // namespace pocket_reference::exhibits
