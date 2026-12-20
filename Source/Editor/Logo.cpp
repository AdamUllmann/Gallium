#include "Logo.h"

#include <cmath>

namespace gallium::editor::logo
{

namespace
{
    // The logo's grid and parts, as in Resources/Logo/*.svg.
    constexpr float gridSize = 120.0f;
    constexpr float ringX = 31.0f, ringY = 31.0f, ringRadius = 11.5f, ringStroke = 9.5f;
    constexpr float dotX = 87.0f, dotY = 87.0f, dotRadius = 17.0f;
    constexpr float cableWidth = 8.5f;
    constexpr float diagonal = 0.70710678f;

    const juce::Colour inputOrange { 0xffe0a030 }, outputBlue { 0xff4fa3e0 }, cableSilver { 0xffc4cad6 };

    /** Maps the logo's grid onto `area`. */
    struct Grid
    {
        explicit Grid (juce::Rectangle<float> area)
        {
            const float side = juce::jmin (area.getWidth(), area.getHeight());
            box = juce::Rectangle<float> (side, side).withCentre (area.getCentre());
            scale = side / gridSize;
        }

        juce::Point<float> at (float x, float y) const { return box.getPosition() + juce::Point<float> (x, y) * scale; }
        float size (float s) const { return s * scale; }

        juce::Rectangle<float> box;
        float scale = 1.0f;
    };

    /** The cable: a sine wave laid along the diagonal from the ring to the dot. */
    juce::Path cable (const Grid& grid, float startInset, float endInset, float amplitude, float cycles)
    {
        const juce::Point<float> from (ringX + startInset * diagonal, ringY + startInset * diagonal);
        const juce::Point<float> to (dotX - endInset * diagonal, dotY - endInset * diagonal);
        const juce::Point<float> across (diagonal, -diagonal);

        juce::Path p;
        constexpr int steps = 48;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / (float) steps;
            const auto q = from + (to - from) * t + across * (amplitude * std::sin (juce::MathConstants<float>::twoPi * cycles * t));
            const auto point = grid.at (q.x, q.y);
            if (i == 0)
                p.startNewSubPath (point);
            else
                p.lineTo (point);
        }
        return p;
    }

    juce::Path fullCable (const Grid& grid)  { return cable (grid, ringRadius + ringStroke * 0.5f - 2.0f, dotRadius - 4.0f, 8.0f, 1.0f); }
    juce::Path smallCable (const Grid& grid) { return cable (grid, ringRadius + 3.0f, dotRadius - 4.0f, 7.0f, 0.5f); }

    juce::PathStrokeType roundStroke (float width)
    {
        return { width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded };
    }

    juce::Rectangle<float> circle (const Grid& grid, float x, float y, float radius)
    {
        return juce::Rectangle<float> (grid.size (radius * 2.0f), grid.size (radius * 2.0f)).withCentre (grid.at (x, y));
    }

    /** A diagonal shine across `bounds`: light at the top left, deep at the bottom right. */
    juce::ColourGradient shine (juce::Rectangle<float> bounds, juce::Colour light, juce::Colour mid, juce::Colour deep)
    {
        juce::ColourGradient gradient (light, bounds.getTopLeft(), deep, bounds.getBottomRight(), false);
        gradient.addColour (0.5, mid);
        return gradient;
    }

    /** A short white arc on a circle, from `fromDegrees` to `toDegrees` (0 is to the right, clockwise). */
    void highlight (juce::Graphics& g, const Grid& grid, float x, float y, float radius,
                    float fromDegrees, float toDegrees, float width)
    {
        juce::Path arc;
        const auto c = grid.at (x, y);
        const float r = grid.size (radius);
        // addCentredArc counts from twelve o'clock; the logo's angles from three o'clock.
        arc.addCentredArc (c.x, c.y, r, r, 0.0f,
                           juce::degreesToRadians (fromDegrees + 90.0f), juce::degreesToRadians (toDegrees + 90.0f), true);
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.strokePath (arc, roundStroke (grid.size (width)));
    }
}

void drawColour (juce::Graphics& g, juce::Rectangle<float> area)
{
    const Grid grid (area);

    // The cable: dark underneath, silver, then a bright line along the top.
    const auto path = fullCable (grid);
    g.setColour (juce::Colour (0xff5d6577));
    g.strokePath (path, roundStroke (grid.size (cableWidth)));
    g.setColour (cableSilver);
    g.strokePath (path, roundStroke (grid.size (cableWidth * 0.65f)),
                  juce::AffineTransform::translation (0.0f, -grid.size (cableWidth * 0.1f)));
    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.strokePath (path, roundStroke (grid.size (cableWidth * 0.22f)),
                  juce::AffineTransform::translation (0.0f, -grid.size (cableWidth * 0.25f)));

    // The input ring and the output dot, lit from the top left.
    const auto ringBounds = circle (grid, ringX, ringY, ringRadius + ringStroke * 0.5f);
    g.setGradientFill (shine (ringBounds, juce::Colour (0xffffd27a), inputOrange, juce::Colour (0xffa86a12)));
    juce::Path ring;
    ring.addEllipse (circle (grid, ringX, ringY, ringRadius));
    g.strokePath (ring, juce::PathStrokeType (grid.size (ringStroke)));

    const auto dotBounds = circle (grid, dotX, dotY, dotRadius);
    g.setGradientFill (shine (dotBounds, juce::Colour (0xffa9dcff), outputBlue, juce::Colour (0xff1f6aa5)));
    g.fillEllipse (dotBounds);

    highlight (g, grid, ringX, ringY, ringRadius, 195.0f, 250.0f, ringStroke * 0.3f);
    highlight (g, grid, dotX, dotY, dotRadius * 0.68f, 195.0f, 255.0f, dotRadius * 0.22f);
}

void drawSmall (juce::Graphics& g, juce::Rectangle<float> area)
{
    const Grid grid (area);

    g.setColour (cableSilver);
    g.strokePath (smallCable (grid), roundStroke (grid.size (11.0f)));

    juce::Path ring;
    ring.addEllipse (circle (grid, ringX, ringY, ringRadius + 1.0f));
    g.setColour (inputOrange);
    g.strokePath (ring, juce::PathStrokeType (grid.size (ringStroke + 3.0f)));

    g.setColour (outputBlue);
    g.fillEllipse (circle (grid, dotX, dotY, dotRadius + 2.0f));
}

void drawSilhouette (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    const Grid grid (area);
    g.setColour (colour);

    g.strokePath (fullCable (grid), roundStroke (grid.size (cableWidth)));

    juce::Path ring;
    ring.addEllipse (circle (grid, ringX, ringY, ringRadius));
    g.strokePath (ring, juce::PathStrokeType (grid.size (ringStroke)));

    g.fillEllipse (circle (grid, dotX, dotY, dotRadius));
}

//==============================================================================
Button::Button() : juce::Button ("Gallium")
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Button::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto area = getLocalBounds().toFloat();

    if (highlighted || down)
    {
        g.setColour (juce::Colours::white.withAlpha (down ? 0.12f : 0.07f));
        g.fillRoundedRectangle (area, 5.0f);
    }

    area = area.reduced (1.0f);
    if (juce::jmin (area.getWidth(), area.getHeight()) < 40.0f)
        drawSmall (g, area);
    else
        drawColour (g, area);
}

} // namespace gallium::editor::logo
