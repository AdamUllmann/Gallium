#pragma once

#include "../Graph/Macro.h"
#include "../Graph/Modulation.h"
#include <functional>
#include <vector>

namespace gallium::editor
{

/**
    Editor-wide, message-thread-only state: which macro (if any) is
    currently "armed" and waiting for the next click on an input, anywhere
    on the canvas, to claim it. Owned by NodeGraphCanvas, referenced by
    every node component and by each slider and number box on them, so any
    input can take the macro without each node component needing its own
    private channel back up to the canvas.

    Deliberately tiny and UI-only -- this has nothing to do with the audio
    engine or even NodeGraph's own model of the graph; it's purely "what
    is the user's mouse about to attach to a macro right now", which
    disappears the instant a click either claims it or the user re-clicks
    the same macro's own Link button to cancel.
*/
class MacroLinkController
{
public:
    gallium::Macro* getArmedMacro() const noexcept { return armedMacro; }

    /** Arms (non-null) or disarms (nullptr) -- called by MacroToolbar when a Link button is toggled, and by whatever was clicked once it has claimed the armed macro. */
    void setArmedMacro (gallium::Macro* macro)
    {
        armedMacro = macro;
        if (onArmedMacroChanged)
            onArmedMacroChanged (macro);
        if (onTargetsChanged)
            onTargetsChanged();
    }

    /** Fired whenever the armed macro changes for any reason -- MacroToolbar listens to keep its own Link buttons in sync (claiming the macro disarms it the same way clicking Link a second time would). */
    std::function<void (gallium::Macro*)> onArmedMacroChanged;

    /** Fired with it, for the canvas: the inputs that could take the macro light up (see NodeComponent::paint()). */
    std::function<void()> onTargetsChanged;

    /** The graph's macros, and a way to add one (nullptr if there's no room), for the menu that links an input. */
    std::function<std::vector<gallium::Macro*>()> getMacros;
    std::function<gallium::Macro*()> addMacro;
    std::function<bool()> isFull; // no room for another

    /** For the same menu: what's in the graph that could move an input, a way
        to have one of them do it, and a way to add a new one (see Modulation.h). */
    std::function<std::vector<modulation::Source> (const InputPort&)> getMovers;
    std::function<void (const InputPort&, const modulation::Source&, const modulation::Travel&)> connectMover;
    std::function<void (const InputPort&, modulation::Kind, const modulation::Travel&)> addMover;

    /** And for one that's wired up: what moves it, and a way to pull the cable out. */
    std::function<juce::String (const InputPort&)> whatMoves;
    std::function<void (const InputPort&)> disconnect;
    std::function<bool (const InputPort&)> canMove;

    /** Before the menu opens, so that Ctrl+Z works straight after it. */
    std::function<void()> takeKeys;

private:
    gallium::Macro* armedMacro = nullptr;
};

} // namespace gallium::editor
