#include "UnitBox.h"
#include "MacroLinkableSlider.h"
#include "MenuPlacement.h"
#include "Skin.h"

namespace gallium::editor
{

UnitBox::UnitBox (std::vector<Unit> unitsToOffer) : juce::Button ("Unit"), units (std::move (unitsToOffer))
{
    setTooltip ("The unit: click to choose another");
    setWantsKeyboardFocus (false);
}

void UnitBox::setSelectedIndex (int index)
{
    selected = juce::jlimit (0, (int) units.size() - 1, index);
    setTitle ("Unit: " + units[(size_t) selected].name);
    repaint();
}

int UnitBox::getBestWidth() const
{
    const auto& shown = units[(size_t) selected].shown;
    return juce::roundToInt (juce::GlyphArrangement::getStringWidth (getFont(), shown == "Hz" ? juce::String ("kHz") : shown) + arrowRoom);
}

void UnitBox::clicked()
{
    juce::PopupMenu menu;
    for (int i = 0; i < (int) units.size(); ++i)
    {
        juce::PopupMenu::Item item (units[(size_t) i].name);
        item.itemID = i + 1;
        item.isTicked = i == selected;
        item.shortcutKeyDescription = units[(size_t) i].meaning;
        menu.addItem (item);
    }

    menu.showMenuAsync (menuAt (*this, localPointToGlobal (juce::Point<int> (0, getHeight() + 2))),
        [safe = juce::Component::SafePointer<UnitBox> (this)] (int chosen)
        {
            if (safe == nullptr || chosen <= 0 || chosen - 1 == safe->selected)
                return;
            safe->setSelectedIndex (chosen - 1);
            if (safe->onChange)
                safe->onChange (chosen - 1);
        });
}

void UnitBox::paintButton (juce::Graphics& g, bool isHighlighted, bool isDown)
{
    const auto& s = gallium::skin::get();
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (s.colours.field.interpolatedWith (s.colours.text, isDown ? 0.26f : isHighlighted ? 0.2f : 0.11f));
    g.fillRoundedRectangle (bounds, juce::jmin (juce::jmax (0.0f, s.shape.fieldCorner - 1.0f), bounds.getHeight() * 0.5f));

    // What the number is in, or for one that says so itself (a note length), what it's called.
    auto text = slider != nullptr ? slider->getUnitOf (slider->getValue()) : juce::String();
    if (text.isEmpty())
        text = units[(size_t) selected].shown;

    const auto colour = isHighlighted ? s.colours.text : s.colours.textSecondary;
    g.setColour (colour);
    g.setFont (getFont());
    g.drawText (text, bounds.withTrimmedRight (arrowRoom - 6.0f).withTrimmedLeft (1.0f), juce::Justification::centred, false);

    const juce::Point<float> tip (bounds.getRight() - 7.0f, bounds.getCentreY() + 1.5f);
    juce::Path arrow;
    arrow.startNewSubPath (tip.x - 2.6f, tip.y - 2.8f);
    arrow.lineTo (tip);
    arrow.lineTo (tip.x + 2.6f, tip.y - 2.8f);
    g.setColour (colour.withMultipliedAlpha (0.8f));
    g.strokePath (arrow, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace gallium::editor
