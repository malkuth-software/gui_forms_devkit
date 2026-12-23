#include "native_editor.hpp"

#if defined(GUI_FORMS_FOREIGN_VIEW)

#include "gui_forms/application/application.hpp"
#include "gui_forms/window.hpp"

#include <pluginterfaces/gui/iplugviewcontentscalesupport.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "native_view.hpp"
#include "plug_in.hpp"

namespace gui_forms::gui_host::vst3 {
namespace {

using Steinberg::int32;
using Steinberg::kInvalidArgument;
using Steinberg::kResultFalse;
using Steinberg::kResultTrue;
using Steinberg::tresult;
using Steinberg::ViewRect;

// The sides a view may have, and the size its window gets when it names none.
constexpr int32 longest_side = 16384;
constexpr int32 fallback_width = 480;
constexpr int32 fallback_height = 320;

[[nodiscard]] bool usable(const ViewRect& rect) noexcept {
    const std::int64_t width = std::int64_t{rect.right} - std::int64_t{rect.left};
    const std::int64_t height = std::int64_t{rect.bottom} - std::int64_t{rect.top};
    const bool fits = width > 0 && height > 0 && width <= longest_side && height <= longest_side;
    return fits;
}

// One unit apart is the rounding between logical units and device pixels.
[[nodiscard]] bool same_size(const ViewRect& left, const ViewRect& right) noexcept {
    const bool same = std::abs(left.getWidth() - right.getWidth()) <= 1 &&
                      std::abs(left.getHeight() - right.getHeight()) <= 1;
    return same;
}

[[nodiscard]] ViewRect rect_of(const ForeignViewPlacement& placement) noexcept {
    if (sized_in_pixels()) {
        const ViewRect pixels(0, 0, static_cast<int32>(placement.device.width),
                              static_cast<int32>(placement.device.height));
        return pixels;
    }
    const ViewRect units(0, 0, static_cast<int32>(std::lround(placement.size.width)),
                         static_cast<int32>(std::lround(placement.size.height)));
    return units;
}

} // namespace

// -- the plug-in's calls ------------------------------------------------------------------

tresult PlugFrame::queryInterface(const Steinberg::TUID id, void** object) noexcept {
    if (run_loop_.serving() && id != nullptr && same_id(id, Steinberg::Linux::IRunLoop_iid)) {
        const tresult served = run_loop_.queryInterface(id, object);
        return served;
    }
    const tresult answered = answer<Steinberg::IPlugFrame>(*this, Steinberg::IPlugFrame_iid, id, object);
    return answered;
}

tresult PlugFrame::resizeView(Steinberg::IPlugView* view, ViewRect* size) noexcept {
    if (view == nullptr || size == nullptr) {
        return kInvalidArgument;
    }
    const ViewRect wanted = *size;
    const tresult answered = editor_.resize_asked(view, wanted);
    return answered;
}

// -- opening ------------------------------------------------------------------------------

NativeEditor::NativeEditor(PlugIn& plug_in)
    : plug_in_(plug_in), home_(std::this_thread::get_id()), link_(std::make_shared<Link>(Link{this, {}})) {}

NativeEditor::~NativeEditor() {
    close();
    (*link_).editor = nullptr;
}

// The view is made to ask it, and kept for the open that follows.
bool NativeEditor::offered() {
    if (phase_ == Phase::left_behind || plug_in_.module().given_up()) {
        return false;
    }
    if (view_.present()) {
        return true;
    }
    Held<Steinberg::IPlugView> made = plug_in_.make_view();
    if (!made.present() || (*made).isPlatformTypeSupported(view_type()) != kResultTrue) {
        return false;
    }
    view_ = std::move(made);
    return true;
}

Outcome NativeEditor::open(const EditorPlace& place) {
    if (phase_ == Phase::attached && (*link_).window.active()) {
        const ApplicationWindowHandle window = (*link_).window;
        const bool shown = window.show().accepted();
        // A system that does not order windows has it on show all the same.
        static_cast<void>(window.bring_to_front());
        return shown ? Outcome::done() : Outcome::refused("The system did not show its window.");
    }
    if (!offered()) {
        return Outcome::refused("It has no editor of its own for this system.");
    }
    scale_ = place.scale > 0.0 ? place.scale : 1.0;
    tell_scale();
    ViewRect size{};
    if ((*view_).getSize(&size) != kResultTrue || !usable(size)) {
        size = ViewRect(0, 0, fallback_width, fallback_height);
    }
    given_ = ViewRect(0, 0, size.getWidth(), size.getHeight());

    const std::string id = place.stable_id;
    foreign_ = make_control<ForeignView>(StableId(id + ".view"));
    (*foreign_).accessible_name = place.title;
    const Size client = logical_size(given_);
    ApplicationWindow entry{};
    entry.stable_id = id;
    entry.owner_id = place.owner_id;
    entry.model = std::make_unique<Window>(foreign_, client, place.resources);
    if ((*view_).canResize() != kResultTrue) {
        (*entry.model).form_border_style = FormBorderStyle::fixed_single;
        (*entry.model).maximize_box = false;
    }
    entry.options.title = place.title;
    entry.options.initial_size = client;
    entry.options.ready = WindowReady{link_};
    entry.options.closed = WindowClosed{link_};
    refusal_ = "The system did not open its window.";
    phase_ = Phase::opening;
    const ApplicationWindowOpenResult opened = place.window.windows().open_window(std::move(entry));
    if (!opened.status.accepted() || phase_ != Phase::attached) {
        close();
        return Outcome::refused(refusal_);
    }
    // What the view asked for while it was attached.
    fit_window();
    return Outcome::done();
}

void NativeEditor::WindowReady::operator()(Window&, ApplicationWindowHandle handle) const {
    const std::shared_ptr<Link> held = link.lock();
    if (held == nullptr || (*held).editor == nullptr) {
        return;
    }
    (*held).window = std::move(handle);
    (*(*held).editor).attach_view();
}

void NativeEditor::WindowClosed::operator()() const {
    const std::shared_ptr<Link> held = link.lock();
    if (held != nullptr) {
        (*held).window = ApplicationWindowHandle{};
    }
}

void NativeEditor::attach_view() {
    if (phase_ != Phase::opening) {
        return;
    }
    ForeignViewOptions options{};
    options.closing = GuestLoopCall{&NativeEditor::on_loan_ending, this};
    options.size_request = std::bind_front(&NativeEditor::may_resize, this);
    options.placed = std::bind_front(&NativeEditor::on_placed, this);
    if ((*foreign_).lend(std::move(options)) != ForeignViewStatus::lent) {
        refusal_ = "This window has no place for another program's view.";
        return;
    }
    void* const parent = attachable((*foreign_).lent_parent());
    if (parent == nullptr) {
        refusal_ = "This window has no place for another program's view.";
        return;
    }
    run_loop_.begin((*foreign_).lent_loop());
    static_cast<void>((*view_).setFrame(&frame_));
    if ((*view_).attached(parent, view_type()) != kResultTrue) {
        // Never attached, so never removed.
        static_cast<void>((*view_).setFrame(nullptr));
        refusal_ = "The plug-in did not put its editor in the window.";
        return;
    }
    phase_ = Phase::attached;
}

// -- closing ------------------------------------------------------------------------------

void NativeEditor::close() noexcept {
    if (phase_ == Phase::left_behind) {
        return;
    }
    if (plug_in_.module().given_up()) {
        leave_behind();
        return;
    }
    // Ends the loan, in which the view goes; a window that a person closed
    // has none.
    if (foreign_ != nullptr) {
        (*foreign_).take_back();
    }
    // A view that never got as far as a loan.
    detach_view();
    destroy_window();
    foreign_.reset();
}

void NativeEditor::on_loan_ending(void* context) noexcept {
    NativeEditor& editor = *static_cast<NativeEditor*>(context);
    if (editor.plug_in_.module().given_up()) {
        editor.run_loop_.abandon();
        editor.view_.forget();
        editor.phase_ = Phase::left_behind;
        return;
    }
    editor.detach_view();
}

// The frame goes first, then the view: no size is asked for on the way out.
void NativeEditor::detach_view() noexcept {
    const bool attached = std::exchange(phase_, Phase::closed) == Phase::attached;
    if (attached) {
        static_cast<void>((*view_).setFrame(nullptr));
        static_cast<void>((*view_).removed());
    }
    run_loop_.end();
    static_cast<void>(view_.let_go());
}

void NativeEditor::leave_behind() noexcept {
    phase_ = Phase::left_behind;
    run_loop_.abandon();
    view_.forget();
    if (foreign_ == nullptr || !(*foreign_).lent()) {
        destroy_window();
        return;
    }
    if (disarm((*foreign_).lent_parent())) {
        (*foreign_).take_back();
        destroy_window();
        return;
    }
    static_cast<void>((*link_).window.hide());
}

void NativeEditor::destroy_window() noexcept {
    const ApplicationWindowHandle window = std::exchange((*link_).window, ApplicationWindowHandle{});
    if (window.active()) {
        static_cast<void>(window.windows().destroy_window(window));
    }
}

// -- sizes --------------------------------------------------------------------------------

Size NativeEditor::logical_size(const ViewRect& rect) const noexcept {
    const double units = sized_in_pixels() ? scale_ : 1.0;
    const Size size{rect.getWidth() / units, rect.getHeight() / units};
    return size;
}

bool NativeEditor::may_resize(Size size) {
    const bool accepted = (*link_).window.request_client_size(size).accepted();
    return accepted;
}

// The size stands before the window is asked: the window may take it at once
// and tell it back inside the request.
tresult NativeEditor::resize_asked(const Steinberg::IPlugView* view, const ViewRect& wanted) noexcept {
    if (view != view_.get() || !usable(wanted)) {
        return kInvalidArgument;
    }
    const bool open = phase_ == Phase::attached || phase_ == Phase::opening;
    if (std::this_thread::get_id() != home_ || !open) {
        return kResultFalse;
    }
    const ViewRect before = given_;
    ViewRect given(0, 0, wanted.getWidth(), wanted.getHeight());
    given_ = given;
    // A window that is still being made takes the size when it is there.
    if (phase_ == Phase::attached && !(*foreign_).request_size(logical_size(given))) {
        given_ = before;
        return kResultFalse;
    }
    if (given.getWidth() != before.getWidth() || given.getHeight() != before.getHeight()) {
        static_cast<void>((*view_).onSize(&given));
    }
    return kResultTrue;
}

void NativeEditor::fit_window() {
    if (phase_ == Phase::attached) {
        static_cast<void>((*foreign_).request_size(logical_size(given_)));
    }
}

void NativeEditor::on_placed(const ForeignViewPlacement& placement) {
    if (phase_ != Phase::attached || plug_in_.module().given_up()) {
        return;
    }
    if (placement.scale != scale_) {
        scale_ = placement.scale;
        tell_scale();
    }
    follow_window(placement);
}

// A view of one size has the window follow it. One that a person can size
// says which sizes it takes, and the window follows that.
void NativeEditor::follow_window(const ForeignViewPlacement& placement) {
    const ViewRect placed = rect_of(placement);
    if (!usable(placed) || same_size(placed, given_)) {
        return;
    }
    if ((*view_).canResize() != kResultTrue) {
        fit_window();
        return;
    }
    ViewRect allowed = placed;
    // What the view leaves in it is what it takes, whatever it answers.
    static_cast<void>((*view_).checkSizeConstraint(&allowed));
    if (!usable(allowed)) {
        allowed = placed;
    }
    allowed = ViewRect(0, 0, allowed.getWidth(), allowed.getHeight());
    given_ = allowed;
    static_cast<void>((*view_).onSize(&allowed));
    if (!same_size(placed, given_)) {
        fit_window();
    }
}

// On a system whose views count in logical units, the system itself scales
// them.
void NativeEditor::tell_scale() noexcept {
    if (!sized_in_pixels()) {
        return;
    }
    const Held<Steinberg::IPlugViewContentScaleSupport> scaled =
        interface_of<Steinberg::IPlugViewContentScaleSupport>(*view_, Steinberg::IPlugViewContentScaleSupport_iid);
    if (scaled.present()) {
        static_cast<void>((*scaled).setContentScaleFactor(static_cast<float>(scale_)));
    }
}

} // namespace gui_forms::gui_host::vst3

#endif // GUI_FORMS_FOREIGN_VIEW
