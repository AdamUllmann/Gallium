#pragma once

#include <JuceHeader.h>

namespace gallium::editor::logo
{

/**
    Gallium's logo, drawn in code: a hollow orange ring (an input) joined by
    a cable to a solid blue dot (an output). The shapes are the ones in
    Resources/Logo, on the same 120 x 120 grid, scaled to fill `area` (a
    square in the middle of it, if it isn't square).
*/

/** In full colour, with the highlights. For sizes from about 40 px up. */
void drawColour (juce::Graphics& g, juce::Rectangle<float> area);

/** In flat colours, with thicker parts and one bend in the cable: the
    drawing for small sizes, where the full one turns to mush. */
void drawSmall (juce::Graphics& g, juce::Rectangle<float> area);

/** The shape alone, in one colour. Draw it inside a transparency layer to
    make it faint, so the parts don't double up where they overlap. */
void drawSilhouette (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour);

/** A button-sized logo that does something when clicked: the toolbar's. */
class Button : public juce::Button
{
public:
    Button();
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override;
};

} // namespace gallium::editor::logo
