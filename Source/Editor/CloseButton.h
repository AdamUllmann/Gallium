#pragma once

#include <JuceHeader.h>

namespace gallium::editor
{

/** The x in the corner of a box that points at something (juce::CallOutBox). It closes the box. */
class CloseButton : public juce::TextButton
{
public:
    CloseButton()
    {
        getProperties().set ("skinRole", "toolbar");
        getProperties().set ("icon", "close");
        setTooltip ("Close (Esc)");
        setTitle ("Close");
        setWantsKeyboardFocus (false);
    }

    static constexpr int size = 26;

    /** Closes the box that `inside` is in, if it's in one. */
    static void closeAround (const juce::Component& inside)
    {
        if (auto* box = inside.findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

private:
    void clicked() override { closeAround (*this); }
};

} // namespace gallium::editor
