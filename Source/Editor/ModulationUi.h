#pragma once

#include <JuceHeader.h>
#include "../Graph/Node.h"

namespace gallium::editor::modulation
{

/**
    EXPERIMENT: per-socket modulation depth -- the editor's side of
    InputPort::modulates, shared by MacroLinkableSlider (the linear
    sliders) and MacroPortKnob (a Subgraph node's knobs).

    A cable into a socket with a knob either sets the value (the knob is
    set aside, as cables always did) or moves the knob. When it moves it,
    the knob stays usable -- it's the centre the cable moves around --
    and a bar (or, on a round knob, a ring) in the colour of the cable's
    node shows how far: drag the dot at its end, or Alt-drag anywhere on
    the control, to change the depth. Right-click switches between the two
    and can flip the direction.
*/

/** The colour of what's driving `port` (its source node's title bar). */
juce::Colour colourFor (const gallium::InputPort& port);

/** Whether what drives `port` only goes one way (0..1, an Envelope). */
bool isUnipolar (const gallium::InputPort& port);

/** "+25%", "-8%". */
juce::String depthText (float depth);

/** For a socket a cable is plugged into: set the value, or move the knob;
    flip the direction. `changed` runs after any change. */
void showMenu (gallium::InputPort& port, juce::Component& owner, std::function<void()> changed);

/** The tooltip for a slider or knob whose socket has a cable in it. */
juce::String tooltipFor (const gallium::InputPort& port);

} // namespace gallium::editor::modulation
