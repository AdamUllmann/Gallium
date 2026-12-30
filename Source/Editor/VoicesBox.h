#pragma once

#include "PortNumberBox.h"

namespace gallium::editor
{

/** How many notes Poly plays at once ("8 voices"), in a small box beside it: click it to type, or drag up and down. */
class VoicesBox : public NumberBox
{
public:
    VoicesBox (std::function<int()> getVoices, std::function<void (int)> setVoices);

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
};

} // namespace gallium::editor
