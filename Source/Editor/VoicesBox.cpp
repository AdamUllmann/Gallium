#include "VoicesBox.h"
#include "Skin.h"

namespace gallium::editor
{

VoicesBox::VoicesBox (std::function<int()> getVoices, std::function<void (int)> setVoices,
                      const juce::String& oneOfThem, const juce::String& severalOfThem, int fewest)
    : get (std::move (getVoices)), set (std::move (setVoices)), one (oneOfThem), several (severalOfThem), least (fewest)
{
    setFont (juce::Font (juce::FontOptions (12.5f)));
    setJustificationType (juce::Justification::centred);
    setTooltip ("How many notes can sound at once. After that, each new one takes the place of the oldest. Click to type, or drag up and down");
    showNumber();
}

void VoicesBox::setNumber (double newValue)
{
    if (newValue >= 1.0)
        set (juce::roundToInt (juce::jlimit ((double) least, 999.0, newValue))); // which keeps it to what there can be
    showNumber();
}

juce::String VoicesBox::textFor (double number) const
{
    const int voices = juce::roundToInt (number);
    return juce::String (voices) + " " + (voices == 1 ? one : several);
}

void VoicesBox::showNumber()
{
    if (! isBeingEdited())
        setText (textFor (getNumber()), juce::dontSendNotification);

    // Every time, not once: the skin can change while it's showing.
    const auto& c = gallium::skin::get().colours;
    setColour (juce::Label::backgroundColourId, c.field);
    setColour (juce::Label::outlineColourId, c.fieldBorder);
    setColour (juce::Label::textColourId, c.text);
}

} // namespace gallium::editor
