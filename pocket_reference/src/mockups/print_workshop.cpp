// SPDX-License-Identifier: MIT
#include "mockup_page.hpp"
#include "mockup_pages.hpp"
#include "snapshot_pictures.hpp"
#include <gui_forms/controls/combo_box.hpp>
#include <gui_forms/controls/flex_panel.hpp>
#include <gui_forms/controls/numeric_up_down.hpp>
#include <gui_forms/controls/picture_box.hpp>
#include <gui_forms/resources/stock_icons/stock_icons.hpp>
#include "print-workshop_form.hpp"

namespace pocket_reference::mockups {
namespace {

// A bounded, twelve-page print proof. This page never contacts a printer.
class PrintWorkshop final : public Component {
public:
    PrintWorkshop(Surface& body, PageContext& context) {
        view_.initialize_component(*this);
        // A centred stock vector uses the control's glyph ink. The two
        // directions have the same drawing grid, independently of the font.
        const StockIcon left_chevron{.name = "chevron-left", .style = StockIconStyle::solid, .size = StockIconSize::grid_20};
        const StockIcon right_chevron{.name = "chevron-right", .style = StockIconStyle::solid, .size = StockIconSize::grid_20};
        (*view_.mockup_print_previous).content_padding = Insets{4.0, 4.0, 4.0, 4.0};
        (*view_.mockup_print_next).content_padding = Insets{4.0, 4.0, 4.0, 4.0};
        (*view_.mockup_print_previous).image = stock_icon_image(left_chevron);
        (*view_.mockup_print_next).image = stock_icon_image(right_chevron);
        mount_form_children(*view_.mockup_print_document, body);
        const ShorePictures pictures = load_shore_pictures(context.pictures);
        images_ = {pictures.sunset, pictures.morning, pictures.evening};
        (*view_.mockup_print_copies).set_range(1.0, 99.0);
        on((*view_.mockup_print_copies).value_changed(), *this, &PrintWorkshop::refresh);
        on((*view_.mockup_print_range).selected_index_changed(), *this, &PrintWorkshop::range_changed);
        on((*view_.mockup_print_paper).selected_index_changed(), *this, &PrintWorkshop::paper_changed);
        on((*view_.mockup_print_device).selected_index_changed(), *this, &PrintWorkshop::refresh);
        on((*view_.mockup_print_booklet).checked_changed(), *this, &PrintWorkshop::refresh);
        on((*view_.mockup_print_collate).checked_changed(), *this, &PrintWorkshop::refresh);
        on((*view_.mockup_print_duplex).checked_changed(), *this, &PrintWorkshop::refresh);
        on((*view_.mockup_print_job).text_changed(), *this, &PrintWorkshop::refresh);
        on((*view_.mockup_print_previous).clicked(), *this, &PrintWorkshop::previous);
        on((*view_.mockup_print_next).clicked(), *this, &PrintWorkshop::next);
        on((*view_.mockup_print_queue).clicked(), *this, &PrintWorkshop::simulate);
        on((*view_.mockup_print_reset).clicked(), *this, &PrintWorkshop::reset);
        reset();
        start_proof(context.detail);
    }

private:
    // Each three-page sequence uses the selected light first: the one the
    // snapshot studio asked to print, or the first when it did not ask.
    void start_proof(std::string_view light) {
        const std::array<std::string_view, 3>::const_iterator found =
            std::find(shore_lights.cbegin(), shore_lights.cend(), light);
        if (found == shore_lights.cend()) {
            return;
        }
        cover_ = static_cast<std::size_t>(found - shore_lights.cbegin());
        page_ = 1U;
        (*view_.mockup_print_range).selected_index = stxlib::Optional<std::size_t>::of(0U);
        range_changed();
    }

    void range_changed() {
        const std::size_t range = (*view_.mockup_print_range).selected_index.read().value_or(0U);
        // A single-page proof can move to a different current page.
        stride_ = range >= 2U ? 2U : 1U;
        if (range == 2U && page_ % 2U == 0U) {
            --page_;
        } else if (range == 3U && page_ % 2U != 0U) {
            ++page_;
        }
        refresh();
    }

    void paper_changed() {
        // Keep the picture proportions. US Letter has deeper margins
        // at the same width, and A5 is about 71% of A4 in each axis.
        const std::size_t chosen = (*view_.mockup_print_paper).selected_index.read().value_or(0U);
        const double margin = chosen == 1U ? 27.0 : 13.0;
        const double width = chosen == 2U ? 286.0 : 416.0;
        const double height = chosen == 2U ? 179.0 : 261.0;
        FlexPanel& sheet = *view_.mockup_print_sheet;
        PictureBox& photo = *view_.mockup_print_picture;
        Label& caption = *view_.mockup_print_caption;
        sheet.padding = Insets{13.0, margin, 13.0, margin};
        FlexItemLayout picture_layout = sheet.item_layout(photo);
        picture_layout.width = SizeValue{SizeKind::length_percentage, {.length = LogicalLength{width}}};
        picture_layout.height = SizeValue{SizeKind::length_percentage, {.length = LogicalLength{height}}};
        sheet.set_item_layout(photo, picture_layout);
        FlexItemLayout caption_layout = sheet.item_layout(caption);
        caption_layout.width = picture_layout.width;
        sheet.set_item_layout(caption, caption_layout);
        refresh();
    }

    void previous() {
        if (page_ > stride_) {
            page_ -= stride_;
            refresh();
        }
    }

    void next() {
        if (page_ + stride_ <= page_count) {
            page_ += stride_;
            refresh();
        }
    }

    void reset() {
        page_ = 1U;
        const stxlib::Optional<std::size_t> first = stxlib::Optional<std::size_t>::of(0U);
        (*view_.mockup_print_copies).value = 1.0;
        (*view_.mockup_print_device).selected_index = first;
        (*view_.mockup_print_range).selected_index = first;
        (*view_.mockup_print_paper).selected_index = first;
        (*view_.mockup_print_booklet).checked = true;
        (*view_.mockup_print_duplex).checked = true;
        (*view_.mockup_print_collate).checked = false;
        (*view_.mockup_print_job).text = "Winter collection";
        paper_changed();
    }

    void refresh() {
        const std::size_t range = (*view_.mockup_print_range).selected_index.read().value_or(0U);
        const std::size_t pages = range == 1U ? 1U : page_count / stride_;
        const std::size_t per_side = (*view_.mockup_print_booklet).checked.read() ? 2U : 1U;
        const std::size_t sides = (*view_.mockup_print_duplex).checked.read() ? 2U : 1U;
        const std::size_t per_sheet = sides * per_side;
        const std::size_t copies = static_cast<std::size_t>((*view_.mockup_print_copies).value.read());
        const std::size_t sheets = copies * ((pages + per_sheet - 1U) / per_sheet);
        const std::string summary = std::to_string(pages) + (pages == 1U ? " page" : " pages") + "   ·   " +
                                    std::to_string(sheets) + (sheets == 1U ? " sheet" : " sheets");
        const std::string number = std::to_string(page_);
        const std::string job((*view_.mockup_print_job).text.read());
        (*view_.mockup_print_previous).enabled = page_ > stride_;
        (*view_.mockup_print_next).enabled = page_ + stride_ <= page_count;
        (*view_.mockup_print_collate).enabled = copies > 1U;
        const std::size_t index = (cover_ + page_ - 1U) % images_.size();
        (*view_.mockup_print_picture).image = images_[index];
        (*view_.mockup_print_page).text = "Page " + number + " of 12";
        (*view_.mockup_print_caption).text = number + "    /    " + job;
        (*view_.mockup_print_summary).text = summary;
        (*view_.mockup_print_queue).enabled = !job.empty();
        (*view_.mockup_print_result).text = "Preview   ·   " + std::string((*view_.mockup_print_paper).selected_text());
    }

    void simulate() {
        const std::string job((*view_.mockup_print_job).text.read());
        const std::string device((*view_.mockup_print_device).selected_text());
        const bool multiple = (*view_.mockup_print_copies).value.read() > 1.0;
        const std::string order = (*view_.mockup_print_collate).checked.read() ? "collated" : "grouped";
        const std::string suffix = multiple ? "   ·   " + order : "";
        (*view_.mockup_print_result).text = "Simulated   ·   " + job + "   /   " + device + suffix;
    }

    static constexpr std::size_t page_count = 12U;
    std::array<ImageId, 3> images_{};
    std::size_t cover_{};
    std::size_t page_{1U};
    std::size_t stride_{1U};
    PrintWorkshopDocument<PrintWorkshop> view_{};
};
} // namespace

std::shared_ptr<Control> show_print_workshop(const InterfacePlace& place) {
    const std::shared_ptr<MockupPage> page = make_mockup_page(place, "print-workshop");
    (*page).context().components.add(std::make_shared<PrintWorkshop>(*(*page).body(), (*page).context()));
    (*page).finish();
    return page;
}
} // namespace pocket_reference::mockups
