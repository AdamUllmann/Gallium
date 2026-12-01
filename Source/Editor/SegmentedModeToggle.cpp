#include "SegmentedModeToggle.h"
#include "Skin.h"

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

void SegmentedModeToggle::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const auto& colours = gallium::skin::get().colours;
    gallium::skin::drawToggleTrack (g, bounds);

    const int n = labels.size();
    if (n <= 0)
        return;

    const float segWidth = bounds.getWidth() / (float) n;

    auto highlight = juce::Rectangle<float> (segWidth * (float) selectedIndex, 0.0f, segWidth, bounds.getHeight())
                          .reduced (2.0f);
    gallium::skin::drawToggleSelection (g, highlight);

    g.setFont (juce::Font (11.5f, juce::Font::bold));
    for (int i = 0; i < n; ++i)
    {
        auto segBounds = juce::Rectangle<float> (segWidth * (float) i, 0.0f, segWidth, bounds.getHeight());
        g.setColour (i == selectedIndex ? gallium::skin::toggleSelectedTextColour() : colours.toggleText);
        g.drawText (labels[i], segBounds, juce::Justification::centred);
    }
}

void SegmentedModeToggle::mouseUp (const juce::MouseEvent& e)
{
    const int n = labels.size();
    if (n <= 0)
        return;

    const float segWidth = (float) getWidth() / (float) n;
    int clicked = (int) (e.position.x / segWidth);
    clicked = juce::jlimit (0, n - 1, clicked);

    setSelectedIndex (clicked, juce::sendNotification);
}

} // namespace gallium::editor
