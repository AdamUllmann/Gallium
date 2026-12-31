#pragma once

#include <JuceHeader.h>
#include <functional>

namespace gallium::editor
{

/** What's loaded, in a box that looks like a drop-down, on a Sampler and on an
    Oscillator with a wavetable. A click opens whatever it's chosen from: a browser,
    or a menu that's only made then. */
class ChooserBox : public juce::ComboBox
{
public:
    std::function<void()> onOpen;

    void showPopup() override
    {
        hidePopup(); // it has none of its own
        if (onOpen)
            onOpen();
    }
};

} // namespace gallium::editor
