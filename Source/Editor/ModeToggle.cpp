#include "ModeToggle.h"
#include "Skin.h"

#include <cmath>
#include <utility>

namespace gallium::editor
{

ModeToggle::ModeToggle()
{
    setSize (186, 28);
}

void ModeToggle::setView (View newView, bool animate)
{
    view = newView;
    targetSlide = (float) (int) newView;

    if (animate)
    {
        startTimerHz (60);
    }
    else
    {
        currentSlide = targetSlide;
        stopTimer();
        repaint();
    }
}

void ModeToggle::timerCallback()
{
    currentSlide += (targetSlide - currentSlide) * easing;

    if (std::abs (targetSlide - currentSlide) < 0.01f)
    {
        currentSlide = targetSlide;
        stopTimer();
    }

    repaint();
}

void ModeToggle::mouseDown (const juce::MouseEvent& e)
{
    pressed = ! e.mods.isPopupMenu();
}

void ModeToggle::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (pressed, false) || ! getLocalBounds().contains (e.getPosition()))
        return; // or the press only closed a menu

    const int segment = juce::jlimit (0, numSegments - 1, e.x * numSegments / juce::jmax (1, getWidth()));
    if (segment != (int) view && onRequest)
        onRequest ((View) segment);
}

void ModeToggle::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const auto& colours = gallium::skin::get().colours;

    gallium::skin::drawToggleTrack (g, bounds);

    const float segmentWidth = bounds.getWidth() / (float) numSegments;
    auto pillBounds = juce::Rectangle<float> (currentSlide * segmentWidth, 0.0f, segmentWidth, bounds.getHeight()).reduced (2.0f);
    gallium::skin::drawToggleSelection (g, pillBounds);

    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    const char* labels[] = { "Board", "Graph", "Text" };
    for (int i = 0; i < numSegments; ++i)
    {
        g.setColour (i == (int) view ? gallium::skin::toggleSelectedTextColour() : colours.toggleText);
        g.drawText (labels[i], bounds.withX (bounds.getX() + segmentWidth * (float) i).withWidth (segmentWidth),
                    juce::Justification::centred);
    }
}

} // namespace gallium::editor
