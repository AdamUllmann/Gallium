#pragma once

#include <JuceHeader.h>
#include "../Graph/Node.h"

namespace gallium::editor
{

/**
    The number an input uses while nothing is wired into it, in a small box
    beside its socket: Math's A and B, the Oscillator's Volume. For inputs
    that can be any number, so a slider wouldn't fit.

    Click it to type, or drag up and down (Shift: fine steps). Hidden while a
    cable drives the input. While a macro does, it shows the value the macro
    gives it, in the macro's colour; right-click unassigns.
*/
class PortNumberBox : public juce::Label,
                      private juce::Timer
{
public:
    explicit PortNumberBox (gallium::InputPort& portToShow);

    static constexpr int height = 16; // sits in a socket row (NodeComponent::rowHeight)

    /** `value` as briefly as it reads well: four significant digits, no trailing zeros. */
    static juce::String shortText (double value);

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    void timerCallback() override;
    void editorShown (juce::TextEditor* editor) override;
    void textWasEdited() override;
    void refresh();

    gallium::InputPort& port;
    juce::String textWhenOpened; // the full number the editor opened with: left as it is, nothing changes
    double dragStep = 0.0, dragValue = 0.0;
    int lastDragY = 0;
};

} // namespace gallium::editor
