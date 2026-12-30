#pragma once

#include "PortNumberBox.h"

namespace gallium::editor
{

/** How many of something there are, in a small box beside what turns it on: the
    notes Poly plays at once ("8 voices"), or Unison's copies of each. Click it to
    type, or drag up and down. */
class VoicesBox : public NumberBox
{
public:
    VoicesBox (std::function<int()> getVoices, std::function<void (int)> setVoices,
               const juce::String& oneOfThem = "voice", const juce::String& severalOfThem = "voices", int fewest = 1);

    void showNumber() override;

    static constexpr int width = 66;

private:
    double getNumber() const override { return (double) get(); }
    void setNumber (double newValue) override;
    double dragStepFor (double) const override { return 0.125; } // eight pixels a voice
    juce::String textFor (double number) const override;
    juce::String textToEdit (double number) const override { return juce::String (juce::roundToInt (number)); }

    std::function<int()> get;
    std::function<void (int)> set;
    const juce::String one, several;
    const int least;
};

} // namespace gallium::editor
