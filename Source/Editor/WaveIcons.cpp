#include "WaveIcons.h"

#include <array>
#include <cmath>

namespace gallium::editor
{

namespace
{
    // All of them are drawn in a box this big, and the coordinates below are in it.
    constexpr float boxWidth = 18.0f, boxHeight = 15.0f;

    const juce::Path& outline (int waveform)
    {
        static const std::array<juce::Path, 5> shapes { // only ever drawn, so only on the message thread
            juce::Drawable::parseSVGPath ("M1 7.5Q5 -3.5 9 7.5T17 7.5"),       // sine
            juce::Drawable::parseSVGPath ("M1.5 7.5L9 2.5V12.5L16.5 7.5"),      // saw
            juce::Drawable::parseSVGPath ("M2 12.5V2.5H9V12.5H16V2.5"),        // square
            juce::Drawable::parseSVGPath ("M1 7.5L5 2.5L13 12.5L17 7.5"),      // triangle
            juce::Drawable::parseSVGPath ("M0.5 8.1C1.3 3.9 2.3 1.5 3.5 1.5S5.1 5.1 6.3 5.1S7.7 2.9 8.9 3.7S9.9 13.3 11.7 13.3S12.9 8.9 14.3 8.9S15.9 11.5 17.5 8.1"), // custom
        };
        return shapes[(size_t) juce::jlimit (0, (int) shapes.size() - 1, waveform)];
    }

    /** One of a wavetable's waves: a sine at the front, turning into a saw further back. */
    float waveBehind (int row, float at)
    {
        const float sine = std::sin (juce::MathConstants<float>::twoPi * at), saw = 2.0f * std::fmod (at + 0.5f, 1.0f) - 1.0f;
        const float mix = 0.425f * (float) row;
        return sine * (1.0f - mix) + saw * mix;
    }

    void drawTable (juce::Graphics& g, juce::AffineTransform place, juce::Colour colour)
    {
        constexpr int rows = 3, points = 28;
        constexpr float width = 13.0f, height = 2.6f, right = 2.9f, back = 4.0f; // each stands this much further right and up
        const auto pointOn = [&] (int row, float at)
        {
            return juce::Point<float> (at * width + (float) row * right, 14.2f - height - (float) row * back - waveBehind (row, at) * height);
        };
        const auto stroke = [&g, &place] (const juce::Path& path, float thickness)
        {
            g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
        };

        for (const float edge : { 0.0f, 1.0f }) // the sheet they're on
        {
            juce::Path side;
            side.startNewSubPath (pointOn (0, edge));
            for (int row = 1; row < rows; ++row)
                side.lineTo (pointOn (row, edge));
            g.setColour (colour.withMultipliedAlpha (0.45f));
            stroke (side, 0.9f);
        }
        for (int row = rows; --row >= 0;)
        {
            juce::Path wave;
            for (int i = 0; i <= points; ++i)
            {
                const auto p = pointOn (row, (float) i / (float) points);
                if (i == 0) wave.startNewSubPath (p);
                else        wave.lineTo (p);
            }
            g.setColour (colour.withMultipliedAlpha (row == 0 ? 1.0f : row == 1 ? 0.75f : 0.55f)); // fading into the distance
            stroke (wave, row == 0 ? 1.4f : 1.0f);
        }
    }
}

void drawWaveIcon (juce::Graphics& g, int waveform, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto place = juce::AffineTransform::translation (area.getCentreX() - boxWidth * 0.5f, area.getCentreY() - boxHeight * 0.5f);
    if (waveform == 5)
    {
        drawTable (g, place, colour);
        return;
    }
    g.setColour (colour);
    g.strokePath (outline (waveform), juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), place);
}

} // namespace gallium::editor
