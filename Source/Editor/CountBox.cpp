#include "CountBox.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    /** Every time it shows its number, not once: the skin can change while it's there. */
    void useSkinColours (juce::Label& box)
    {
        const auto& c = gallium::skin::get().colours;
        box.setColour (juce::Label::backgroundColourId, c.field);
        box.setColour (juce::Label::outlineColourId, c.fieldBorder);
        box.setColour (juce::Label::textColourId, c.text);
    }
}

CountBox::CountBox (std::function<int()> getCount, std::function<void (int)> setCount, int fewest, int mostOfThem)
    : get (std::move (getCount)), set (std::move (setCount)), least (fewest), most (mostOfThem)
{
    setFont (juce::Font (juce::FontOptions (12.5f)));
    setJustificationType (juce::Justification::centred);
    setBorderSize ({ 0, 2, 0, 2 });
    showNumber();
}

void CountBox::setNumber (double newValue)
{
    set (juce::roundToInt (juce::jlimit ((double) least, (double) most, newValue))); // which keeps it to what there can be
    showNumber();
}

void CountBox::showNumber()
{
    if (! isBeingEdited())
        setText (textFor (getNumber()), juce::dontSendNotification);
    useSkinColours (*this);
}

AnyNumberBox::AnyNumberBox (std::function<double()> getNumberNow, std::function<void (double)> setNumberTo)
    : get (std::move (getNumberNow)), set (std::move (setNumberTo))
{
    setFont (juce::Font (juce::FontOptions (13.0f)));
    showNumber();
}

void AnyNumberBox::setNumber (double newValue)
{
    set (newValue);
    showNumber();
}

void AnyNumberBox::showNumber()
{
    if (! isBeingEdited())
        setText (textFor (getNumber()), juce::dontSendNotification);
    useSkinColours (*this);
}

} // namespace gallium::editor
