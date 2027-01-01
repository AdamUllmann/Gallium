#include "WaveformEditor.h"

#include "Skin.h"
#include "WavetableBrowser.h"
#include "WavetableView.h"
#include "../Graph/WavetableLibrary.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace gallium::editor
{

using gallium::CustomWave;
using gallium::OscillatorNode;
using gallium::Wavetable;

namespace
{
    /** A wave as a path across `area` (-1 at the bottom, +1 at the top). */
    juce::Path wavePath (const float* wave, int size, juce::Rectangle<float> area, bool closeCycle)
    {
        juce::Path p;
        const int count = closeCycle ? size + 1 : size;
        for (int i = 0; i < count; ++i)
        {
            const float x = area.getX() + area.getWidth() * (float) i / (float) (closeCycle ? size : size - 1);
            const float y = area.getCentreY() - wave[i % size] * area.getHeight() * 0.5f;
            if (i == 0) p.startNewSubPath (x, y);
            else        p.lineTo (x, y);
        }
        return p;
    }

    /** The basic shapes for a wavetable, each a sum of sines that all start
        with the cycle, so that going from one to another never cancels
        anything out (a drawn waveform's own, CustomWave::basicShape(), don't). */
    float inStep (int waveform, double at)
    {
        switch (waveform)
        {
            case 1:  return at <= 0.0 ? 0.0f : (float) (1.0 - 2.0 * at);
            case 2:  return at <= 0.0 || juce::exactlyEqual (at, 0.5) ? 0.0f : at < 0.5 ? 1.0f : -1.0f;
            case 3:  return (float) (at < 0.25 ? 4.0 * at : at < 0.75 ? 2.0 - 4.0 * at : 4.0 * at - 4.0);
            default: return (float) std::sin (juce::MathConstants<double>::twoPi * at);
        }
    }

    float peakOf (const float* wave, int size)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (wave, size);
        return juce::jmax (-range.getStart(), range.getEnd());
    }

    /** What a changed wavetable is called. */
    juce::String nameWhenEdited (const OscillatorNode& osc)
    {
        if (osc.getTableName().isEmpty())
            return "My wavetable";
        const auto name = WavetableBrowser::displayName (osc);
        const auto reference = gallium::sounds::Reference::fromString (osc.getTableName(), osc.isTableInPack());
        const bool isOnlyHere = ! gallium::wavetables::isBuiltIn (reference.name) && gallium::sounds::fileOf (reference.id) == juce::File();
        return isOnlyHere || name.endsWith (" edited") ? name : name + " edited";
    }
}

// -- WavePreview ---------------------------------------------------------------------

WavePreview::WavePreview (OscillatorNode& node) : osc (node)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    startTimerHz (10);
    timerCallback();
}

WavePreview::~WavePreview()
{
    stopTimer();
}

CustomWave::Shape WavePreview::shapeFor (const OscillatorNode& node)
{
    const auto w = node.getWaveform();
    if (w == OscillatorNode::Waveform::custom)
        return CustomWave::normalised (node.getCustomWave());
    return CustomWave::basicShape ((int) w);
}

int WavePreview::startsAt (const OscillatorNode& node)
{
    const auto w = node.getWaveform();
    return w == OscillatorNode::Waveform::saw ? CustomWave::numPoints / 2 : w == OscillatorNode::Waveform::triangle ? CustomWave::numPoints * 3 / 4 : 0;
}

CustomWave::Shape WavePreview::drawnFromTheMiddle (const OscillatorNode& node)
{
    auto shape = shapeFor (node);
    std::rotate (shape.begin(), shape.begin() + startsAt (node), shape.end());
    return shape;
}

std::vector<float> WavePreview::oneCycle (const OscillatorNode& node)
{
    const auto w = node.getWaveform();
    if (w == OscillatorNode::Waveform::custom)
    {
        const auto shape = shapeFor (node);
        return { shape.begin(), shape.end() };
    }
    std::vector<float> cycle (2048);
    for (size_t i = 0; i < cycle.size(); ++i)
    {
        const float x = (float) i / (float) cycle.size();
        cycle[i] = w == OscillatorNode::Waveform::saw      ? 2.0f * x - 1.0f
                 : w == OscillatorNode::Waveform::square   ? (x < 0.5f ? 1.0f : -1.0f)
                 : w == OscillatorNode::Waveform::triangle ? 4.0f * std::abs (x - 0.5f) - 1.0f
                                                           : std::sin (juce::MathConstants<float>::twoPi * x);
    }
    return cycle;
}

void WavePreview::setLit (bool shouldBeLit)
{
    if (std::exchange (lit, shouldBeLit) != shouldBeLit)
        repaint();
}

void WavePreview::timerCallback()
{
    if (! isMouseOver())
        setLit (false); // nothing says the mouse has left while the editor is open
    const int w = (int) osc.getWaveform();
    const int version = osc.getCustomWaveVersion();
    const bool isTable = osc.getWaveform() == OscillatorNode::Waveform::wavetable;
    if (const auto copies = UnisonPicture::of (osc); ! copies.looksLike (unison))
    {
        unison = copies;
        repaint();
    }
    if (const auto now = WarpPicture::of (osc); ! now.looksLike (warps))
    {
        warps = now;
        repaint();
    }
    const bool hasGhosts = unison.isOn();
    const int rate = isTable || hasGhosts || warps.isOn() ? 30 : 10;
    if (getTimerInterval() != 1000 / rate)
        startTimerHz (rate);
    if (w != shownWaveform || version != shownVersion || hasGhosts != tellsOfGhosts)
    {
        shownWaveform = w;
        shownVersion = version;
        tellsOfGhosts = hasGhosts;
        setTooltip (juce::String (isTable ? "The wave that's playing. Click to change it" : "Click to draw your own waveform, or build it from harmonics")
                    + (hasGhosts ? ".\nThe faint ones are Unison's other copies, in one colour for each side" : ""));
        repaint();
    }

    const auto now = isTable ? osc.getTable() : nullptr;
    const float position = isTable ? osc.getShownTablePosition() : 0.0f;
    if (now != table || std::abs (position - at) > 0.004f)
    {
        table = now;
        at = position;
        repaint();
    }
}

void WavePreview::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.fieldCorner, 5.0f);
    gallium::skin::drawDisplayBackground (g, bounds, corner);

    const auto area = bounds.reduced (5.0f, 6.0f);
    g.setColour (skin.colours.textDim.withAlpha (0.25f));
    g.drawHorizontalLine (juce::roundToInt (area.getCentreY()), area.getX(), area.getRight());

    juce::Path line;
    juce::Colour colour = skin.colours.trace;
    std::function<std::vector<float> (float)> lineOf; // for Unison's other copies
    if (shownWaveform == (int) OscillatorNode::Waveform::wavetable)
    {
        colour = skin.colours.traceAlt; // what it's lit up with in the whole table's picture (WavetableView)
        if (table != nullptr)
        {
            const int count = table->getNumWaves();
            lineOf = [this, count, points = juce::roundToInt (area.getWidth() * 1.4f)] (float along)
            {
                const float where = juce::exactlyEqual (along, 0.0f) ? at : gallium::WavetableScan::settled (osc.tablePositionInput.getShown().now + along, osc.tableBlendInput.getShown().now, count);
                return warps.isOn() ? warps.warp (wavepicture::lineOf (table->getWave (0), count, where, 1024), 2 * points)
                                    : wavepicture::lineOf (table->getWave (0), count, where, points);
            };
            if (warps.isOn())
            {
                const auto warped = lineOf (0.0f);
                line = wavePath (warped.data(), (int) warped.size(), area, false);
            }
            else
                line = wavepicture::pathAlone (table->getWave (0), count, area, at);
        }
    }
    else if (warps.isOn())
    {
        const auto warped = warps.warp (oneCycle (osc), juce::roundToInt (area.getWidth() * 3.0f), (double) startsAt (osc) / CustomWave::numPoints);
        line = wavePath (warped.data(), (int) warped.size(), area, false);
        lineOf = [warped] (float) { return warped; };
    }
    else
    {
        const auto shape = drawnFromTheMiddle (osc);
        line = wavePath (shape.data(), CustomWave::numPoints, area, true);
        lineOf = [shape] (float) { return std::vector<float> (shape.begin(), shape.end()); };
    }

    if (! line.isEmpty())
    {
        juce::Path under (line); // from the wave to the middle, very faintly
        under.lineTo (area.getRight(), area.getCentreY());
        under.lineTo (area.getX(), area.getCentreY());
        under.closeSubPath();
        g.setColour (colour.withMultipliedAlpha (0.08f));
        g.fillPath (under);

        unison.draw (g, area, colour, lineOf);
        g.setColour (colour);
        g.strokePath (line, juce::PathStrokeType (unison.isOn() ? 1.8f : 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if (lit)
    {
        g.setColour (skin.colours.accent.withAlpha (0.12f));
        g.fillRoundedRectangle (bounds, corner);
    }
    gallium::skin::drawDisplayBorder (g, bounds, corner);
}

void WavePreview::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (pressed, false) && e.mouseWasClicked() && onClick)
        onClick();
}

// -- Draw view -----------------------------------------------------------------------

class WaveEditorPanel::DrawView : public juce::Component
{
public:
    explicit DrawView (WaveEditorPanel& p) : panel (p) { setMouseCursor (juce::MouseCursor::CrosshairCursor); }

    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (10.0f, 10.0f); }

    void paint (juce::Graphics& g) override
    {
        const auto& skin = gallium::skin::get();
        const auto bounds = getLocalBounds().toFloat();
        gallium::skin::drawDisplayBackground (g, bounds, 6.0f);
        const auto a = area();

        g.setColour (skin.colours.textDim.withAlpha (0.15f));
        for (int i = 1; i < 8; ++i)
            g.drawVerticalLine (juce::roundToInt (a.getX() + a.getWidth() * (float) i / 8.0f), a.getY(), a.getBottom());
        for (float level : { 0.5f, -0.5f })
            g.drawHorizontalLine (juce::roundToInt (a.getCentreY() - level * a.getHeight() * 0.5f), a.getX(), a.getRight());
        g.setColour (skin.colours.textDim.withAlpha (0.4f));
        g.drawHorizontalLine (juce::roundToInt (a.getCentreY()), a.getX(), a.getRight());

        const auto path = wavePath (panel.wave(), panel.length(), a, false);
        juce::Path fill (path);
        fill.lineTo (a.getRight(), a.getCentreY());
        fill.lineTo (a.getX(), a.getCentreY());
        fill.closeSubPath();
        g.setColour (skin.colours.trace.withAlpha (0.15f));
        g.fillPath (fill);
        g.setColour (skin.colours.trace);
        g.strokePath (path, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        gallium::skin::drawDisplayBorder (g, bounds, 6.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        drawing = true;
        last = e.position;
        panel.begin();
        drawTo (e.position);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drawing)
            drawTo (e.position);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (drawing, false))
            panel.finish();
    }

private:
    /** Sets every point from the last mouse position to this one, along the straight line between them. */
    void drawTo (juce::Point<float> pos)
    {
        const auto a = area();
        const int points = panel.length();
        const auto indexAt = [&] (float x) { return (x - a.getX()) / a.getWidth() * (float) (points - 1); };
        const auto valueAt = [&] (float y) { return juce::jlimit (-1.0f, 1.0f, (a.getCentreY() - y) / (a.getHeight() * 0.5f)); };

        const float i0 = indexAt (last.x), i1 = indexAt (pos.x);
        const float v0 = valueAt (last.y), v1 = valueAt (pos.y);
        const float perPixel = (float) (points - 1) / a.getWidth(), around = perPixel > 1.0f ? perPixel * 0.5f : 0.0f; // no thinner than a pixel
        const int from = juce::jlimit (0, points - 1, (int) std::round (juce::jmin (i0, i1) - around));
        const int to = juce::jlimit (0, points - 1, (int) std::round (juce::jmax (i0, i1) + around));
        for (int i = from; i <= to; ++i)
        {
            const float t = std::abs (i1 - i0) < 1.0e-3f ? 1.0f : ((float) i - i0) / (i1 - i0);
            panel.wave()[i] = v0 + (v1 - v0) * juce::jlimit (0.0f, 1.0f, t);
        }
        last = pos;
        panel.drawn();
        repaint();
    }

    WaveEditorPanel& panel;
    juce::Point<float> last;
    bool drawing = false; // not when the press only closed a menu
};

// -- Harmonics view ------------------------------------------------------------------

class WaveEditorPanel::HarmonicsView : public juce::Component,
                                       private juce::ScrollBar::Listener
{
public:
    static constexpr int shown = 64; // at a time

    explicit HarmonicsView (WaveEditorPanel& p) : panel (p)
    {
        scrollBar.addListener (this);
        scrollBar.setAutoHide (false);
        addAndMakeVisible (scrollBar);
    }

    /** After it's another wave's harmonics. */
    void update()
    {
        scrollBar.setRangeLimits (1.0, panel.now.harmonics.getHighest() + 1.0, juce::dontSendNotification);
        scrollBar.setCurrentRange (first, shown, juce::dontSendNotification);
        first = juce::roundToInt (scrollBar.getCurrentRangeStart());
        repaint();
    }

    void resized() override { scrollBar.setBounds (levelArea().getSmallestIntegerContainer().withY (getHeight() - 13).withHeight (7)); }

    juce::Rectangle<float> previewArea() const { return getLocalBounds().toFloat().reduced (10.0f, 8.0f).removeFromTop (44.0f); }
    juce::Rectangle<float> barsArea() const { return getLocalBounds().toFloat().reduced (10.0f, 8.0f).withTrimmedTop (52.0f).withTrimmedBottom (22.0f); } // but for the numbers and the scrollbar
    juce::Rectangle<float> levelArea() const { return barsArea().removeFromTop (barsArea().getHeight() * 0.72f); }
    juce::Rectangle<float> phaseArea() const { return barsArea().withTrimmedTop (barsArea().getHeight() * 0.72f + 8.0f); }

    float barX (int h) const { const auto a = levelArea(); return a.getX() + a.getWidth() * (float) (h - first) / (float) shown; }
    float barWidth() const { return levelArea().getWidth() / (float) shown; }

    void paint (juce::Graphics& g) override
    {
        const auto& skin = gallium::skin::get();
        const auto bounds = getLocalBounds().toFloat();
        gallium::skin::drawDisplayBackground (g, bounds, 6.0f);

        // The shape these harmonics make.
        const auto pa = previewArea();
        g.setColour (skin.colours.textDim.withAlpha (0.3f));
        g.drawHorizontalLine (juce::roundToInt (pa.getCentreY()), pa.getX(), pa.getRight());
        g.setColour (skin.colours.trace);
        const float peak = juce::jmax (1.0e-6f, peakOf (panel.wave(), panel.length()));
        g.strokePath (wavePath (panel.wave(), panel.length(), pa.withSizeKeepingCentre (pa.getWidth(), pa.getHeight() / peak), true), juce::PathStrokeType (1.4f));

        const auto la = levelArea(), ph = phaseArea();
        g.setColour (skin.colours.textDim.withAlpha (0.12f));
        g.fillRect (la);
        g.fillRect (ph);
        g.setColour (skin.colours.textDim.withAlpha (0.35f));
        g.drawHorizontalLine (juce::roundToInt (ph.getCentreY()), ph.getX(), ph.getRight());

        const float w = barWidth();
        for (int h = first; h < first + shown; ++h)
        {
            const float x = barX (h);
            const float level = juce::jlimit (0.0f, 1.0f, panel.now.harmonics.level[(size_t) h]);
            const bool hot = h == hovered;
            g.setColour (hot ? skin.colours.accent : skin.colours.trace);
            if (level > 0.0f)
                g.fillRect (juce::Rectangle<float> (x + 1.0f, la.getBottom() - level * la.getHeight(), juce::jmax (1.0f, w - 2.0f), level * la.getHeight()));

            // Phase: up from the middle for positive, down for negative (only where the harmonic sounds).
            if (level > 0.02f)
            {
                const float phase = panel.now.harmonics.phase[(size_t) h] / juce::MathConstants<float>::pi; // -1 .. 1
                const float top = ph.getCentreY() - juce::jmax (0.0f, phase) * ph.getHeight() * 0.5f;
                const float height = std::abs (phase) * ph.getHeight() * 0.5f;
                g.setColour ((hot ? skin.colours.accent : skin.colours.warning).withAlpha (0.85f));
                g.fillRect (juce::Rectangle<float> (x + 1.0f, top, juce::jmax (1.0f, w - 2.0f), juce::jmax (1.0f, height)));
            }

            if (h == 1 || h % 8 == 0)
            {
                g.setColour (skin.colours.textDim);
                g.setFont (juce::FontOptions (10.0f));
                g.drawText (juce::String (h), juce::Rectangle<float> (x - 10.0f, ph.getBottom() + 2.0f, w + 20.0f, 12.0f),
                            juce::Justification::centred, false);
            }
        }

        g.setFont (juce::FontOptions (10.5f));
        g.setColour (skin.colours.textDim);
        g.drawText ("Level", la.reduced (4.0f, 2.0f), juce::Justification::topRight, false);
        g.drawText ("Phase", ph.reduced (4.0f, 2.0f), juce::Justification::topRight, false);

        if (hovered > 0)
        {
            const float level = panel.now.harmonics.level[(size_t) hovered];
            const int degrees = juce::roundToInt (panel.now.harmonics.phase[(size_t) hovered] * 180.0f / juce::MathConstants<float>::pi);
            const auto text = "Harmonic " + juce::String (hovered) + ":  " + juce::String (juce::roundToInt (level * 100.0f))
                            + "%,  phase " + (degrees > 0 ? "+" : "") + juce::String (degrees) + juce::String::fromUTF8 ("°");
            g.setColour (skin.colours.text);
            g.drawText (text, la.reduced (6.0f, 2.0f), juce::Justification::centredTop, false);
        }

        gallium::skin::drawDisplayBorder (g, bounds, 6.0f);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = harmonicAt (e.position.x);
        if (h != hovered)
        {
            hovered = h;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = 0;
        repaint();
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        const float by = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? -wheel.deltaX : -wheel.deltaY;
        scrollBar.setCurrentRangeStart (first + (by > 0.0f ? 8 : -8));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        editing = true;
        editingPhase = e.position.y >= phaseArea().getY() - 4.0f;
        erasing = e.mods.isPopupMenu();
        last = e.position;
        panel.begin();
        editTo (e.position);
    }

    void mouseDrag (const juce::MouseEvent& e) override { if (editing) editTo (e.position); }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (editing, false))
            panel.finish();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // Double-click a phase bar: back to 0.
        if (e.position.y >= phaseArea().getY() - 4.0f)
            if (const int h = harmonicAt (e.position.x); h > 0)
            {
                panel.begin();
                panel.now.harmonics.phase[(size_t) h] = 0.0f;
                changed();
                panel.finish();
            }
    }

private:
    int harmonicAt (float x) const
    {
        const int h = first + (int) std::floor ((x - levelArea().getX()) / barWidth());
        return juce::isPositiveAndBelow (h - first, shown) ? h : 0;
    }

    /** Sets every bar from the last mouse position to this one, along the line between them. */
    void editTo (juce::Point<float> pos)
    {
        const auto la = levelArea(), ph = phaseArea();
        const auto valueAt = [&] (float y)
        {
            if (editingPhase)
                return juce::jlimit (-1.0f, 1.0f, (ph.getCentreY() - y) / (ph.getHeight() * 0.5f)) * juce::MathConstants<float>::pi;
            return juce::jlimit (0.0f, 1.0f, (la.getBottom() - y) / la.getHeight());
        };

        const int h0 = juce::jlimit (first, first + shown - 1, first + (int) std::floor ((last.x - la.getX()) / barWidth()));
        const int h1 = juce::jlimit (first, first + shown - 1, first + (int) std::floor ((pos.x - la.getX()) / barWidth()));
        const float v0 = valueAt (last.y), v1 = valueAt (pos.y);
        for (int h = juce::jmin (h0, h1); h <= juce::jmax (h0, h1); ++h)
        {
            const float t = h0 == h1 ? 1.0f : (float) (h - h0) / (float) (h1 - h0);
            const float v = v0 + (v1 - v0) * t;
            if (editingPhase)
                panel.now.harmonics.phase[(size_t) h] = erasing ? 0.0f : v;
            else
                panel.now.harmonics.setLevel (h, erasing ? 0.0f : v);
        }
        last = pos;
        hovered = h1;
        changed();
    }

    void changed()
    {
        panel.harmonicsChanged();
        repaint();
    }

    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override
    {
        first = juce::roundToInt (newRangeStart);
        hovered = 0;
        repaint();
    }

    WaveEditorPanel& panel;
    juce::ScrollBar scrollBar { false };
    int first = 1; // the harmonic on the left
    juce::Point<float> last;
    bool editing = false; // as DrawView::drawing
    bool editingPhase = false, erasing = false;
    int hovered = 0;
};

// -- The waves along the bottom ------------------------------------------------------

class WaveEditorPanel::Strip : public juce::Component
{
public:
    static constexpr int cellWidth = 58, height = 48;

    explicit Strip (WaveEditorPanel& p) : panel (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    void update()
    {
        setSize (panel.count() * cellWidth, height);
        repaint();
    }

    juce::Rectangle<int> cell (int index) const { return { index * cellWidth, 0, cellWidth - 4, height }; }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto clip = g.getClipBounds();
        for (int i = juce::jmax (0, clip.getX() / cellWidth); i < panel.count() && i * cellWidth < clip.getRight(); ++i)
        {
            const auto r = cell (i).toFloat().reduced (0.5f);
            const bool chosen = i == panel.now.selected;
            g.setColour (s.colours.display);
            g.fillRoundedRectangle (r, 4.0f);
            const auto picture = r.reduced (5.0f, 0.0f).withTrimmedTop (5.0f).withTrimmedBottom (14.0f);
            if (panel.now.isTable)
                wavepicture::drawAlone (g, panel.now.waves.data() + (size_t) i * (size_t) Wavetable::waveSize, 1, picture,
                                        0.0f, chosen ? s.colours.trace : s.colours.trace.withMultipliedAlpha (0.65f), 1.2f);
            else
            {
                g.setColour (s.colours.trace);
                g.strokePath (wavePath (panel.wave(), panel.length(), picture, true), juce::PathStrokeType (1.2f));
            }
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.setColour (chosen ? s.colours.text : s.colours.textDim);
            g.drawText (juce::String (i + 1), r.withTrimmedTop (r.getHeight() - 13.0f), juce::Justification::centred);
            g.setColour (chosen ? s.colours.accent : s.colours.displayBorder);
            g.drawRoundedRectangle (r, 4.0f, chosen ? 1.8f : 1.0f);
        }

        // Where it's playing.
        if (panel.count() > 1 && panel.shownAt >= 0.0f)
        {
            g.setColour (s.colours.traceAlt);
            g.fillRoundedRectangle (markerX() - 7.0f, 1.0f, 14.0f, 3.0f, 1.5f);
        }

        if (moving)
        {
            g.setColour (s.colours.accent);
            g.fillRoundedRectangle ((float) (gap * cellWidth) - 3.5f, 0.0f, 3.0f, (float) height, 1.5f);
        }
    }

    float markerX() const { return (panel.shownAt + 0.5f) * (float) cellWidth - 2.0f; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = e.x / cellWidth;
        if (! juce::isPositiveAndBelow (pressed, panel.count()))
        {
            pressed = -1;
            return;
        }
        panel.select (pressed);
        beginDragAutoRepeat (40);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressed < 0 || ! (moving || std::abs (e.getDistanceFromDragStartX()) > 8))
            return;
        moving = true;
        gap = juce::jlimit (0, panel.count(), juce::roundToInt ((float) e.x / (float) cellWidth));
        const auto inView = e.getEventRelativeTo (&panel.stripViewport).getPosition();
        panel.stripViewport.autoScroll (inView.x, panel.stripViewport.getHeight() / 2, 40, 24);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        beginDragAutoRepeat (0);
        if (std::exchange (moving, false))
            panel.move (pressed, gap);
        pressed = -1;
        repaint();
    }

private:
    WaveEditorPanel& panel;
    int pressed = -1, gap = 0;
    bool moving = false;
};

// -- WaveEditorPanel -----------------------------------------------------------------

WaveEditorPanel::WaveEditorPanel (std::weak_ptr<gallium::Node> osc, std::function<void()> changedCallback)
    : oscillator (std::move (osc)), onChanged (std::move (changedCallback))
{
    now.waves.assign ((size_t) CustomWave::numPoints, 0.0f);
    now.isAsOpened = true;
    if (const auto* o = getOscillator())
    {
        opened = { o->getWaveform(), o->getTableName(), o->isTableInPack(), o->getTableWaves() };
        now.isTable = o->getWaveform() == OscillatorNode::Waveform::wavetable;
        if (const auto table = o->getTable(); now.isTable && table != nullptr)
        {
            now.waves.assign (table->getWave (0), table->getWave (0) + (size_t) table->getNumWaves() * Wavetable::waveSize);
            now.selected = juce::jlimit (0, table->getNumWaves() - 1, juce::roundToInt (o->getShownTablePosition()));
        }
        else if (now.isTable)
            now.waves.assign ((size_t) Wavetable::waveSize, 0.0f);
        else
        {
            const auto shape = WavePreview::shapeFor (*o);
            now.waves.assign (shape.begin(), shape.end());
        }
    }
    findHarmonics();

    setWantsKeyboardFocus (true);
    drawView = std::make_unique<DrawView> (*this);
    harmonicsView = std::make_unique<HarmonicsView> (*this);
    addChildComponent (*drawView);
    addChildComponent (*harmonicsView);

    for (auto* tab : { &drawTab, &harmonicsTab })
    {
        tab->setClickingTogglesState (true);
        tab->setRadioGroupId (4201);
        addAndMakeVisible (*tab);
    }
    drawTab.setConnectedEdges (juce::Button::ConnectedOnRight);
    harmonicsTab.setConnectedEdges (juce::Button::ConnectedOnLeft);
    drawTab.onClick = [this] { if (drawTab.getToggleState()) showView (false); };
    harmonicsTab.onClick = [this] { if (harmonicsTab.getToggleState()) showView (true); };

    startLabel.setFont (juce::FontOptions (12.0f));
    startLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (startLabel);
    int w = 0;
    for (auto* b : { &sineButton, &sawButton, &squareButton, &triangleButton })
    {
        const int waveform = w++;
        b->onClick = [this, waveform] { startFrom (waveform); };
        addAndMakeVisible (*b);
    }
    smoothButton.setTooltip ("Softens sharp corners in the drawing");
    smoothButton.onClick = [this] { smooth(); };
    addAndMakeVisible (smoothButton);
    addAndMakeVisible (closeButton);

    strip = std::make_unique<Strip> (*this);
    stripViewport.setViewedComponent (strip.get(), false);
    stripViewport.setScrollBarsShown (false, true);
    stripViewport.setScrollBarThickness (7);
    addAndMakeVisible (stripViewport);
    addButton.onClick = [this] { add(); };
    addAndMakeVisible (addButton);
    deleteButton.setTooltip ("Delete this wave");
    deleteButton.onClick = [this] { remove(); };
    addAndMakeVisible (deleteButton);
    saveButton.setTooltip ("Save this wavetable as a file of your own, to use in other patches too");
    saveButton.onClick = [this] { finish(); if (onSave) onSave(); };
    addAndMakeVisible (saveButton);

    hint.setFont (juce::FontOptions (11.5f));
    hint.setMinimumHorizontalScale (0.8f);
    hint.getProperties().set ("skinColour", "textDim");
    addAndMakeVisible (hint);

    drawTab.setToggleState (true, juce::dontSendNotification);
    showView (false);
    setSize (620, 440);
    showWaves();
    startTimerHz (30);
}

WaveEditorPanel::~WaveEditorPanel()
{
    stopTimer();
    if (toKeep)
        finish(); // closed in the middle of a drag
}

OscillatorNode* WaveEditorPanel::getOscillator() const
{
    const auto node = oscillator.lock();
    return dynamic_cast<OscillatorNode*> (node.get()); // it's the canvas's too, so it outlives this call
}

void WaveEditorPanel::showView (bool harmonicsShown)
{
    if (harmonicsShown && now.isDrawn)
        findHarmonics();
    harmonicsView->update();
    drawView->setVisible (! harmonicsShown);
    harmonicsView->setVisible (harmonicsShown);
    smoothButton.setVisible (! harmonicsShown);
    showHint();
    resized();
    repaint();
}

void WaveEditorPanel::showHint()
{
    hint.setText (harmonicsView->isVisible() ? "Drag across the bars to set each harmonic's level (top) and phase (bottom). Right-drag clears. Scroll for higher ones."
                                             : "Drag across the display to draw one cycle of the waveform.",
                  juce::dontSendNotification);
}

void WaveEditorPanel::tell (const juce::String& message)
{
    hint.setText (message, juce::dontSendNotification);
}

void WaveEditorPanel::findHarmonics()
{
    now.harmonics = gallium::WaveHarmonics (wave(), length());
    now.isDrawn = false;
}

void WaveEditorPanel::startFrom (int waveform)
{
    begin();
    if (now.isTable)
        for (int i = 0; i < length(); ++i)
            wave()[i] = inStep (waveform, (double) i / length());
    else
    {
        const auto shape = CustomWave::basicShape (waveform);
        std::copy (shape.begin(), shape.end(), wave());
    }
    findHarmonics();
    finish();
}

void WaveEditorPanel::smooth()
{
    // A small circular blur: each point averaged with its neighbours.
    begin();
    const int n = length(), reach = 3 * n / CustomWave::numPoints;
    const std::vector<float> copy (wave(), wave() + n);
    for (int i = 0; i < n; ++i)
    {
        float sum = 0.0f;
        for (int k = -reach; k <= reach; ++k)
            sum += copy[(size_t) ((i + k + n) % n)];
        wave()[i] = sum / (float) (2 * reach + 1);
    }
    findHarmonics();
    finish();
}

// -- Changing it --

void WaveEditorPanel::begin()
{
    if (toKeep)
        finish();
    undone.clear();
    done.push_back (now);
    now.isAsOpened = false;
    goToSelected(); // it may have been part of the way to another wave

    // A lot of steps back, but not of the biggest wavetables.
    size_t samples = 0;
    for (const auto& state : done)
        samples += state.waves.size();
    while (done.size() > 1 && (done.size() > 100 || samples > (size_t) 8 << 20))
    {
        samples -= done.front().waves.size();
        done.erase (done.begin());
    }
}

void WaveEditorPanel::drawn()
{
    now.isDrawn = true;
    changed();
}

void WaveEditorPanel::harmonicsChanged()
{
    now.harmonics.write (wave(), length());
    changed();
}

void WaveEditorPanel::changed()
{
    toPlay = toKeep = true; // played on the next tick, at most 30 times a second
    strip->repaint (strip->cell (now.selected));
}

void WaveEditorPanel::play()
{
    toPlay = false;
    auto* const osc = getOscillator();
    if (osc == nullptr)
        return;
    if (now.isTable)
    {
        const auto started = juce::Time::getMillisecondCounter();
        osc->tryTable (Wavetable::make (now.waves.data(), count(), osc->getTable().get()));
        osc->setWaveform (OscillatorNode::Waveform::wavetable);
        playNext = juce::Time::getMillisecondCounter() + 2 * (juce::Time::getMillisecondCounter() - started);
        return;
    }
    CustomWave::Shape shape;
    std::copy (now.waves.begin(), now.waves.end(), shape.begin());
    osc->setCustomWave (shape);
    osc->setWaveform (OscillatorNode::Waveform::custom);
}

void WaveEditorPanel::finish()
{
    toKeep = false;
    if (auto* osc = getOscillator(); osc != nullptr && now.isTable)
    {
        toPlay = false;
        if (now.isAsOpened && opened.written.isArray())
            osc->setTableWaves (opened.written);
        else if (now.isAsOpened)
            osc->setTable (opened.table, opened.isInPack);
        if (! now.isAsOpened || osc->isTableMissing())
            osc->setOwnTable (now.waves.data(), count(), nameWhenEdited (*osc));
        osc->setWaveform (OscillatorNode::Waveform::wavetable);
    }
    else if (osc != nullptr)
    {
        play();
        if (now.isAsOpened)
            osc->setWaveform (opened.waveform);
    }
    drawView->repaint();
    harmonicsView->update();
    strip->repaint();
    if (onChanged)
        onChanged();
}

void WaveEditorPanel::step (std::vector<State>& from, std::vector<State>& to)
{
    if (toKeep)
        finish();
    if (from.empty())
        return;
    to.push_back (std::move (now));
    now = std::move (from.back());
    from.pop_back();
    if (now.isDrawn)
        findHarmonics();
    showWaves();
    finish();
    goToSelected();
}

void WaveEditorPanel::timerCallback()
{
    if (toPlay && juce::Time::getMillisecondCounter() >= playNext)
        play();

    const auto* osc = getOscillator();
    const float at = osc != nullptr && now.isTable ? osc->getShownTablePosition() : -1.0f;
    if (std::abs (at - shownAt) > 0.004f)
    {
        const auto marker = [this] { return juce::Rectangle<float> (strip->markerX() - 8.0f, 0.0f, 16.0f, 5.0f).getSmallestIntegerContainer(); };
        strip->repaint (marker());
        shownAt = at;
        strip->repaint (marker());
    }
}

// -- The waves --

void WaveEditorPanel::showWaves()
{
    strip->update();
    addButton.setButtonText (now.isTable ? "Add" : "Add a wave");
    addButton.setTooltip (now.isTable ? "Add a wave after this one: a copy of it, to change" : "Make a wavetable of it: waves that WT Position goes through");
    addButton.setEnabled (count() < Wavetable::maxWaves);
    deleteButton.setVisible (now.isTable);
    deleteButton.setEnabled (count() > 1);
    saveButton.setVisible (now.isTable);
    resized();
    drawView->repaint();
    harmonicsView->update();

    // The one on show in view, with some of the next to either side.
    const auto view = stripViewport.getViewArea();
    if (const auto cell = strip->cell (now.selected); cell.getX() < view.getX() || cell.getRight() > view.getRight())
        stripViewport.setViewPosition (juce::jmax (0, cell.getCentreX() - view.getWidth() / 2), 0);
}

void WaveEditorPanel::select (int index)
{
    if (toKeep)
        finish();
    if (std::exchange (now.selected, juce::jlimit (0, count() - 1, index)) != now.selected)
        findHarmonics();
    showWaves();
    goToSelected();
}

void WaveEditorPanel::goToSelected()
{
    auto* osc = getOscillator();
    if (osc == nullptr || ! now.isTable || osc->tablePositionInput.mode.load() != gallium::InputSourceMode::constant)
        return;
    osc->tablePositionInput.constantValue = count() > 1 ? (float) now.selected / (float) (count() - 1) : 0.0f;
    if (onChanged)
        onChanged();
}

void WaveEditorPanel::add()
{
    if (count() >= Wavetable::maxWaves)
        return;
    begin();
    if (! now.isTable)
    {
        // As it sounds: a drawn waveform is always played at full scale.
        CustomWave::Shape shape;
        std::copy (now.waves.begin(), now.waves.end(), shape.begin());
        shape = CustomWave::normalised (shape);
        now.isTable = true;
        now.waves.assign ((size_t) Wavetable::waveSize, 0.0f);
        gallium::wavetables::stretchCycle (shape.data(), CustomWave::numPoints, now.waves.data());
    }
    const std::vector<float> copy (wave(), wave() + length());
    now.waves.insert (now.waves.begin() + (std::ptrdiff_t) (now.selected + 1) * length(), copy.begin(), copy.end());
    ++now.selected;
    findHarmonics();
    showWaves();
    finish();
    goToSelected();
}

void WaveEditorPanel::remove()
{
    if (! now.isTable || count() < 2)
        return;
    begin();
    now.waves.erase (now.waves.begin() + (std::ptrdiff_t) now.selected * length(), now.waves.begin() + (std::ptrdiff_t) (now.selected + 1) * length());
    now.selected = juce::jmin (now.selected, count() - 1);
    findHarmonics();
    showWaves();
    finish();
    goToSelected();
}

void WaveEditorPanel::move (int from, int gap)
{
    const int to = gap > from ? gap - 1 : gap;
    if (to == from || ! juce::isPositiveAndBelow (from, count()) || ! juce::isPositiveAndBelow (to, count()))
        return;
    begin();
    const auto at = [this] (int wave) { return now.waves.begin() + (std::ptrdiff_t) wave * length(); };
    if (to > from)
        std::rotate (at (from), at (from + 1), at (to + 1));
    else
        std::rotate (at (to), at (from), at (from + 1));
    now.selected = to;
    showWaves();
    finish();
    goToSelected();
}

bool WaveEditorPanel::keyPressed (const juce::KeyPress& key)
{
    const auto command = juce::ModifierKeys::commandModifier;
    if (key == juce::KeyPress ('z', command, 0))
        step (done, undone);
    else if (key == juce::KeyPress ('z', command | juce::ModifierKeys::shiftModifier, 0) || key == juce::KeyPress ('y', command, 0))
        step (undone, done);
    else if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
        select (now.selected + (key == juce::KeyPress::rightKey ? 1 : -1));
    else if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        remove();
    else
        return false;
    return true;
}

void WaveEditorPanel::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (26);
    drawTab.setBounds (top.removeFromLeft (70));
    harmonicsTab.setBounds (top.removeFromLeft (86));
    top.removeFromLeft (12);
    closeButton.setBounds (top.removeFromRight (CloseButton::size));
    top.removeFromRight (8);
    smoothButton.setBounds (top.removeFromRight (70)); // its place is kept while it's hidden, so the others stay put
    top.removeFromRight (6);
    for (auto* b : { &triangleButton, &squareButton, &sawButton, &sineButton })
    {
        b->setBounds (top.removeFromRight (b == &triangleButton || b == &squareButton ? 62 : 48));
        top.removeFromRight (4);
    }
    startLabel.setBounds (top.removeFromRight (78));

    area.removeFromTop (8);
    auto bottom = area.removeFromBottom (24);
    if (saveButton.isVisible())
        saveButton.setBounds (bottom.removeFromRight (84));
    hint.setBounds (bottom.withTrimmedRight (8));
    area.removeFromBottom (6);

    auto waves = area.removeFromBottom (Strip::height + 9); // and its scrollbar
    auto buttons = waves.removeFromRight (84).withHeight (Strip::height);
    addButton.setBounds (deleteButton.isVisible() ? buttons.removeFromTop (22) : buttons.withSizeKeepingCentre (84, 26));
    deleteButton.setBounds (buttons.removeFromBottom (22));
    waves.removeFromRight (8);
    stripViewport.setBounds (waves);
    area.removeFromBottom (8);
    drawView->setBounds (area);
    harmonicsView->setBounds (area);
}

} // namespace gallium::editor
