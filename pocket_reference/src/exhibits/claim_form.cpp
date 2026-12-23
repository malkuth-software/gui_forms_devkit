// SPDX-License-Identifier: MIT
#include "claim_form.hpp"

#include "claim_rules.hpp"
#include "exhibit_parts.hpp"

#include <gui_forms/binding/value/binding_value.hpp>
#include <gui_forms/controls/button.hpp>
#include <gui_forms/controls/check_box.hpp>
#include <gui_forms/controls/combo_box.hpp>
#include <gui_forms/controls/data_grid_view.hpp>
#include <gui_forms/controls/date_time_picker.hpp>
#include <gui_forms/controls/group_box.hpp>
#include <gui_forms/controls/info_banner.hpp>
#include <gui_forms/controls/list_view.hpp>
#include <gui_forms/controls/masked_text_box.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/panel.hpp>
#include <gui_forms/controls/radio_button.hpp>
#include <gui_forms/controls/tab_control.hpp>
#include <gui_forms/controls/tab_page.hpp>
#include <gui_forms/controls/text_box.hpp>
#include <gui_forms/event/event/event.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <stxlib/optional.hpp>
#include <utility>
#include <vector>

namespace pocket_reference::exhibits {
namespace {

constexpr double header_height = 62.0;
constexpr double banner_height = 50.0;
constexpr double footer_height = 60.0;
// The two columns of a page: label and field, left then right.
constexpr double label_left = 20.0;
constexpr double field_left = 168.0;
constexpr double label_right = 448.0;
constexpr double field_right = 596.0;
constexpr double field_width = 240.0;
constexpr double row_step = 38.0;
constexpr double first_row = 18.0;

constexpr std::array<std::string_view, 6> page_titles{
    {"Policyholder", "Incident", "Vehicle and damage", "Witnesses", "Documents", "Review"}};
constexpr std::array<std::string_view, 4> document_names{
    {"Photographs of the damage", "Repair estimate", "Police report", "Copy of driving licence"}};

struct ItemRow final {
    std::string_view item;
    std::string_view work;
    std::string_view cost;
};
constexpr std::array<ItemRow, 3> first_items{{
    {"Front bumper", "Replace and paint", "420.00"},
    {"Nearside headlamp", "Replace", "285.50"},
    {"Bonnet", "Repair and paint", "610.00"},
}};

double row_y(int row) noexcept { return first_row + row_step * static_cast<double>(row); }

std::vector<std::string> strings_of(std::initializer_list<std::string_view> names) {
    std::vector<std::string> made;
    made.reserve(names.size());
    for (const std::string_view name : names)
        made.emplace_back(name);
    return made;
}

ClaimDate claim_date(const gf::DateTimeValue &value) noexcept {
    const ClaimDate date{value.year, value.month, value.day};
    return date;
}

class SyncScope final {
  public:
    explicit SyncScope(bool &flag) noexcept : flag_(flag) { flag_ = true; }
    ~SyncScope() { flag_ = false; }
    SyncScope(const SyncScope &) = delete;
    SyncScope &operator=(const SyncScope &) = delete;

  private:
    bool &flag_;
};

class ClaimForm final : public gf::Panel {
  public:
    explicit ClaimForm(gf::StableId stable_id) : gf::Panel(std::move(stable_id)) {}

    void build() {
        const double width = claim_form_size.width;
        const double height = claim_form_size.height;
        const SyncScope building(syncing_);
        build_header(width);
        banner_ = gf::make_control<gf::InfoBanner>(gf::StableId("claim.banner"));
        (*banner_).closable = false;
        (*banner_).severity = gf::NoticeSeverity::warning;
        (*banner_).anchor = anchor_top_wide;
        add_at(*this, banner_, gf::Rect{0.0, header_height, width, banner_height});

        tabs_ = gf::make_control<gf::TabControl>(gf::StableId("claim.pages"));
        (*tabs_).anchor = anchor_all;
        add_at(*this, tabs_,
               gf::Rect{0.0, header_height + banner_height + 2.0, width,
                        height - header_height - banner_height - 2.0 - footer_height});
        build_policyholder();
        build_incident();
        build_vehicle();
        build_witnesses();
        build_documents();
        build_review();
        build_footer(width, height);
        subscribe();
        recheck();
    }

  private:
    // -- building ----------------------------------------------------------------

    std::shared_ptr<gf::TabPage> add_page(std::size_t index) {
        std::shared_ptr<gf::TabPage> page = gf::make_control<gf::TabPage>(
            gf::StableId("claim.page." + std::to_string(index)), std::string(page_titles[index]));
        (*tabs_).add_page(page);
        return page;
    }

    static void caption(gf::Control &page, std::string id, std::string text, double x, double y) {
        add_at(page, make_label(std::move(id), std::move(text), 12.0), gf::Rect{x, y + 4.0, field_left - label_left - 8.0, 20.0});
    }

    static std::shared_ptr<gf::TextBox> text_box(gf::Control &page, std::string id, std::string text, gf::Rect bounds) {
        std::shared_ptr<gf::TextBox> made = gf::make_control<gf::TextBox>(gf::StableId(std::move(id)), std::move(text));
        add_at(page, made, bounds);
        return made;
    }

    static std::shared_ptr<gf::ComboBox> combo(gf::Control &page, std::string id, std::vector<std::string> items,
                                               std::size_t selected, gf::Rect bounds) {
        std::shared_ptr<gf::ComboBox> made = gf::make_control<gf::ComboBox>(gf::StableId(std::move(id)));
        (*made).drop_down_style = gf::ComboBoxStyle::drop_down_list;
        (*made).items = std::move(items);
        (*made).selected_index = stxlib::Optional<std::size_t>::of(selected);
        add_at(page, made, bounds);
        return made;
    }

    static gf::Rect left_field(int row, double width = field_width) noexcept {
        const gf::Rect bounds{field_left, row_y(row), width, 26.0};
        return bounds;
    }
    static gf::Rect right_field(int row, double width = field_width) noexcept {
        const gf::Rect bounds{field_right, row_y(row), width, 26.0};
        return bounds;
    }

    void build_header(double width) {
        header_ = gf::make_control<gf::Panel>(gf::StableId("claim.header"));
        (*header_).anchor = anchor_top_wide;
        add_at(*this, header_, gf::Rect{0.0, 0.0, width, header_height});
        add_at(*header_, make_label("claim.title", "New motor claim", 13.0, 700), gf::Rect{20.0, 10.0, 400.0, 22.0});
        reference_ = make_label("claim.reference", "", 12.0);
        add_at(*header_, reference_, gf::Rect{20.0, 34.0, width - 40.0, 20.0});
    }

    void build_policyholder() {
        std::shared_ptr<gf::TabPage> page_pointer = add_page(0U);
        gf::TabPage &page = *page_pointer;
        caption(page, "claim.policy.caption", "Policy number", label_left, row_y(0));
        policy_ = gf::make_control<gf::MaskedTextBox>(gf::StableId("claim.policy"), ">LL-000000-00");
        (*policy_).accessible_name = "Policy number";
        add_at(page, policy_, left_field(0));
        static_cast<void>((*policy_).place_text("MX-482913-07"));
        caption(page, "claim.title.caption", "Title", label_left, row_y(1));
        title_ = combo(page, "claim.title.choice", strings_of({"Mr", "Mrs", "Ms", "Mx", "Dr"}), 4U, left_field(1, 94.0));
        caption(page, "claim.first.caption", "First name", label_left, row_y(2));
        first_ = text_box(page, "claim.first", "Ada", left_field(2));
        caption(page, "claim.phone.caption", "Telephone", label_left, row_y(3));
        phone_ = gf::make_control<gf::MaskedTextBox>(gf::StableId("claim.phone"), "(+00) 0000 000000");
        (*phone_).accessible_name = "Telephone";
        add_at(page, phone_, left_field(3));
        static_cast<void>((*phone_).place_text("(+44) 2392 4170"));
        caption(page, "claim.address.caption", "Address", label_left, row_y(4));
        address_ = text_box(page, "claim.address", "14 Harbour Row", left_field(4));
        caption(page, "claim.postcode.caption", "Postcode", label_left, row_y(5));
        postcode_ = text_box(page, "claim.postcode", "PO1 2AB", left_field(5, 120.0));

        caption(page, "claim.type.caption", "Claim type", label_right, row_y(0));
        claim_type_ = combo(page, "claim.type", strings_of({"Accident", "Theft", "Fire", "Windscreen", "Vandalism"}), 0U,
                            right_field(0));
        caption(page, "claim.birth.caption", "Date of birth", label_right, row_y(1));
        birth_ = gf::make_control<gf::DateTimePicker>(gf::StableId("claim.birth"));
        (*birth_).accessible_name = "Date of birth";
        (*birth_).format = gf::DateTimePickerFormat::long_date;
        (*birth_).value = gf::DateTimeValue{1986, 4U, 12U};
        add_at(page, birth_, right_field(1));
        caption(page, "claim.last.caption", "Last name", label_right, row_y(2));
        last_ = text_box(page, "claim.last", "Lovelace-Whitby", right_field(2));
        caption(page, "claim.email.caption", "E-mail", label_right, row_y(3));
        email_ = text_box(page, "claim.email", "ada.whitby@example", right_field(3));
        caption(page, "claim.town.caption", "Town", label_right, row_y(4));
        town_ = text_box(page, "claim.town", "Portsmouth", right_field(4));
        caption(page, "claim.country.caption", "Country", label_right, row_y(5));
        country_ = combo(page, "claim.country", strings_of({"United Kingdom", "Ireland", "France", "Netherlands"}), 0U,
                         right_field(5));

        std::shared_ptr<gf::GroupBox> contact = gf::make_control<gf::GroupBox>(gf::StableId("claim.contact"),
                                                                               "Preferred contact");
        add_at(page, contact, gf::Rect{label_left, 246.0, 388.0, 82.0});
        add_at(*contact, gf::make_control<gf::RadioButton>(gf::StableId("claim.contact.phone"), "Phone"),
               gf::Rect{14.0, 22.0, 100.0, 24.0});
        std::shared_ptr<gf::RadioButton> by_email =
            gf::make_control<gf::RadioButton>(gf::StableId("claim.contact.email"), "E-mail");
        (*by_email).checked = true;
        add_at(*contact, by_email, gf::Rect{132.0, 22.0, 100.0, 24.0});
        add_at(*contact, gf::make_control<gf::RadioButton>(gf::StableId("claim.contact.post"), "Post"),
               gf::Rect{248.0, 22.0, 100.0, 24.0});
        add_at(*contact, gf::make_control<gf::CheckBox>(gf::StableId("claim.contact.evenings"), "Evenings only (after 18:00)"),
               gf::Rect{14.0, 50.0, 260.0, 24.0});

        std::shared_ptr<gf::GroupBox> role = gf::make_control<gf::GroupBox>(gf::StableId("claim.role"),
                                                                            "The policyholder is");
        add_at(page, role, gf::Rect{label_right, 246.0, 388.0, 82.0});
        std::shared_ptr<gf::RadioButton> owner =
            gf::make_control<gf::RadioButton>(gf::StableId("claim.role.owner"), "The vehicle's owner");
        (*owner).checked = true;
        add_at(*role, owner, gf::Rect{14.0, 22.0, 180.0, 24.0});
        add_at(*role, gf::make_control<gf::RadioButton>(gf::StableId("claim.role.driver"), "A named driver"),
               gf::Rect{196.0, 22.0, 180.0, 24.0});
        add_at(*role, gf::make_control<gf::RadioButton>(gf::StableId("claim.role.company"), "A company (fleet policy)"),
               gf::Rect{14.0, 50.0, 240.0, 24.0});

        confirm_ = gf::make_control<gf::CheckBox>(gf::StableId("claim.confirm"),
                                                  "I confirm the details above are correct and complete");
        (*confirm_).checked = true;
        add_at(page, confirm_, gf::Rect{label_left, 346.0, 500.0, 24.0});
        copy_ = gf::make_control<gf::CheckBox>(gf::StableId("claim.copy"), "Send me a copy of this claim by e-mail");
        (*copy_).checked = true;
        add_at(page, copy_, gf::Rect{label_left, 376.0, 500.0, 24.0});
    }

    void build_incident() {
        std::shared_ptr<gf::TabPage> page_pointer = add_page(1U);
        gf::TabPage &page = *page_pointer;
        caption(page, "claim.loss.caption", "Date of loss", label_left, row_y(0));
        loss_ = gf::make_control<gf::DateTimePicker>(gf::StableId("claim.loss"));
        (*loss_).accessible_name = "Date of loss";
        (*loss_).format = gf::DateTimePickerFormat::short_date;
        (*loss_).value = gf::DateTimeValue{2026, 11U, 24U};
        add_at(page, loss_, left_field(0, 160.0));
        caption(page, "claim.time.caption", "Time", label_left, row_y(1));
        time_ = gf::make_control<gf::MaskedTextBox>(gf::StableId("claim.time"), "00:00");
        (*time_).accessible_name = "Time of loss";
        add_at(page, time_, left_field(1, 80.0));
        static_cast<void>((*time_).place_text("17:45"));
        caption(page, "claim.location.caption", "Where", label_left, row_y(2));
        location_ = text_box(page, "claim.location", "A27 eastbound, junction 3", left_field(2));
        caption(page, "claim.police.caption", "Police reference", label_left, row_y(3));
        police_ = text_box(page, "claim.police", "", left_field(3));
        (*police_).placeholder_text = "If the police attended";

        caption(page, "claim.weather.caption", "Weather", label_right, row_y(0));
        weather_ = combo(page, "claim.weather", strings_of({"Dry", "Wet", "Ice or snow", "Fog"}), 1U, right_field(0));
        caption(page, "claim.light.caption", "Light", label_right, row_y(1));
        light_ = combo(page, "claim.light", strings_of({"Daylight", "Dusk", "Dark, lit", "Dark, unlit"}), 1U,
                       right_field(1));
        caption(page, "claim.speed.caption", "Speed (mph)", label_right, row_y(2));
        speed_ = gf::make_control<gf::NumericUpDown>(gf::StableId("claim.speed"));
        (*speed_).accessible_name = "Speed at the time";
        (*speed_).minimum = 0.0;
        (*speed_).maximum = 120.0;
        (*speed_).value = 20.0;
        add_at(page, speed_, right_field(2, 90.0));

        caption(page, "claim.description.caption", "What happened", label_left, row_y(4));
        description_ = text_box(page, "claim.description",
                                "Queueing traffic stopped suddenly at the junction; the car ahead braked and "
                                "I could not stop in time on the wet road. Front of my car into the rear of "
                                "theirs at about 20 mph.",
                                gf::Rect{field_left, row_y(4), field_right + field_width - field_left, 88.0});
        (*description_).multiline = true;
        (*description_).word_wrap = true;

        third_party_ = gf::make_control<gf::CheckBox>(gf::StableId("claim.third"), "Another vehicle was involved");
        (*third_party_).checked = true;
        add_at(page, third_party_, gf::Rect{label_left, 266.0, 300.0, 24.0});
        caption(page, "claim.third.name.caption", "Their name", label_left, 298.0);
        third_name_ = text_box(page, "claim.third.name", "R. Okafor", gf::Rect{field_left, 298.0, field_width, 26.0});
        caption(page, "claim.third.registration.caption", "Their registration", label_right, 298.0);
        third_registration_ =
            text_box(page, "claim.third.registration", "HJ19 KTE", gf::Rect{field_right, 298.0, 140.0, 26.0});
        injuries_ = gf::make_control<gf::CheckBox>(gf::StableId("claim.injuries"), "Someone was injured");
        add_at(page, injuries_, gf::Rect{label_left, 340.0, 300.0, 24.0});
    }

    void build_vehicle() {
        std::shared_ptr<gf::TabPage> page_pointer = add_page(2U);
        gf::TabPage &page = *page_pointer;
        caption(page, "claim.registration.caption", "Registration", label_left, row_y(0));
        registration_ = text_box(page, "claim.registration", "GF24 MKD", left_field(0, 140.0));
        caption(page, "claim.vehicle.caption", "Make and model", label_right, row_y(0));
        vehicle_ = text_box(page, "claim.vehicle", "Selawik Estate 1.6", right_field(0));
        caption(page, "claim.mileage.caption", "Mileage", label_left, row_y(1));
        mileage_ = gf::make_control<gf::NumericUpDown>(gf::StableId("claim.mileage"));
        (*mileage_).accessible_name = "Mileage";
        (*mileage_).minimum = 0.0;
        (*mileage_).maximum = 500000.0;
        (*mileage_).increment = 1000.0;
        (*mileage_).value = 38400.0;
        add_at(page, mileage_, left_field(1, 120.0));
        driveable_ = gf::make_control<gf::CheckBox>(gf::StableId("claim.driveable"), "The vehicle can be driven");
        (*driveable_).checked = true;
        add_at(page, driveable_, gf::Rect{label_right, row_y(1) + 1.0, 300.0, 24.0});

        add_at(page, make_label("claim.items.caption", "Damaged items", 12.0, 700),
               gf::Rect{label_left, 100.0, 300.0, 20.0});
        items_ = gf::make_control<gf::DataGridView>(gf::StableId("claim.items"));
        (*items_).accessible_name = "Damaged items";
        (*items_).allow_user_to_add_rows = false;
        (*items_).row_headers_visible = false;
        std::vector<gf::DataGridViewColumn> columns(3U);
        columns[0].name = "item";
        columns[0].header_text = "Item";
        columns[0].width = 300.0;
        columns[1].name = "work";
        columns[1].header_text = "Work";
        columns[1].width = 260.0;
        columns[2].name = "cost";
        columns[2].header_text = "Cost (£)";
        columns[2].width = 160.0;
        columns[2].default_cell_style.alignment =
            stxlib::Optional<gf::DataGridViewContentAlignment>::of(gf::DataGridViewContentAlignment::middle_end);
        (*items_).set_columns(std::move(columns));
        (*items_).set_row_count(first_items.size());
        for (std::size_t row = 0U; row < first_items.size(); ++row) {
            set_cell(row, 0U, first_items[row].item);
            set_cell(row, 1U, first_items[row].work);
            set_cell(row, 2U, first_items[row].cost);
        }
        add_at(page, items_, gf::Rect{label_left, 124.0, 760.0, 220.0});
        add_item_ = gf::make_control<gf::Button>(gf::StableId("claim.items.add"), "Add item");
        add_at(page, add_item_, gf::Rect{label_left, 354.0, 110.0, 28.0});
        remove_item_ = gf::make_control<gf::Button>(gf::StableId("claim.items.remove"), "Remove item");
        add_at(page, remove_item_, gf::Rect{label_left + 118.0, 354.0, 110.0, 28.0});
        total_ = make_label("claim.items.total", "", 12.0, 700);
        add_at(page, total_, gf::Rect{560.0, 358.0, 220.0, 20.0});
        cost_note_ = make_label("claim.items.note", "", 11.0);
        add_at(page, cost_note_, gf::Rect{label_left + 240.0, 360.0, 300.0, 18.0});
    }

    void build_witnesses() {
        std::shared_ptr<gf::TabPage> page_pointer = add_page(3U);
        gf::TabPage &page = *page_pointer;
        witnesses_ = gf::make_control<gf::ListView>(gf::StableId("claim.witnesses"));
        (*witnesses_).accessible_name = "Witnesses";
        (*witnesses_).view = gf::ListViewView::details;
        (*witnesses_).full_row_select = true;
        (*witnesses_).set_columns({gf::ListViewColumn{"name", "Name", 200.0, gf::ListViewAlignment::left},
                                   gf::ListViewColumn{"phone", "Telephone", 160.0, gf::ListViewAlignment::left}});
        witness_rows_.push_back({"M. Haddad", "07700 900418"});
        add_at(page, witnesses_, gf::Rect{label_left, first_row, 400.0, 300.0});
        caption(page, "claim.witness.name.caption", "Name", label_right, row_y(0));
        witness_name_ = text_box(page, "claim.witness.name", "", right_field(0));
        caption(page, "claim.witness.phone.caption", "Telephone", label_right, row_y(1));
        witness_phone_ = text_box(page, "claim.witness.phone", "", right_field(1));
        add_witness_ = gf::make_control<gf::Button>(gf::StableId("claim.witness.add"), "Add witness");
        add_at(page, add_witness_, gf::Rect{field_right, row_y(2), 116.0, 28.0});
        remove_witness_ = gf::make_control<gf::Button>(gf::StableId("claim.witness.remove"), "Remove selected");
        add_at(page, remove_witness_, gf::Rect{field_right + 124.0, row_y(2), 116.0, 28.0});
        fill_witnesses();
    }

    void build_documents() {
        std::shared_ptr<gf::TabPage> page_pointer = add_page(4U);
        gf::TabPage &page = *page_pointer;
        add_at(page, make_label("claim.documents.caption", "Tick each document you are sending with the claim.", 12.0),
               gf::Rect{label_left, first_row, 600.0, 20.0});
        for (std::size_t index = 0U; index < document_names.size(); ++index) {
            documents_[index] = gf::make_control<gf::CheckBox>(
                gf::StableId("claim.document." + std::to_string(index)), std::string(document_names[index]));
            (*documents_[index]).checked = index < 2U;
            add_at(page, documents_[index], gf::Rect{label_left, 52.0 + 32.0 * static_cast<double>(index), 400.0, 24.0});
        }
        documents_count_ = make_label("claim.documents.count", "", 12.0, 700);
        add_at(page, documents_count_, gf::Rect{label_left, 196.0, 400.0, 20.0});
    }

    void build_review() {
        std::shared_ptr<gf::TabPage> page_pointer = add_page(5U);
        gf::TabPage &page = *page_pointer;
        review_ = text_box(page, "claim.review", "", gf::Rect{label_left, first_row, 816.0, 380.0});
        (*review_).accessible_name = "The claim as it will be sent";
        (*review_).multiline = true;
        (*review_).read_only = true;
        (*review_).anchor = anchor_all;
    }

    void build_footer(double width, double height) {
        const double y = height - footer_height + 14.0;
        save_ = gf::make_control<gf::Button>(gf::StableId("claim.save"), "Save draft");
        (*save_).anchor = anchor_bottom_left;
        add_at(*this, save_, gf::Rect{20.0, y, 110.0, 30.0});
        back_ = gf::make_control<gf::Button>(gf::StableId("claim.back"), "< Back");
        (*back_).anchor = anchor_bottom_right;
        add_at(*this, back_, gf::Rect{width - 500.0, y, 110.0, 30.0});
        next_ = gf::make_control<gf::Button>(gf::StableId("claim.next"), "Next >");
        (*next_).anchor = anchor_bottom_right;
        add_at(*this, next_, gf::Rect{width - 380.0, y, 110.0, 30.0});
        submit_ = gf::make_control<gf::Button>(gf::StableId("claim.submit"), "Submit claim");
        (*submit_).anchor = anchor_bottom_right;
        add_at(*this, submit_, gf::Rect{width - 148.0, y, 128.0, 30.0});
    }

    void subscribe() {
        for (const std::shared_ptr<gf::TextBox> &box :
             {first_, last_, email_, address_, town_, postcode_, location_, police_, description_, registration_,
              vehicle_, third_name_, third_registration_})
            gf::on((*box).text_changed(), *this, &ClaimForm::on_text);
        for (const std::shared_ptr<gf::MaskedTextBox> &box : {policy_, phone_, time_})
            gf::on((*box).text_changed(), *this, &ClaimForm::on_text);
        gf::on((*birth_).value_changed(), *this, &ClaimForm::on_date);
        gf::on((*loss_).value_changed(), *this, &ClaimForm::on_date);
        gf::on((*confirm_).checked_changed(), *this, &ClaimForm::on_check);
        gf::on((*third_party_).checked_changed(), *this, &ClaimForm::on_third_party);
        for (const std::shared_ptr<gf::CheckBox> &document : documents_)
            gf::on((*document).checked_changed(), *this, &ClaimForm::on_check);
        gf::on((*items_).cell_validating(), *this, &ClaimForm::on_cell_validating);
        gf::on((*items_).cell_value_changed(), *this, &ClaimForm::on_cell_changed);
        gf::on((*add_item_).clicked(), *this, &ClaimForm::on_add_item);
        gf::on((*remove_item_).clicked(), *this, &ClaimForm::on_remove_item);
        gf::on((*add_witness_).clicked(), *this, &ClaimForm::on_add_witness);
        gf::on((*remove_witness_).clicked(), *this, &ClaimForm::on_remove_witness);
        gf::on((*tabs_).selected_index_changed(), *this, &ClaimForm::on_page);
        gf::on((*save_).clicked(), *this, &ClaimForm::on_save);
        gf::on((*back_).clicked(), *this, &ClaimForm::on_back);
        gf::on((*next_).clicked(), *this, &ClaimForm::on_next);
        gf::on((*submit_).clicked(), *this, &ClaimForm::on_submit);
    }

    void set_cell(std::size_t row, std::size_t column, std::string_view text) {
        static_cast<void>((*items_).set_cell_value(gf::DataGridViewRowPosition{row}, column,
                                                   gf::BindingValue{std::string(text)}));
    }

    // -- the claim ---------------------------------------------------------------

    [[nodiscard]] ClaimFields gather() const {
        ClaimFields fields{};
        fields.policy_complete = (*policy_).mask_completed();
        fields.phone_complete = (*phone_).mask_completed();
        fields.first_name = (*first_).text.read();
        fields.last_name = (*last_).text.read();
        fields.email = (*email_).text.read();
        fields.postcode = (*postcode_).text.read();
        fields.birth = claim_date((*birth_).value.read());
        fields.loss = claim_date((*loss_).value.read());
        fields.location = (*location_).text.read();
        fields.description = (*description_).text.read();
        fields.registration = (*registration_).text.read();
        for (std::size_t row = 0U; row < (*items_).row_count(); ++row)
            fields.item_costs.push_back((*items_).cell_text(gf::DataGridViewRowPosition{row}, 2U));
        fields.confirmed = (*confirm_).checked.read();
        return fields;
    }

    // Re-checks the claim; rewrites the banner, the header, the total and
    // the document count only where their text changed.
    void recheck() {
        issues_ = check_claim(gather());
        if (submitted_) {
            show_banner(gf::NoticeSeverity::success, "Claim CLM-2026-004817 submitted",
                        "The motor claims team will call within one working day.");
        } else if (issues_.empty()) {
            show_banner(gf::NoticeSeverity::success, "Ready to submit", "Every required field is complete.");
        } else {
            const std::size_t count = issues_.size();
            std::string title = std::to_string(count) + (count == 1U ? " field needs attention" : " fields need attention");
            std::string message;
            for (std::size_t index = 0U; index < count && index < 3U; ++index) {
                if (!message.empty())
                    message += "  ";
                message += issues_[index].message;
            }
            if (count > 3U)
                message += "  And " + std::to_string(count - 3U) + " more.";
            show_banner(gf::NoticeSeverity::warning, std::move(title), std::move(message));
        }
        std::string state = "Draft saved 14:32";
        if (submitted_)
            state = "Submitted";
        else if (dirty_)
            state = "Unsaved changes";
        else if (saves_ > 0U)
            state = "Draft saved just now";
        set_text(*reference_, "Claim CLM-2026-004817  ·  " + state + "  ·  Handler: Motor claims team");
        std::int64_t total = 0;
        bool every_cost = true;
        for (std::size_t row = 0U; row < (*items_).row_count(); ++row) {
            std::int64_t pence = 0;
            if (read_money((*items_).cell_text(gf::DataGridViewRowPosition{row}, 2U), pence))
                total += pence;
            else
                every_cost = false;
        }
        set_text(*total_, "Total " + money_text(total) + (every_cost ? "" : " so far"));
        std::size_t attached = 0U;
        for (const std::shared_ptr<gf::CheckBox> &document : documents_) {
            if ((*document).checked.read())
                ++attached;
        }
        set_text(*documents_count_,
                 std::to_string(attached) + " of " + std::to_string(documents_.size()) + " documents attached");
        sync_buttons();
    }

    void show_banner(gf::NoticeSeverity severity, std::string title, std::string message) {
        if ((*banner_).severity.read() != severity)
            (*banner_).severity = severity;
        if ((*banner_).title.read() != title)
            (*banner_).title = std::move(title);
        if ((*banner_).message.read() != message)
            (*banner_).message = std::move(message);
    }

    static void set_text(gf::Label &label, const std::string &text) {
        if (label.text.read() != text)
            label.text = text;
    }

    [[nodiscard]] std::size_t page() const {
        const stxlib::Optional<std::size_t> selected = (*tabs_).selected_index.read();
        return selected.present() ? *selected.value() : 0U;
    }

    void select_page(std::size_t index) {
        if (index < page_titles.size() && index != page())
            (*tabs_).selected_index = stxlib::Optional<std::size_t>::of(index);
    }

    void sync_buttons() {
        const std::size_t current = page();
        const bool back = current > 0U;
        const bool next = current + 1U < page_titles.size();
        if ((*back_).enabled.read() != back)
            (*back_).enabled = back;
        if ((*next_).enabled.read() != next)
            (*next_).enabled = next;
        if ((*submit_).enabled.read() == submitted_)
            (*submit_).enabled = !submitted_;
        if ((*save_).enabled.read() == submitted_)
            (*save_).enabled = !submitted_;
    }

    void changed() {
        if (syncing_)
            return;
        dirty_ = true;
        recheck();
    }

    // -- events ------------------------------------------------------------------

    void on_text(const std::string &text) {
        static_cast<void>(text);
        changed();
    }
    void on_date(gf::DateTimeValue value) {
        static_cast<void>(value);
        changed();
    }
    void on_check(bool checked) {
        static_cast<void>(checked);
        changed();
    }

    void on_third_party(bool checked) {
        (*third_name_).enabled = checked;
        (*third_registration_).enabled = checked;
        changed();
    }

    void on_cell_validating(gf::DataGridViewCellValidatingEvent &event) {
        if (event.column != 2U)
            return;
        std::int64_t pence = 0;
        const bool money = event.formatted_value.empty() || read_money(event.formatted_value, pence);
        if (!money)
            event.cancel = true;
        set_text(*cost_note_, money ? "" : "A cost is an amount like 120.00.");
    }

    void on_cell_changed(const gf::DataGridViewCellEvent &event) {
        static_cast<void>(event);
        changed();
    }

    void on_add_item(gf::ButtonBase &button) {
        static_cast<void>(button);
        const std::size_t rows = (*items_).row_count();
        {
            const SyncScope adding(syncing_);
            (*items_).set_row_count(rows + 1U);
            set_cell(rows, 0U, "New item");
            set_cell(rows, 1U, "Repair");
            set_cell(rows, 2U, "");
        }
        changed();
    }

    void on_remove_item(gf::ButtonBase &button) {
        static_cast<void>(button);
        const std::size_t rows = (*items_).row_count();
        if (rows == 0U)
            return;
        // The current row's values move up over it, then the last row goes.
        std::size_t removed = rows - 1U;
        const stxlib::Optional<gf::DataGridViewCellAddress> current = (*items_).current_cell();
        if (current.present() && (*current.value()).row.value < rows)
            removed = (*current.value()).row.value;
        {
            const SyncScope removing(syncing_);
            for (std::size_t row = removed; row + 1U < rows; ++row) {
                for (std::size_t column = 0U; column < 3U; ++column)
                    set_cell(row, column, (*items_).cell_text(gf::DataGridViewRowPosition{row + 1U}, column));
            }
            (*items_).set_row_count(rows - 1U);
        }
        changed();
    }

    void fill_witnesses() {
        std::vector<gf::ListViewItem> rows;
        for (std::size_t index = 0U; index < witness_rows_.size(); ++index) {
            gf::ListViewItem item{};
            item.stable_id = "witness." + std::to_string(index);
            item.text = witness_rows_[index][0];
            item.sub_items = {witness_rows_[index][1]};
            rows.push_back(std::move(item));
        }
        (*witnesses_).set_items(std::move(rows));
    }

    void on_add_witness(gf::ButtonBase &button) {
        static_cast<void>(button);
        const std::string name = (*witness_name_).text.read();
        if (name.empty())
            return;
        witness_rows_.push_back({name, (*witness_phone_).text.read()});
        fill_witnesses();
        {
            const SyncScope clearing(syncing_);
            (*witness_name_).text = std::string();
            (*witness_phone_).text = std::string();
        }
        changed();
    }

    void on_remove_witness(gf::ButtonBase &button) {
        static_cast<void>(button);
        const std::vector<std::size_t> selected = (*witnesses_).selected_indices();
        if (selected.empty())
            return;
        for (std::size_t index = selected.size(); index-- > 0U;) {
            if (selected[index] < witness_rows_.size())
                witness_rows_.erase(witness_rows_.begin() + static_cast<std::ptrdiff_t>(selected[index]));
        }
        fill_witnesses();
        changed();
    }

    void on_page(const gf::TabSelectionChange &change) {
        if (change.new_index.present() && *change.new_index.value() == static_cast<std::size_t>(ClaimPage::review))
            fill_review();
        sync_buttons();
    }

    void fill_review() {
        const ClaimFields fields = gather();
        std::string text;
        text += "Claim CLM-2026-004817, motor\n\n";
        text += "Policyholder\n";
        text += "  Policy        " + (*policy_).text.read() + "\n";
        text += "  Name          " + fields.first_name + " " + fields.last_name + "\n";
        text += "  Telephone     " + (*phone_).text.read() + "\n";
        text += "  E-mail        " + fields.email + "\n";
        text += "  Address       " + (*address_).text.read() + ", " + (*town_).text.read() + " " + fields.postcode + "\n\n";
        text += "Incident\n";
        text += "  Date of loss  " + (*loss_).formatted_value() + " at " + (*time_).text.read() + "\n";
        text += "  Where         " + fields.location + "\n";
        text += "  What happened " + fields.description + "\n\n";
        text += "Vehicle " + fields.registration + ", " + (*vehicle_).text.read() + "\n";
        for (std::size_t row = 0U; row < (*items_).row_count(); ++row) {
            const gf::DataGridViewRowPosition position{row};
            text += "  " + (*items_).cell_text(position, 0U) + " (" + (*items_).cell_text(position, 1U) + ")  " +
                    (*items_).cell_text(position, 2U) + "\n";
        }
        text += "  " + (*total_).text.read() + "\n\n";
        text += std::to_string(witness_rows_.size()) + " witness" + (witness_rows_.size() == 1U ? "" : "es") + "; " +
                (*documents_count_).text.read() + "\n\n";
        if (issues_.empty()) {
            text += "Nothing needs attention.\n";
        } else {
            text += "Needs attention:\n";
            for (const ClaimIssue &issue : issues_)
                text += "  " + std::string(page_titles[static_cast<std::size_t>(issue.page)]) + ": " + issue.message + "\n";
        }
        if ((*review_).text.read() != text)
            (*review_).text = std::move(text);
    }

    void on_save(gf::ButtonBase &button) {
        static_cast<void>(button);
        ++saves_;
        dirty_ = false;
        recheck();
    }

    void on_back(gf::ButtonBase &button) {
        static_cast<void>(button);
        const std::size_t current = page();
        if (current > 0U)
            select_page(current - 1U);
    }

    void on_next(gf::ButtonBase &button) {
        static_cast<void>(button);
        select_page(page() + 1U);
    }

    void on_submit(gf::ButtonBase &button) {
        static_cast<void>(button);
        recheck();
        if (issues_.empty()) {
            submitted_ = true;
            dirty_ = false;
            recheck();
            return;
        }
        // To the first issue: its page, then its field.
        const ClaimIssue &first = issues_.front();
        select_page(static_cast<std::size_t>(first.page));
        const gf::BorrowedPointer<gf::Window> window = attached_window();
        if (window == nullptr)
            return;
        const gf::Control::Ptr field = (*window).find(first.field);
        if (field)
            static_cast<void>((*window).request_focus(field));
    }

    std::shared_ptr<gf::Panel> header_{};
    std::shared_ptr<gf::Label> reference_{};
    std::shared_ptr<gf::InfoBanner> banner_{};
    std::shared_ptr<gf::TabControl> tabs_{};
    std::shared_ptr<gf::MaskedTextBox> policy_{};
    std::shared_ptr<gf::ComboBox> title_{};
    std::shared_ptr<gf::TextBox> first_{};
    std::shared_ptr<gf::MaskedTextBox> phone_{};
    std::shared_ptr<gf::TextBox> address_{};
    std::shared_ptr<gf::TextBox> postcode_{};
    std::shared_ptr<gf::ComboBox> claim_type_{};
    std::shared_ptr<gf::DateTimePicker> birth_{};
    std::shared_ptr<gf::TextBox> last_{};
    std::shared_ptr<gf::TextBox> email_{};
    std::shared_ptr<gf::TextBox> town_{};
    std::shared_ptr<gf::ComboBox> country_{};
    std::shared_ptr<gf::CheckBox> confirm_{};
    std::shared_ptr<gf::CheckBox> copy_{};
    std::shared_ptr<gf::DateTimePicker> loss_{};
    std::shared_ptr<gf::MaskedTextBox> time_{};
    std::shared_ptr<gf::TextBox> location_{};
    std::shared_ptr<gf::TextBox> police_{};
    std::shared_ptr<gf::ComboBox> weather_{};
    std::shared_ptr<gf::ComboBox> light_{};
    std::shared_ptr<gf::NumericUpDown> speed_{};
    std::shared_ptr<gf::TextBox> description_{};
    std::shared_ptr<gf::CheckBox> third_party_{};
    std::shared_ptr<gf::TextBox> third_name_{};
    std::shared_ptr<gf::TextBox> third_registration_{};
    std::shared_ptr<gf::CheckBox> injuries_{};
    std::shared_ptr<gf::TextBox> registration_{};
    std::shared_ptr<gf::TextBox> vehicle_{};
    std::shared_ptr<gf::NumericUpDown> mileage_{};
    std::shared_ptr<gf::CheckBox> driveable_{};
    std::shared_ptr<gf::DataGridView> items_{};
    std::shared_ptr<gf::Button> add_item_{};
    std::shared_ptr<gf::Button> remove_item_{};
    std::shared_ptr<gf::Label> total_{};
    std::shared_ptr<gf::Label> cost_note_{};
    std::shared_ptr<gf::ListView> witnesses_{};
    std::shared_ptr<gf::TextBox> witness_name_{};
    std::shared_ptr<gf::TextBox> witness_phone_{};
    std::shared_ptr<gf::Button> add_witness_{};
    std::shared_ptr<gf::Button> remove_witness_{};
    std::array<std::shared_ptr<gf::CheckBox>, document_names.size()> documents_{};
    std::shared_ptr<gf::Label> documents_count_{};
    std::shared_ptr<gf::TextBox> review_{};
    std::shared_ptr<gf::Button> save_{};
    std::shared_ptr<gf::Button> back_{};
    std::shared_ptr<gf::Button> next_{};
    std::shared_ptr<gf::Button> submit_{};
    std::vector<std::array<std::string, 2>> witness_rows_{};
    std::vector<ClaimIssue> issues_{};
    std::size_t saves_{};
    bool dirty_{};
    bool submitted_{};
    bool syncing_{};
};

} // namespace

std::shared_ptr<gf::Control> make_claim_form_root() {
    std::shared_ptr<ClaimForm> root = gf::make_control<ClaimForm>(gf::StableId("claim.root"));
    (*root).build();
    return root;
}

std::unique_ptr<gf::Window> make_claim_form() {
    const std::shared_ptr<gf::Control> root = make_claim_form_root();
    std::unique_ptr<gf::Window> window = std::make_unique<gf::Window>(root, claim_form_size);
    (*window).perform_layout();
    return window;
}

} // namespace pocket_reference::exhibits
