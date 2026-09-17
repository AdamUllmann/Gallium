#pragma once

#include "../Graph/Macro.h"
#include <functional>

namespace gallium::editor
{

/**
    Editor-wide, message-thread-only state: which macro (if any) is
    currently "armed" and waiting for the next slider drag, anywhere on
    the canvas, to claim it. Owned by NodeGraphCanvas, referenced by every
    MacroLinkableSlider (threaded down through NodeComponentFactory and
    each node component's own constructor) so any macro-linkable slider
    on any node can participate without each node component needing its
    own private channel back up to the canvas.

    Deliberately tiny and UI-only -- this has nothing to do with the audio
    engine or even NodeGraph's own model of the graph; it's purely "what
    is the user's mouse about to attach to a macro right now", which
    disappears the instant a drag either claims it or the user re-clicks
    the same macro's own Link button to cancel.
*/
class MacroLinkController
{
public:
    gallium::Macro* getArmedMacro() const noexcept { return armedMacro; }

    /** Arms (non-null) or disarms (nullptr) -- called by MacroToolbar when a Link button is toggled, and by a MacroLinkableSlider itself once a drag has claimed the armed macro. */
    void setArmedMacro (gallium::Macro* macro)
    {
        armedMacro = macro;
        if (onArmedMacroChanged)
            onArmedMacroChanged (macro);
    }

    /** Fired whenever the armed macro changes for any reason -- MacroToolbar listens to keep its own Link buttons in sync (a slider claiming the arm disarms it the same way clicking Link a second time would). */
    std::function<void (gallium::Macro*)> onArmedMacroChanged;

private:
    gallium::Macro* armedMacro = nullptr;
};

} // namespace gallium::editor
