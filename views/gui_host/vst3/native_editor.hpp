#pragma once

// A build whose windows are not the system's own has no place for a plug-in's
// view, and no native editors.
#if defined(GUI_FORMS_FOREIGN_VIEW)

#include "gui_forms/controls/foreign_view.hpp"

#include <pluginterfaces/gui/iplugview.h>

#include <cstdint>
#include <memory>
#include <string>
#include <thread>

#include "../effect.hpp"
#include "interfaces.hpp"
#include "run_loop.hpp"

namespace gui_forms::gui_host::vst3 {

class NativeEditor;
class PlugIn;

// What a plug-in's view calls to ask for another size. Owned by the editor it
// serves, so its references are not counted.
class PlugFrame final : public Steinberg::IPlugFrame {
public:
    // Both outlive this.
    PlugFrame(NativeEditor& editor, RunLoop& run_loop) noexcept : editor_(editor), run_loop_(run_loop) {}
    ~PlugFrame() = default;
    PlugFrame(const PlugFrame&) = delete;
    PlugFrame& operator=(const PlugFrame&) = delete;

    // On X11 the frame also answers for the loop that serves the view.
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override { return 1U; }
    Steinberg::uint32 PLUGIN_API release() noexcept override { return 1U; }
    Steinberg::tresult PLUGIN_API resizeView(Steinberg::IPlugView* view, Steinberg::ViewRect* size) noexcept override;

private:
    NativeEditor& editor_;
    RunLoop& run_loop_;
};

// A plug-in's own editor, in a window that holds nothing else. The window is
// lent to the plug-in's view (ForeignView), and however the window ends, the
// view is taken out of it first.
//
// A plug-in that was given up is not called again: its view is left in the
// lent parent, which ForeignView gives up with it (ForeignView::abandon). On
// macOS the native window goes the same way, which is one more reason that an
// editor never shares its window.
class NativeEditor final : public EffectEditor {
public:
    // Made on the UI thread; `plug_in` outlives this.
    explicit NativeEditor(PlugIn& plug_in);
    ~NativeEditor() override;

    [[nodiscard]] EditorKind kind() const noexcept override { return EditorKind::native; }
    [[nodiscard]] bool offered() override;
    [[nodiscard]] Outcome open(const EditorPlace& place) override;
    void close() noexcept override;

    // The view asks for `wanted`.
    [[nodiscard]] Steinberg::tresult resize_asked(const Steinberg::IPlugView* view,
                                                  const Steinberg::ViewRect& wanted) noexcept;

private:
    enum class Phase : std::uint8_t {
        closed,
        // The window is being made: it takes no size yet.
        opening,
        attached,
        // The view is being taken out, in calls of the plug-in's.
        detaching,
    };
    // What the window's callbacks hold: they may outlive the editor.
    struct Link final {
        NativeEditor* editor{};
        ApplicationWindowHandle window{};
    };
    struct WindowReady final {
        std::weak_ptr<Link> link{};
        void operator()(Window& window, ApplicationWindowHandle handle) const;
    };
    struct WindowClosed final {
        std::weak_ptr<Link> link{};
        void operator()() const;
    };

    void attach_view();
    // ForeignView's closing call: the native parent is about to go.
    static void on_loan_ending(void* context) noexcept;
    // The one end of a view, whether or not it was attached.
    void detach_view() noexcept;
    void destroy_window() noexcept;

    [[nodiscard]] bool may_resize(Size size);
    void on_placed(const ForeignViewPlacement& placement);
    void follow_window(const ForeignViewPlacement& placement);
    void tell_scale() noexcept;
    // Asks the window to be the size of the view.
    void fit_window();
    [[nodiscard]] Size logical_size(const Steinberg::ViewRect& rect) const noexcept;

    PlugIn& plug_in_;
    std::thread::id home_;
    std::shared_ptr<Link> link_;
    RunLoop run_loop_{};
    PlugFrame frame_{*this, run_loop_};
    std::shared_ptr<ForeignView> foreign_{};
    Held<Steinberg::IPlugView> view_{};
    Phase phase_{Phase::closed};
    // The size the view was last given, or has.
    Steinberg::ViewRect given_{};
    double scale_{1.0};
    // Why the last open failed, for people.
    std::string refusal_{};
};

} // namespace gui_forms::gui_host::vst3

#endif // GUI_FORMS_FOREIGN_VIEW
