#pragma once

#include <JuceHeader.h>

#include <functional>
#include <vector>

namespace gallium::editor
{

class MacroLinkableSlider;

/**
    The unit a setting's number is in, as a button at the end of its box: Hz, with
    a small arrow. A click lists the others, such as BPM, and what each means. An
    Oscillator in BPM is the same Oscillator: only how its Frequency is given has
    changed.

    It shows the unit as the number has it (kHz for a big frequency, s for a long
    time), and the number then goes without: see MacroLinkableSlider::getUnitOf().
    NodeComponent::addSetting() puts it where it goes.
*/
class UnitBox : public juce::Button
{
public:
    struct Unit
    {
        juce::String shown;   // in the box: "smp"
        juce::String name;    // in the menu: "Samples"
        juce::String meaning; // beside it there: "of the sound"
    };

    explicit UnitBox (std::vector<Unit> unitsToOffer);

    void setSelectedIndex (int index);
    int getSelectedIndex() const noexcept { return selected; }

    /** Another one was chosen in the menu. */
    std::function<void (int)> onChange;

    /** The setting whose number this is the unit of. */
    void setSlider (MacroLinkableSlider& sliderToShow) noexcept { slider = &sliderToShow; }

    /** Wide enough for any size of the unit it's on now, so that a number passing 1000 Hz moves nothing. */
    int getBestWidth() const;

    void clicked() override;
    void paintButton (juce::Graphics& g, bool isHighlighted, bool isDown) override;

private:
    static juce::Font getFont() { return juce::Font (juce::FontOptions (11.5f)); }
    static constexpr float arrowRoom = 17.0f; // and either side of the text

    std::vector<Unit> units;
    int selected = 0;
    MacroLinkableSlider* slider = nullptr;
};

} // namespace gallium::editor
