#include "SegmentedModeToggle.h"
#include "Skin.h"

#include <utility>
#include <vector>

namespace gallium::editor
{

SegmentedModeToggle::SegmentedModeToggle (std::initializer_list<juce::String> segmentLabels)
{
    for (auto& label : segmentLabels)
        labels.add (label);

    setSize (juce::jmax (60, labels.size() * 44), 22);
}

void SegmentedModeToggle::setSelectedIndex (int newIndex, juce::NotificationType notify)
{
    newIndex = juce::jlimit (0, juce::jmax (0, labels.size() - 1), newIndex);

    if (newIndex == selectedIndex)
        return;

    selectedIndex = newIndex;
    repaint();

    if (notify == juce::sendNotification && onChange)
        onChange (selectedIndex);
}

juce::Font SegmentedModeToggle::getFont() const { return juce::Font (juce::FontOptions (11.5f, juce::Font::bold)); }

juce::Rectangle<float> SegmentedModeToggle::getSegment (int index) const
{
    const auto font = getFont();
    const int n = labels.size();
    const float equal = (float) getWidth() / (float) n;

    std::vector<float> widths;
    float total = 0.0f, widest = 0.0f;
    for (auto& label : labels)
    {
        widths.push_back (juce::GlyphArrangement::getStringWidth (font, label));
        total += widths.back();
        widest = juce::jmax (widest, widths.back());
    }

    const float room = 14.0f; // left and right of a label together, inside its pill
    if (drawPicture != nullptr || widest + room <= equal)
        return { equal * (float) index, 0.0f, equal, (float) getHeight() };

    const float spare = ((float) getWidth() - total) / (float) n;
    float x = 0.0f;
    for (int i = 0; i < index; ++i)
        x += widths[(size_t) i] + spare;
    return { x, 0.0f, widths[(size_t) index] + spare, (float) getHeight() };
}

int SegmentedModeToggle::segmentAt (juce::Point<float> p) const
{
    for (int i = 0; i < labels.size(); ++i)
        if (getSegment (i).contains (p))
            return i;
    return -1;
}

void SegmentedModeToggle::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const auto& colours = gallium::skin::get().colours;
    gallium::skin::drawToggleTrack (g, bounds);

    const int n = labels.size();
    if (n <= 0)
        return;

    gallium::skin::drawToggleSelection (g, getSegment (selectedIndex).reduced (2.0f));

    g.setFont (getFont());
    for (int i = 0; i < n; ++i)
    {
        const auto segBounds = getSegment (i);
        const auto colour = i == selectedIndex ? gallium::skin::toggleSelectedTextColour() : colours.toggleText;
        g.setColour (colour);
        if (drawPicture != nullptr)
            drawPicture (g, i, segBounds, colour);
        else
            g.drawText (labels[i], segBounds, juce::Justification::centred);
    }
}

juce::String SegmentedModeToggle::getTooltip()
{
    if (drawPicture == nullptr)
        return juce::SettableTooltipClient::getTooltip();
    const int i = segmentAt (getMouseXYRelative().toFloat());
    return i >= 0 ? labels[i] : juce::String();
}

void SegmentedModeToggle::mouseDown (const juce::MouseEvent& e)
{
    pressed = e.mods.isPopupMenu() ? -1 : segmentAt (e.position);
}

void SegmentedModeToggle::mouseUp (const juce::MouseEvent& e)
{
    const int from = std::exchange (pressed, -1); // -1 too when the press only closed a menu
    if (from >= 0 && segmentAt (e.position) == from)
        setSelectedIndex (from, juce::sendNotification);
}

} // namespace gallium::editor
