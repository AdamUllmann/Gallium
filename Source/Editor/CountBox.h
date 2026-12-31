#pragma once

#include "PortNumberBox.h"

#include <functional>

namespace gallium::editor
{

/** A whole number in a small box, beside what it counts: the notes Poly plays at
    once, Unison's copies of each, an Arpeggiator's steps. Click it to type, or drag
    up and down. */
class CountBox : public NumberBox
{
public:
    CountBox (std::function<int()> getCount, std::function<void (int)> setCount, int fewest = 1, int most = 999);

    void showNumber() override;

    static constexpr int width = 28, height = 18;

private:
    double getNumber() const override { return (double) get(); }
    void setNumber (double newValue) override;
    double dragStepFor (double) const override { return 0.125; } // eight pixels each
    juce::String textFor (double number) const override { return juce::String (juce::roundToInt (number)); }
    juce::String textToEdit (double number) const override { return textFor (number); }

    std::function<int()> get;
    std::function<void (int)> set;
    const int least, most;
};

/** Any number at all in a small box, for something that isn't an input. */
class AnyNumberBox : public NumberBox
{
public:
    AnyNumberBox (std::function<double()> getNumberNow, std::function<void (double)> setNumberTo);

    void showNumber() override;

private:
    double getNumber() const override { return get(); }
    void setNumber (double newValue) override;

    std::function<double()> get;
    std::function<void (double)> set;
};

} // namespace gallium::editor
