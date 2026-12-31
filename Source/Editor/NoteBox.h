#pragma once

#include "PortNumberBox.h"

#include <atomic>
#include <functional>

namespace gallium::editor
{

/** "F#1". Middle C, note 60, is C3, as most DAWs name it. */
juce::String noteName (int note);

/** "C3", "f#2", "Bb-1" or "60"; -1 if it's none of those. */
int noteFromText (const juce::String& text);

/** A key, by name, in a small box: click it to type, or drag up and down. */
class NoteBox : public NumberBox
{
public:
    explicit NoteBox (std::atomic<int>& noteToEdit);

    void showNumber() override;

    std::function<void()> onChange; // by hand

private:
    double getNumber() const override { return (double) note.load(); }
    void setNumber (double newValue) override;
    double dragStepFor (double) const override { return 0.125; } // eight pixels a semitone
    juce::String textFor (double number) const override         { return noteName (juce::roundToInt (number)); }
    juce::String textToEdit (double number) const override      { return textFor (number); }
    double numberFrom (const juce::String& text) const override { return (double) noteFromText (text); }

    std::atomic<int>& note;
};

} // namespace gallium::editor
