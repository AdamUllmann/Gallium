#include "WaveformEditor.h"

#include "Skin.h"

#include <cmath>
#include <utility>

namespace gallium::editor
{

using gallium::CustomWave;
using gallium::OscillatorNode;

namespace
{
    /** A shape as a path across `area` (-1 at the bottom, +1 at the top). */
    juce::Path shapePath (const CustomWave::Shape& shape, juce::Rectangle<float> area, bool closeCycle)
    {
        juce::Path p;
        const int n = CustomWave::numPoints;
        const int count = closeCycle ? n + 1 : n;
        for (int i = 0; i < count; ++i)
        {
            const float x = area.getX() + area.getWidth() * (float) i / (float) (closeCycle ? n : n - 1);
            const float y = area.getCentreY() - shape[(size_t) (i % n)] * area.getHeight() * 0.5f;
            if (i == 0) p.startNewSubPath (x, y);
            else        p.lineTo (x, y);
        }
        return p;
    }
}

// -- WavePreview ---------------------------------------------------------------------

WavePreview::WavePreview (OscillatorNode& node) : osc (node)
{
    setTooltip ("Click to draw your own waveform, or build it from harmonics");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    startTimerHz (10);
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
    if (w != shownWaveform || version != shownVersion)
    {
        shownWaveform = w;
        shownVersion = version;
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

    g.setColour (skin.colours.trace);
    g.strokePath (shapePath (shapeFor (osc), area, true),
                  juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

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

        const auto path = shapePath (panel.shape, a, false);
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
        drawTo (e.position);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drawing)
            drawTo (e.position);
    }

    void mouseUp (const juce::MouseEvent&) override { drawing = false; }

private:
    /** Sets every point from the last mouse position to this one, along the straight line between them. */
    void drawTo (juce::Point<float> pos)
    {
        const auto a = area();
        const auto indexAt = [&] (float x) { return (x - a.getX()) / a.getWidth() * (float) (CustomWave::numPoints - 1); };
        const auto valueAt = [&] (float y) { return juce::jlimit (-1.0f, 1.0f, (a.getCentreY() - y) / (a.getHeight() * 0.5f)); };

        const float i0 = indexAt (last.x), i1 = indexAt (pos.x);
        const float v0 = valueAt (last.y), v1 = valueAt (pos.y);
        const int from = juce::jlimit (0, CustomWave::numPoints - 1, (int) std::round (juce::jmin (i0, i1)));
        const int to = juce::jlimit (0, CustomWave::numPoints - 1, (int) std::round (juce::jmax (i0, i1)));
        for (int i = from; i <= to; ++i)
        {
            const float t = std::abs (i1 - i0) < 1.0e-3f ? 1.0f : ((float) i - i0) / (i1 - i0);
            panel.shape[(size_t) i] = v0 + (v1 - v0) * juce::jlimit (0.0f, 1.0f, t);
        }
        last = pos;
        panel.shapeEdited();
        repaint();
    }

    WaveEditorPanel& panel;
    juce::Point<float> last;
    bool drawing = false; // not when the press only closed a menu
};

// -- Harmonics view ------------------------------------------------------------------

class WaveEditorPanel::HarmonicsView : public juce::Component
{
public:
    static constexpr int shown = 64; // harmonics with bars (the rest of the shape's are kept as they are)

    explicit HarmonicsView (WaveEditorPanel& p) : panel (p) {}

    juce::Rectangle<float> previewArea() const { return getLocalBounds().toFloat().reduced (10.0f, 8.0f).removeFromTop (44.0f); }
    juce::Rectangle<float> levelArea() const
    {
        auto a = getLocalBounds().toFloat().reduced (10.0f, 8.0f);
        a.removeFromTop (52.0f);
        a.removeFromBottom (14.0f); // numbers
        return a.removeFromTop (a.getHeight() * 0.72f);
    }
    juce::Rectangle<float> phaseArea() const
    {
        auto a = getLocalBounds().toFloat().reduced (10.0f, 8.0f);
        a.removeFromTop (52.0f);
        a.removeFromBottom (14.0f);
        a.removeFromTop (a.getHeight() * 0.72f + 8.0f);
        return a;
    }

    float barX (int h) const { const auto a = levelArea(); return a.getX() + a.getWidth() * (float) (h - 1) / (float) shown; }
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
        g.strokePath (shapePath (CustomWave::normalised (panel.shape), pa, true), juce::PathStrokeType (1.4f));

        const auto la = levelArea(), ph = phaseArea();
        g.setColour (skin.colours.textDim.withAlpha (0.12f));
        g.fillRect (la);
        g.fillRect (ph);
        g.setColour (skin.colours.textDim.withAlpha (0.35f));
        g.drawHorizontalLine (juce::roundToInt (ph.getCentreY()), ph.getX(), ph.getRight());

        const float w = barWidth();
        for (int h = 1; h <= shown; ++h)
        {
            const float x = barX (h);
            const float level = juce::jlimit (0.0f, 1.0f, panel.harmonics.level[(size_t) h]);
            const bool hot = h == hovered;
            g.setColour (hot ? skin.colours.accent : skin.colours.trace);
            if (level > 0.0f)
                g.fillRect (juce::Rectangle<float> (x + 1.0f, la.getBottom() - level * la.getHeight(), juce::jmax (1.0f, w - 2.0f), level * la.getHeight()));

            // Phase: up from the middle for positive, down for negative (only where the harmonic sounds).
            if (level > 0.02f)
            {
                const float phase = panel.harmonics.phase[(size_t) h] / juce::MathConstants<float>::pi; // -1 .. 1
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
            const float level = panel.harmonics.level[(size_t) hovered];
            const int degrees = juce::roundToInt (panel.harmonics.phase[(size_t) hovered] * 180.0f / juce::MathConstants<float>::pi);
            const auto text = "Harmonic " + juce::String (hovered) + ":  " + juce::String (juce::roundToInt (level * 100.0f))
                            + "%,  phase " + (degrees > 0 ? "+" : "") + juce::String (degrees) + juce::String::fromUTF8 ("°");
            g.setColour (skin.colours.text);
            g.drawText (text, la.reduced (6.0f, 2.0f), juce::Justification::topLeft, false);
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

    void mouseDown (const juce::MouseEvent& e) override
    {
        editing = true;
        editingPhase = e.position.y >= phaseArea().getY() - 4.0f;
        erasing = e.mods.isPopupMenu();
        last = e.position;
        editTo (e.position);
    }

    void mouseDrag (const juce::MouseEvent& e) override { if (editing) editTo (e.position); }
    void mouseUp (const juce::MouseEvent&) override     { editing = false; }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // Double-click a phase bar: back to 0.
        if (e.position.y >= phaseArea().getY() - 4.0f)
            if (const int h = harmonicAt (e.position.x); h > 0)
            {
                panel.harmonics.phase[(size_t) h] = 0.0f;
                changed();
            }
    }

private:
    int harmonicAt (float x) const
    {
        const int h = 1 + (int) std::floor ((x - levelArea().getX()) / barWidth());
        return juce::isPositiveAndBelow (h - 1, shown) ? h : 0;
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

        const int h0 = juce::jlimit (1, shown, 1 + (int) std::floor ((last.x - la.getX()) / barWidth()));
        const int h1 = juce::jlimit (1, shown, 1 + (int) std::floor ((pos.x - la.getX()) / barWidth()));
        const float v0 = valueAt (last.y), v1 = valueAt (pos.y);
        for (int h = juce::jmin (h0, h1); h <= juce::jmax (h0, h1); ++h)
        {
            const float t = h0 == h1 ? 1.0f : (float) (h - h0) / (float) (h1 - h0);
            const float v = v0 + (v1 - v0) * t;
            if (editingPhase)
                panel.harmonics.phase[(size_t) h] = erasing ? 0.0f : v;
            else
                panel.harmonics.level[(size_t) h] = erasing ? 0.0f : v;
        }
        last = pos;
        hovered = h1;
        changed();
    }

    void changed()
    {
        panel.shape = CustomWave::fromHarmonics (panel.harmonics);
        panel.shapeEdited();
        repaint();
    }

    WaveEditorPanel& panel;
    juce::Point<float> last;
    bool editing = false; // as DrawView::drawing
    bool editingPhase = false, erasing = false;
    int hovered = 0;
};

// -- WaveEditorPanel -----------------------------------------------------------------

WaveEditorPanel::WaveEditorPanel (std::weak_ptr<gallium::Node> osc, std::function<void()> changedCallback)
    : oscillator (std::move (osc)), onChanged (std::move (changedCallback))
{
    if (auto node = oscillator.lock())
        if (auto* o = dynamic_cast<OscillatorNode*> (node.get()))
            shape = WavePreview::shapeFor (*o);
    harmonicsFromShape();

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

    hint.setFont (juce::FontOptions (11.5f));
    hint.setColour (juce::Label::textColourId, gallium::skin::get().colours.textDim);
    addAndMakeVisible (hint);

    drawTab.setToggleState (true, juce::dontSendNotification);
    showView (false);
    setSize (600, 380);
    startTimerHz (30);
}

WaveEditorPanel::~WaveEditorPanel()
{
    stopTimer();
}

void WaveEditorPanel::showView (bool harmonicsShown)
{
    if (harmonicsShown)
        harmonicsFromShape();
    drawView->setVisible (! harmonicsShown);
    harmonicsView->setVisible (harmonicsShown);
    smoothButton.setVisible (! harmonicsShown);
    hint.setText (harmonicsShown ? "Drag across the bars to set each harmonic's level (top) and phase (bottom). Right-drag clears; double-click a phase for 0."
                                 : "Drag across the display to draw one cycle of the waveform.",
                  juce::dontSendNotification);
    resized();
    repaint();
}

void WaveEditorPanel::harmonicsFromShape()
{
    harmonics = CustomWave::toHarmonics (shape);
    float peak = 0.0f;
    for (int h = 1; h <= CustomWave::numHarmonics; ++h)
        peak = juce::jmax (peak, harmonics.level[(size_t) h]);
    for (int h = 1; h <= CustomWave::numHarmonics; ++h)
    {
        auto& level = harmonics.level[(size_t) h];
        level = peak > 1.0e-6f ? level / peak : 0.0f;
        if (level < 1.0e-3f)
        {
            // Silent (only rounding noise): no level, and phase 0, so
            // raising it later starts it in step, as a plain sine.
            level = 0.0f;
            harmonics.phase[(size_t) h] = 0.0f;
        }
    }
}

void WaveEditorPanel::startFrom (int waveform)
{
    shape = CustomWave::basicShape (waveform);
    harmonicsFromShape();
    shapeEdited();
    drawView->repaint();
    harmonicsView->repaint();
}

void WaveEditorPanel::smooth()
{
    // A small circular blur: each point averaged with its neighbours.
    auto copy = shape;
    const int n = CustomWave::numPoints;
    for (int i = 0; i < n; ++i)
    {
        float sum = 0.0f;
        for (int k = -3; k <= 3; ++k)
            sum += copy[(size_t) ((i + k + n) % n)];
        shape[(size_t) i] = sum / 7.0f;
    }
    shapeEdited();
    drawView->repaint();
}

void WaveEditorPanel::shapeEdited()
{
    dirty = true; // played on the next tick, at most 30 times a second
}

void WaveEditorPanel::timerCallback()
{
    if (! dirty)
        return;
    dirty = false;

    if (auto node = oscillator.lock())
        if (auto* osc = dynamic_cast<OscillatorNode*> (node.get()))
        {
            osc->setCustomWave (shape);
            osc->setWaveform (OscillatorNode::Waveform::custom);
            if (onChanged)
                onChanged();
        }
}

void WaveEditorPanel::paint (juce::Graphics& g)
{
    juce::ignoreUnused (g);
}

void WaveEditorPanel::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (26);
    drawTab.setBounds (top.removeFromLeft (70));
    harmonicsTab.setBounds (top.removeFromLeft (86));
    top.removeFromLeft (12);
    if (smoothButton.isVisible())
        smoothButton.setBounds (top.removeFromRight (70));
    top.removeFromRight (6);
    for (auto* b : { &triangleButton, &squareButton, &sawButton, &sineButton })
    {
        b->setBounds (top.removeFromRight (b == &triangleButton || b == &squareButton ? 62 : 48));
        top.removeFromRight (4);
    }
    startLabel.setBounds (top.removeFromRight (78));

    area.removeFromTop (8);
    hint.setBounds (area.removeFromBottom (20));
    area.removeFromBottom (4);
    drawView->setBounds (area);
    harmonicsView->setBounds (area);
}

} // namespace gallium::editor
