#pragma once

#include <JuceHeader.h>
#include <functional>

namespace gallium::editor
{

/**
    Shows a control (a node's or macro's delete button) only while the
    pointer is over an area, or while `alsoShowWhen` says so (the node is
    selected, say), so a screen full of nodes isn't a screen full of x's.

    Listens to the area and every component nested in it: the area's own
    mouseExit fires on moving onto one of its sliders, so that alone isn't
    "the pointer left". Whether it did is judged from the pointer's
    position, since during a mouseExit the component being left still
    counts as under the mouse.

    Declare it after both components it refers to, so it's destroyed first.
*/
class HoverReveal : private juce::MouseListener
{
public:
    HoverReveal (juce::Component& areaToWatch, juce::Component& controlToReveal, std::function<bool()> alsoShowWhen = {})
        : area (areaToWatch), control (controlToReveal), alsoShow (std::move (alsoShowWhen))
    {
        area.addMouseListener (this, true);
        control.setVisible (false);
    }

    ~HoverReveal() override { area.removeMouseListener (this); }

    /** Re-checks `alsoShowWhen` -- call when what it reads changes. */
    void update() { control.setVisible (hovered || (alsoShow && alsoShow())); }

private:
    void mouseEnter (const juce::MouseEvent& e) override { track (e); }
    void mouseExit (const juce::MouseEvent& e) override  { track (e); }

    void track (const juce::MouseEvent& e)
    {
        hovered = area.getLocalBounds().contains (e.getEventRelativeTo (&area).getPosition());
        update();
    }

    juce::Component& area;
    juce::Component& control;
    std::function<bool()> alsoShow;
    bool hovered = false;

    JUCE_DECLARE_NON_COPYABLE (HoverReveal)
};

} // namespace gallium::editor
