#include "ModeToggle.h"

#include <cmath>

namespace gallium::editor
{

ModeToggle::ModeToggle()
{
    setSize (140, 28);
}

void ModeToggle::setTextMode (bool shouldBeTextMode, bool animate)
{
    textModeActive = shouldBeTextMode;
    targetSlide = shouldBeTextMode ? 0.0f : 1.0f;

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

void ModeToggle::mouseUp (const juce::MouseEvent& e)
{
    juce::ignoreUnused (e);

    if (onToggle)
        onToggle (! textModeActive); // request the opposite of the current confirmed state
}

void ModeToggle::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff2a2a32));
    g.fillRoundedRectangle (bounds, bounds.getHeight() * 0.5f);

    const float pillWidth = bounds.getWidth() * 0.5f;
    const float pillX = currentSlide * (bounds.getWidth() - pillWidth);
    auto pillBounds = juce::Rectangle<float> (pillX, 0.0f, pillWidth, bounds.getHeight()).reduced (2.0f);

    g.setColour (juce::Colour (0xff4fa3e0));
    g.fillRoundedRectangle (pillBounds, pillBounds.getHeight() * 0.5f);

    g.setFont (juce::Font (13.0f, juce::Font::bold));

    auto textHalf = bounds.removeFromLeft (bounds.getWidth() * 0.5f);
    g.setColour (textModeActive ? juce::Colours::white : juce::Colours::lightgrey);
    g.drawText ("{;}", textHalf, juce::Justification::centred);

    g.setColour (! textModeActive ? juce::Colours::white : juce::Colours::lightgrey);
    g.drawText ("Graph", bounds, juce::Justification::centred);
}

} // namespace gallium::editor
