#pragma once

#include <JuceHeader.h>
#include "MacroLinks.h"
#include "../Graph/Node.h"

namespace gallium::editor
{

/** A number in a small box: click it to type, or drag up and down (Shift: fine steps). */
class NumberBox : public juce::Label
{
public:
    NumberBox();

    /** `value` as briefly as it reads well: four significant digits, no trailing zeros. */
    static juce::String shortText (double value);

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

protected:
    virtual double getNumber() const = 0;
    virtual void setNumber (double newValue) = 0;

    /** How the number reads in the box, how it reads while it's typed (every digit it has), and back. */
    virtual juce::String textFor (double number) const { return shortText (number); }
    virtual juce::String textToEdit (double number) const;
    virtual double numberFrom (const juce::String& text) const;

    /** How far a pixel's drag moves it. */
    virtual double dragStepFor (double number) const;

    /** Shows what the number is now. */
    virtual void showNumber() = 0;

    /** Clicked, not dragged: opens the editor. */
    virtual void clicked();

private:
    void editorShown (juce::TextEditor* editor) override;
    void textWasEdited() override;

    // Whether the button went down here. When that press only closed a menu
    // or a macro's range box, the rest of the click still arrives.
    bool pressed = false, dragged = false;

    juce::String textWhenOpened; // what the editor opened with: left as it is, nothing changes
    double dragStep = 0.0, dragValue = 0.0;
    int lastDragY = 0;
};

/**
    The number an input uses while nothing is wired into it, in a small box
    beside its socket: Math's A and B, the Oscillator's Volume. For inputs
    that can be any number, so a slider wouldn't fit.

    Hidden while a cable drives the input. While a macro does, it shows the
    value the macro gives it, in the macro's colour: click it to set the
    macro's range, drag it to move the whole range. To put it under a macro,
    click it while the macro's Link button is lit, or right-click it.

    Its socket opens the same menu and range box (see NodeComponent).
*/
class PortNumberBox : public NumberBox,
                      private juce::Timer
{
public:
    PortNumberBox (gallium::InputPort& portToShow, MacroLinkController& controller);

    static constexpr int height = 16; // sits in a socket row (NodeComponent::rowHeight)

    /** Whether this is the number for `input`. */
    bool controls (const gallium::InputPort& input) const noexcept { return &input == &port; }

    /** This input for the macro menu and the range box, pointing at the number. */
    macrolinks::Target getMacroTarget();

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    juce::String getTooltip() override;

private:
    double getNumber() const override;
    void setNumber (double newValue) override;
    void showNumber() override;
    void clicked() override;
    void timerCallback() override;

    gallium::InputPort& port;
    MacroLinkController& linkController;
    bool justLinked = false; // by this press, so it does nothing else
};

} // namespace gallium::editor
