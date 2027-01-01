#include "WavetableView.h"
#include "NodeComponent.h"
#include "Skin.h"
#include "../Graph/Sounds.h"

#include <cmath>

namespace gallium::editor
{

namespace
{
    constexpr int waveSize = gallium::Wavetable::waveSize;

    /** One wave, or part of the way from it to the next, as `points` numbers, each the average of what it stands for. */
    std::vector<float> outline (const float* waves, int count, float at, int points)
    {
        const int first = juce::jlimit (0, count - 1, (int) at);
        const float blend = first + 1 < count ? juce::jlimit (0.0f, 1.0f, at - (float) first) : 0.0f;
        const float* const a = waves + (size_t) first * waveSize;
        const float* const b = blend > 0.0f ? a + waveSize : a;

        std::vector<float> line ((size_t) points);
        for (int p = 0; p < points; ++p)
        {
            const int from = (int) ((juce::int64) p * waveSize / points), to = juce::jmax (from + 1, (int) ((juce::int64) (p + 1) * waveSize / points));
            float sum = 0.0f;
            for (int i = from; i < to; ++i)
                sum += a[i] + (b[i] - a[i]) * blend;
            line[(size_t) p] = sum / (float) (to - from);
        }
        return line;
    }

    std::vector<float> outline (const float* waves, int count, float at, int points, const WarpPicture& warps)
    {
        return warps.isOn() ? warps.warp (outline (waves, count, at, 1024), points) : outline (waves, count, at, points);
    }

    /** Where the waves stand: the front one low on the left, the others further back, up and to the right, and smaller. */
    struct Stand
    {
        juce::Rectangle<float> area;

        juce::Point<float> at (float depth, float x, float level) const
        {
            const float back = depth * 1.5f / (1.0f + 0.5f * depth); // closer together the further away
            const float size = 1.0f - 0.24f * back;
            const float width = area.getWidth() * 0.80f * size, height = area.getHeight() * 0.235f * size;
            const float left = area.getX() + back * area.getWidth() * (1.0f - 0.80f * 0.76f);
            const float middle = juce::jmap (back, area.getBottom() - area.getHeight() * 0.235f, area.getY() + area.getHeight() * 0.235f * 0.76f);
            return { left + x * width, middle - level * height };
        }
    };

    juce::Path standing (const Stand& stand, const std::vector<float>& line, float depth)
    {
        juce::Path path;
        const int n = (int) line.size();
        for (int i = 0; i <= n; ++i)
        {
            const auto p = stand.at (depth, (float) i / (float) n, line[(size_t) (i % n)]);
            if (i == 0) path.startNewSubPath (p);
            else        path.lineTo (p);
        }
        return path;
    }

    juce::Path closed (const Stand& stand, juce::Path path, float depth, float level)
    {
        path.lineTo (stand.at (depth, 1.0f, level));
        path.lineTo (stand.at (depth, 0.0f, level));
        path.closeSubPath();
        return path;
    }

    int pointsFor (float width) { return juce::jlimit (32, 512, juce::roundToInt (width * 0.9f)); }
}

namespace wavepicture
{

void drawStack (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float blend, float strength, const WarpPicture& warps)
{
    if (waves == nullptr || count < 1)
        return;
    const auto& c = skin::get().colours;
    const Stand stand { area };
    const int points = pointsFor (area.getWidth());

    // As many waves as can be told apart, and the ways between them, all of
    // them close enough to look like a surface.
    const int shown = juce::jmin (count, juce::jmax (6, juce::roundToInt (area.getHeight() / 3.2f)));
    const int between = shown > 1 && blend > 0.0f ? juce::jmax (1, (int) std::ceil (area.getHeight() * 0.6f / (float) (shown - 1)) - 1) : 0;

    const auto draw = [&] (float at, bool isWave)
    {
        const float depth = count > 1 ? at / (float) (count - 1) : 0.0f;
        const auto path = standing (stand, outline (waves, count, at, points, warps), depth);
        const float there = isWave ? 1.0f : blend;
        g.setColour (c.display.withAlpha (there * (between > 0 ? juce::jmap (blend, 0.72f, 0.45f) : 0.72f))); // hides what's behind it
        g.fillPath (closed (stand, path, depth, -1.05f));
        g.setColour (c.trace.withAlpha (there * strength * (isWave ? 1.0f : 0.5f) * (0.72f - 0.46f * depth)));
        g.strokePath (path, juce::PathStrokeType (area.getHeight() > 60.0f ? 1.0f : 0.8f));
    };
    const auto wave = [&] (int i) { return shown > 1 ? juce::roundToInt ((double) i * (count - 1) / (shown - 1)) : 0; };

    for (int i = shown - 1; i >= 0; --i)
    {
        if (i + 1 < shown)
            for (int k = between; k >= 1; --k)
            {
                const float position = (float) wave (i) + (float) ((wave (i + 1) - wave (i)) * k) / (float) (between + 1);
                draw (gallium::WavetableScan::settled (position / (float) (count - 1), blend, count), false);
            }
        draw ((float) wave (i), true);
    }
}

void drawInStack (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float at, const WarpPicture& warps)
{
    if (waves == nullptr || count < 1)
        return;
    const auto& c = skin::get().colours;
    const Stand stand { area };
    const float depth = count > 1 ? juce::jlimit (0.0f, 1.0f, at / (float) (count - 1)) : 0.0f;
    const auto path = standing (stand, outline (waves, count, at, pointsFor (area.getWidth()), warps), depth);

    g.setColour (c.traceAlt.withAlpha (0.16f));
    g.fillPath (closed (stand, path, depth, 0.0f));
    g.setColour (c.traceAlt.withAlpha (0.25f));
    g.strokePath (path, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.traceAlt);
    g.strokePath (path, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawGhostInStack (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float at, juce::Colour colour, const WarpPicture& warps)
{
    if (waves == nullptr || count < 1)
        return;
    const float depth = count > 1 ? juce::jlimit (0.0f, 1.0f, at / (float) (count - 1)) : 0.0f;
    g.setColour (colour);
    g.strokePath (standing (Stand { area }, outline (waves, count, at, pointsFor (area.getWidth()), warps), depth), juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

std::vector<float> lineOf (const float* waves, int count, float at, int points)
{
    return waves != nullptr && count > 0 ? outline (waves, count, at, points) : std::vector<float>();
}

juce::Path pathAlone (const float* waves, int count, juce::Rectangle<float> area, float at)
{
    juce::Path path;
    if (waves == nullptr || count < 1)
        return path;
    const auto line = outline (waves, count, at, pointsFor (area.getWidth() * 1.4f));
    const int n = (int) line.size();
    for (int i = 0; i <= n; ++i)
    {
        const juce::Point<float> p (area.getX() + area.getWidth() * (float) i / (float) n, area.getCentreY() - line[(size_t) (i % n)] * area.getHeight() * 0.5f);
        if (i == 0) path.startNewSubPath (p);
        else        path.lineTo (p);
    }
    return path;
}

void drawAlone (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float at, juce::Colour colour, float thickness)
{
    g.setColour (colour);
    g.strokePath (pathAlone (waves, count, area, at), juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace wavepicture

//==============================================================================
WavetableView::WavetableView (gallium::OscillatorNode& node) : osc (node)
{
    addAndMakeVisible (still);
    addAndMakeVisible (moving);
    startTimerHz (30);
    timerCallback();
}

WavetableView::~WavetableView()
{
    stopTimer();
}

void WavetableView::resized()
{
    still.setBounds (getLocalBounds());
    moving.setBounds (getLocalBounds());
}

bool WavetableView::canDrag() const
{
    return table != nullptr && table->getNumWaves() > 1 && osc.tablePositionInput.mode.load() == gallium::InputSourceMode::constant;
}

void WavetableView::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return;

    const auto now = osc.getTable();
    const bool isMissing = osc.isTableMissing();
    const float howBlended = juce::jlimit (0.0f, 1.0f, osc.tableBlendInput.getShown().now);
    if (now != table || isMissing != missing || std::abs (howBlended - blend) > 0.01f || (howBlended <= 0.0f) != (blend <= 0.0f))
    {
        table = now;
        missing = isMissing;
        blend = howBlended;
        at = -1.0f;
        still.repaint();
    }
    // Something may move a warp all the time, and there's a lot to draw: every other time will do.
    if (const auto warped = WarpPicture::of (osc); ! warped.looksLike (warps) && ! std::exchange (justWarped, true))
    {
        warps = warped;
        at = -1.0f;
        still.repaint();
    }
    else
        justWarped = false;
    setTooltip (missing ? "Gallium can't find this wavetable's file, so it's silent. Click to choose it"
                        : canDrag() ? "The whole wavetable, with the wave that's playing lit up. Drag up and down to go through it, or click to change it"
                                    : "The whole wavetable, with the wave that's playing lit up. Click to change it");
    setMouseCursor (! missing && canDrag() ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::PointingHandCursor);

    const float position = osc.getShownTablePosition();
    const auto copies = UnisonPicture::of (osc);
    if (std::abs (position - at) > 0.004f || ! copies.looksLike (unison))
    {
        at = position;
        unison = copies;
        moving.repaint();
    }
}

void WavetableView::mouseDown (const juce::MouseEvent&)
{
    pressed = true;
    dragFrom = osc.tablePositionInput.constantValue.load();
}

void WavetableView::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed && canDrag() && ! e.mouseWasClicked() && onDrag)
        onDrag (juce::jlimit (0.0f, 1.0f, dragFrom - (float) e.getDistanceFromDragStartY() / (float) getHeight()));
}

void WavetableView::mouseUp (const juce::MouseEvent& e)
{
    if (! std::exchange (pressed, false) || ! e.mouseWasClicked())
        return;
    if (const auto& clicked = missing ? onFind : onEdit)
        clicked();
}

void WavetableView::Still::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (s.shape.fieldCorner, 6.0f);
    skin::drawDisplayBackground (g, bounds, corner);
    if (view.table != nullptr)
        wavepicture::drawStack (g, view.table->getWave (0), view.table->getNumWaves(), view.pictureArea(), view.blend, 1.0f, view.warps);
    else
    {
        g.setColour (view.missing ? s.colours.danger : s.colours.textDim);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawFittedText (view.missing ? sounds::Reference::fromString (view.osc.getTableName(), view.osc.isTableInPack()).getFileName() + " is missing\nClick to find it" : juce::String ("No wavetable"),
                          getLocalBounds().reduced (8), juce::Justification::centred, 3);
    }
    skin::drawDisplayBorder (g, bounds, corner);
}

void WavetableView::Moving::paint (juce::Graphics& g)
{
    if (view.table == nullptr)
        return;
    const int count = view.table->getNumWaves();
    if (view.unison.tables > 0.0f && count > 1) // or they're all on the one that's lit
        view.unison.forEachGhost (skin::get().colours.traceAlt, [&] (int, const gallium::Unison::Copy&, float along, juce::Colour colour)
        {
            const float where = gallium::WavetableScan::settled (view.osc.tablePositionInput.getShown().now + along, view.blend, count);
            wavepicture::drawGhostInStack (g, view.table->getWave (0), count, view.pictureArea(), where, colour, view.warps);
        });
    wavepicture::drawInStack (g, view.table->getWave (0), count, view.pictureArea(), view.at, view.warps);
    g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.setColour (skin::get().colours.displayText);
    g.drawText (juce::String (juce::roundToInt (view.at) + 1) + " / " + juce::String (count), getLocalBounds().reduced (7, 4).removeFromBottom (12), juce::Justification::centredRight);
}

} // namespace gallium::editor
