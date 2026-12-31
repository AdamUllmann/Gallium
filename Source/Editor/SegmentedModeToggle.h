#pragma once

#include <JuceHeader.h>
#include <functional>
#include <initializer_list>

namespace gallium::editor
{

/**
    A row of N segments, exactly one lit up at a time -- e.g. "Hz | BPM" or
    "ms | BPM | Samples". They're equally wide, unless that would squeeze the
    longest label; then each is as wide as its label needs. Used for a node's own mode
    selectors (OscillatorNode's frequency mode, DelayNode's time mode).

    Unlike the top-level "Board | Graph | Text" ModeToggle (Editor/ModeToggle.h),
    this one commits to a new selection immediately on click -- there's no
    data-loss concern in switching how a number gets interpreted the way
    there is in switching the whole editor to text view, so there's no
    confirm-then-revert dance here, just a direct call to onChange.
*/
class SegmentedModeToggle : public juce::Component,
                            public juce::SettableTooltipClient
{
public:
    /** e.g. SegmentedModeToggle { "Hz", "BPM" } -- a plain std::initializer_list rather than
        juce::StringArray specifically so brace-init at a member-declaration site is
        unambiguous standard C++, not dependent on a particular StringArray constructor. */
    SegmentedModeToggle (std::initializer_list<juce::String> segmentLabels);

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    int getSelectedIndex() const noexcept { return selectedIndex; }

    /** Draws a segment as a picture instead of its label, which is then its tooltip and what it's called. */
    std::function<void (juce::Graphics& g, int index, juce::Rectangle<float> area, juce::Colour colour)> drawPicture;

    juce::String getTooltip() override;

    /** Moves the selection. dontSendNotification is the default so callers can sync the widget without re-triggering their own onChange handler. */
    void setSelectedIndex (int newIndex, juce::NotificationType notify = juce::dontSendNotification);

    std::function<void (int newIndex)> onChange;

private:
    juce::Font getFont() const;
    juce::Rectangle<float> getSegment (int index) const;
    int segmentAt (juce::Point<float>) const; // -1 outside

    juce::StringArray labels;
    int selectedIndex = 0;
    int pressed = -1; // a click counts where it was pressed, if it's let go there too
};

} // namespace gallium::editor
