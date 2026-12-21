#include "VisualizerNodeComponent.h"
#include "NodeComponent.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

namespace
{
    // Display grid and label colours from the skin.
    juce::Colour gridColour() { return gallium::skin::get().colours.displayGrid; }
    juce::Colour strongGrid() { const auto& c = gallium::skin::get().colours; return c.displayGrid.interpolatedWith (c.displayText, 0.35f); }
    juce::Colour axisText()   { return gallium::skin::get().colours.displayText; }
}

namespace
{
    constexpr int specResolutionChoices[4] = { 512, 1024, 2048, 4096 };
}

// ------------------------------------------------------------------------
// KnobControl
// ------------------------------------------------------------------------

VisualizerNodeComponent::KnobControl::KnobControl()
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 14);
    slider.getProperties().set ("knobPadding", 4); // the default 10 leaves these small knobs tiny
    addAndMakeVisible (slider);
}

void VisualizerNodeComponent::KnobControl::setCaption (const juce::String& text)
{
    // Drawn by the slider itself, like every other node's knob and slider captions.
    setSliderCaption (slider, text);
}

void VisualizerNodeComponent::KnobControl::resized()
{
    slider.setBounds (getLocalBounds());
}

// ------------------------------------------------------------------------
// VisualizerNodeComponent
// ------------------------------------------------------------------------

VisualizerNodeComponent::VisualizerNodeComponent (gallium::VisualizerNode& visualizerNode)
    : NodeComponent (visualizerNode), viz (visualizerNode), display (visualizerNode)
{
    nodeWidth = 260; // wider default than other nodes -- a tiny visualizer isn't very useful

    modeTabs.setSelectedIndex ((int) viz.getDisplayMode());
    modeTabs.onChange = [this] (int newIndex)
    {
        viz.setDisplayMode (static_cast<gallium::VisualizerNode::DisplayMode> (newIndex));
        display.resetUpdateTiming();
        showKnobsForCurrentMode();

        // showKnobsForCurrentMode() only toggles visibility -- it never
        // assigns bounds. layoutExtraContent() is what actually positions
        // a mode's knobs (it only ever positions whichever mode is
        // current when it runs), and the only thing that normally
        // triggers it is the overall node's size actually changing, which
        // switching tabs alone does not do. Without this, a mode's knobs
        // only ever get real bounds the first time a layout pass happens
        // to run while that mode is already active -- in practice, only
        // via a resize -- leaving them invisible (stuck at their default
        // zero-size bounds) on every other tab the very first time it's
        // selected.
        resized();

        display.repaint();
    };
    addAndMakeVisible (modeTabs);

    setUpKnobRow();
    showKnobsForCurrentMode();

    addAndMakeVisible (display);

    resizeGrip.onResize = [this] (int newWidth, int newHeight) { setEditorSize (newWidth, newHeight); };
    addAndMakeVisible (resizeGrip);

    updateSize();
}

void VisualizerNodeComponent::setUpKnobRow()
{
    // -- Oscilloscope: Update, Window, dB Range --
    oscKnobs[0].setCaption ("Update");
    oscKnobs[0].slider.setRange (1.0, 120.0, 1.0);
    oscKnobs[0].slider.setTextValueSuffix (" Hz");
    oscKnobs[0].slider.setValue (viz.getOscUpdateHz(), juce::dontSendNotification);
    oscKnobs[0].slider.onValueChange = [this] { viz.setOscUpdateHz ((float) oscKnobs[0].slider.getValue()); };

    oscKnobs[1].setCaption ("Window");
    oscKnobs[1].slider.setRange (5.0, 100.0, 1.0);
    oscKnobs[1].slider.setTextValueSuffix (" ms");
    oscKnobs[1].slider.setValue (viz.getOscWindowMs(), juce::dontSendNotification);
    oscKnobs[1].slider.onValueChange = [this] { viz.setOscWindowMs ((float) oscKnobs[1].slider.getValue()); };

    oscKnobs[2].setCaption ("dB Range");
    oscKnobs[2].slider.setRange (-24.0, 48.0, 1.0);
    oscKnobs[2].slider.setTextValueSuffix (" dB");
    oscKnobs[2].slider.setValue (viz.getOscDbRangeGain(), juce::dontSendNotification);
    oscKnobs[2].slider.onValueChange = [this] { viz.setOscDbRangeGain ((float) oscKnobs[2].slider.getValue()); };

    // -- Spectrum: Resolution, Update, dB Range --
    specKnobs[0].setCaption ("Resolution");
    specKnobs[0].slider.setRange (0.0, 3.0, 1.0); // index into specResolutionChoices
    specKnobs[0].slider.textFromValueFunction = [] (double v) -> juce::String
    {
        const int idx = juce::jlimit (0, 3, (int) v);
        return juce::String (specResolutionChoices[idx]);
    };
    specKnobs[0].slider.valueFromTextFunction = [this] (const juce::String& text) -> double
    {
        const int typed = text.trim().getIntValue();
        for (int i = 0; i < 4; ++i)
            if (specResolutionChoices[i] == typed)
                return (double) i;
        return specKnobs[0].slider.getValue();
    };
    {
        int startIdx = 2; // 2048, matching VisualizerNode's own default
        for (int i = 0; i < 4; ++i)
            if (specResolutionChoices[i] == viz.getSpecResolution())
                startIdx = i;
        specKnobs[0].slider.setValue ((double) startIdx, juce::dontSendNotification);
    }
    specKnobs[0].slider.onValueChange = [this]
    {
        const int idx = juce::jlimit (0, 3, (int) specKnobs[0].slider.getValue());
        viz.setSpecResolution (specResolutionChoices[idx]);
    };

    specKnobs[1].setCaption ("Update");
    specKnobs[1].slider.setRange (1.0, 120.0, 1.0); // combined with a high Resolution, the direct-DFT cost (see DisplayPanel's own comment) gets genuinely non-trivial at the top of this range -- dial either one back if it feels sluggish
    specKnobs[1].slider.setTextValueSuffix (" Hz");
    specKnobs[1].slider.setValue (viz.getSpecUpdateHz(), juce::dontSendNotification);
    specKnobs[1].slider.onValueChange = [this] { viz.setSpecUpdateHz ((float) specKnobs[1].slider.getValue()); };

    specKnobs[2].setCaption ("dB Range");
    specKnobs[2].slider.setRange (24.0, 120.0, 1.0);
    specKnobs[2].slider.setTextValueSuffix (" dB");
    specKnobs[2].slider.setValue (viz.getSpecDbRange(), juce::dontSendNotification);
    specKnobs[2].slider.onValueChange = [this] { viz.setSpecDbRange ((float) specKnobs[2].slider.getValue()); };

    // -- Vectorscope: Update, Range, Sample Count --
    vecKnobs[0].setCaption ("Update");
    vecKnobs[0].slider.setRange (1.0, 120.0, 1.0);
    vecKnobs[0].slider.setTextValueSuffix (" Hz");
    vecKnobs[0].slider.setValue (viz.getVecUpdateHz(), juce::dontSendNotification);
    vecKnobs[0].slider.onValueChange = [this] { viz.setVecUpdateHz ((float) vecKnobs[0].slider.getValue()); };

    vecKnobs[1].setCaption ("Range");
    vecKnobs[1].slider.setRange (0.25, 4.0, 0.05);
    vecKnobs[1].slider.setTextValueSuffix ("x");
    vecKnobs[1].slider.setValue (viz.getVecRange(), juce::dontSendNotification);
    vecKnobs[1].slider.onValueChange = [this] { viz.setVecRange ((float) vecKnobs[1].slider.getValue()); };

    vecKnobs[2].setCaption ("Samples");
    vecKnobs[2].slider.setRange (256.0, 8192.0, 1.0);
    vecKnobs[2].slider.setValue (viz.getVecSampleCount(), juce::dontSendNotification);
    vecKnobs[2].slider.onValueChange = [this] { viz.setVecSampleCount ((int) vecKnobs[2].slider.getValue()); };

    for (auto& knob : oscKnobs)  addChildComponent (knob); // hidden until showKnobsForCurrentMode() reveals the right set
    for (auto& knob : specKnobs) addChildComponent (knob);
    for (auto& knob : vecKnobs)  addChildComponent (knob);
}

void VisualizerNodeComponent::showKnobsForCurrentMode()
{
    const auto mode = viz.getDisplayMode();

    for (auto& knob : oscKnobs)  knob.setVisible (mode == gallium::VisualizerNode::DisplayMode::oscilloscope);
    for (auto& knob : specKnobs) knob.setVisible (mode == gallium::VisualizerNode::DisplayMode::spectrum);
    for (auto& knob : vecKnobs)  knob.setVisible (mode == gallium::VisualizerNode::DisplayMode::vectorscope);
}

int VisualizerNodeComponent::getExtraContentHeight() const
{
    return 6 + 22 + 4 + 62 + 4 + 140 + 6; // margin + tabs + gap + knob row + gap + default display height + margin
}

void VisualizerNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (6, 6);

    modeTabs.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);

    auto knobRow = area.removeFromTop (62);
    KnobControl* activeKnobs = nullptr;
    switch (viz.getDisplayMode())
    {
        case gallium::VisualizerNode::DisplayMode::oscilloscope: activeKnobs = oscKnobs;  break;
        case gallium::VisualizerNode::DisplayMode::spectrum:     activeKnobs = specKnobs; break;
        case gallium::VisualizerNode::DisplayMode::vectorscope:  activeKnobs = vecKnobs;  break;
    }
    if (activeKnobs != nullptr)
    {
        const int knobWidth = knobRow.getWidth() / 3;
        for (int i = 0; i < 3; ++i)
            activeKnobs[i].setBounds (knobRow.removeFromLeft (knobWidth).reduced (2, 0));
    }

    area.removeFromTop (4);
    display.setBounds (area);

    const int gripSize = 14;
    resizeGrip.setBounds (getWidth() - gripSize, getHeight() - gripSize, gripSize, gripSize);
}

// ------------------------------------------------------------------------
// DisplayPanel
// ------------------------------------------------------------------------

VisualizerNodeComponent::DisplayPanel::DisplayPanel (gallium::VisualizerNode& nodeToDisplay)
    : node (nodeToDisplay)
{
    for (auto& v : currentSpectrumDb)
        v = -120.0f; // an inaudibly-quiet floor, well below any dB range in use

    startTimerHz (120); // matches the highest possible "Update" knob value across all three modes -- the throttling logic in timerCallback() can never actually achieve a faster refresh than this native tick rate, whatever a mode's own knob asks for
}

VisualizerNodeComponent::DisplayPanel::~DisplayPanel()
{
    stopTimer();
}

void VisualizerNodeComponent::DisplayPanel::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    const double now = juce::Time::getMillisecondCounterHiRes();

    float updateHz = 60.0f;
    switch (node.getDisplayMode())
    {
        case gallium::VisualizerNode::DisplayMode::oscilloscope: updateHz = node.getOscUpdateHz(); break;
        case gallium::VisualizerNode::DisplayMode::spectrum:     updateHz = node.getSpecUpdateHz(); break;
        case gallium::VisualizerNode::DisplayMode::vectorscope:  updateHz = node.getVecUpdateHz(); break;
    }

    const double intervalMs = 1000.0 / (double) juce::jmax (1.0f, updateHz);
    if (now - lastUpdateMs < intervalMs)
        return;

    lastUpdateMs = now;

    if (node.getDisplayMode() == gallium::VisualizerNode::DisplayMode::spectrum)
        updateSpectrum();

    repaint();
}

void VisualizerNodeComponent::DisplayPanel::paint (juce::Graphics& g)
{
    const float corner = juce::jmin (gallium::skin::get().shape.fieldCorner, 6.0f);
    gallium::skin::drawDisplayBackground (g, getLocalBounds().toFloat(), corner);

    switch (node.getDisplayMode())
    {
        case gallium::VisualizerNode::DisplayMode::oscilloscope: paintOscilloscope (g); break;
        case gallium::VisualizerNode::DisplayMode::spectrum:     paintSpectrum (g);     break;
        case gallium::VisualizerNode::DisplayMode::vectorscope:  paintVectorscope (g);  break;
    }

    gallium::skin::drawDisplayBorder (g, getLocalBounds().toFloat(), corner);
}

void VisualizerNodeComponent::DisplayPanel::paintOscilloscope (juce::Graphics& g)
{
    const double sr = node.getSampleRate();
    if (sr <= 0.0)
        return;

    const float windowMs = node.getOscWindowMs();
    const int wanted = juce::jlimit (2, captureSize, (int) (windowMs * 0.001 * sr));
    const int n = node.readLatest (leftBuffer, rightBuffer, wanted);
    if (n < 2)
        return;

    // A visual gain in dB, not a measurement -- see VisualizerNode::setOscDbRangeGain()'s own comment.
    const float gainDb = node.getOscDbRangeGain();
    const float gain = std::pow (10.0f, gainDb / 20.0f);

    auto full = getLocalBounds().toFloat();
    constexpr float leftMargin = 30.0f;
    constexpr float bottomMargin = 13.0f;

    auto plot = full;
    plot.removeFromLeft (leftMargin);
    plot.removeFromBottom (bottomMargin);

    g.setFont (juce::Font (9.0f));

    // Y-axis: dBFS gridlines, symmetric about zero, 6dB apart. The edge of
    // the +/-45% plotted range always represents (-gainDb) dBFS: 0dB gain
    // means the edge is 0dBFS/full-scale, +20dB gain "zooms in" so the
    // edge instead represents a quieter -20dBFS raw signal -- see
    // VisualizerNode::setOscDbRangeGain()'s own comment. Labelling the
    // TRUE raw signal level this way, rather than a fixed scale, is what
    // keeps the axis accurate regardless of how much visual gain is
    // currently dialed in -- verified numerically against the actual
    // gain/clamp math paint() below uses before being written here.
    const float topEdgeDbfs = -gainDb;
    constexpr float tickStepDb = 6.0f;
    constexpr int numStepsPerSide = 4; // the edge itself, plus 4 steps inward

    for (int i = 0; i <= numStepsPerSide; ++i)
    {
        const float dbBelowEdge = tickStepDb * (float) i;
        const float fraction = std::pow (10.0f, -dbBelowEdge / 20.0f);
        const juce::String label = juce::String ((int) std::round (topEdgeDbfs - dbBelowEdge)) + "dB";

        const float yTop = plot.getCentreY() - fraction * plot.getHeight() * 0.45f;
        g.setColour (i == 0 ? strongGrid() : gridColour());
        g.drawHorizontalLine ((int) yTop, plot.getX(), plot.getRight());
        g.setColour (axisText());
        g.drawText (label, juce::Rectangle<float> (0.0f, yTop - 6.0f, leftMargin - 3.0f, 12.0f), juce::Justification::centredRight);

        if (i > 0)
        {
            const float yBottom = plot.getCentreY() + fraction * plot.getHeight() * 0.45f;
            g.setColour (gridColour());
            g.drawHorizontalLine ((int) yBottom, plot.getX(), plot.getRight());
            g.setColour (axisText());
            g.drawText (label, juce::Rectangle<float> (0.0f, yBottom - 6.0f, leftMargin - 3.0f, 12.0f), juce::Justification::centredRight);
        }
    }

    // The zero-crossing itself, unlabelled -- dB has no finite value there.
    g.setColour (strongGrid());
    g.drawHorizontalLine ((int) plot.getCentreY(), plot.getX(), plot.getRight());

    // X-axis: elapsed time across the current Window, evenly divided --
    // sample i's true elapsed time is i/sampleRate, so the right edge
    // (the most recent sample read) lands within one sample period of
    // exactly windowMs, the window this axis is labelled against.
    constexpr int numTimeDivisions = 4;
    for (int i = 0; i <= numTimeDivisions; ++i)
    {
        const float t = (float) i / (float) numTimeDivisions;
        const float x = plot.getX() + t * plot.getWidth();
        const float timeMs = t * windowMs;
        const juce::String label = (windowMs < 20.0f) ? juce::String (timeMs, 1) : juce::String ((int) std::round (timeMs));

        if (i > 0 && i < numTimeDivisions)
        {
            g.setColour (gridColour());
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        }

        g.setColour (axisText());
        g.drawText (label + "ms", juce::Rectangle<float> (x - 18.0f, plot.getBottom() + 1.0f, 36.0f, bottomMargin - 1.0f), juce::Justification::centred);
    }

    auto drawChannel = [&] (const float* data, juce::Colour colour)
    {
        juce::Path path;
        for (int i = 0; i < n; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (n - 1);
            const float scaled = juce::jlimit (-1.0f, 1.0f, data[i] * gain);
            const float y = plot.getCentreY() - scaled * plot.getHeight() * 0.45f;

            if (i == 0)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
        }
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (1.5f));
    };

    drawChannel (leftBuffer, gallium::skin::get().colours.traceAlt); // Left
    drawChannel (rightBuffer, gallium::skin::get().colours.trace);   // Right
}

void VisualizerNodeComponent::DisplayPanel::paintVectorscope (juce::Graphics& g)
{
    const int wanted = juce::jlimit (1, captureSize, node.getVecSampleCount());
    const int n = node.readLatest (leftBuffer, rightBuffer, wanted);
    if (n < 1)
        return;

    const auto bounds = getLocalBounds().toFloat();
    const auto centre = bounds.getCentre();
    const float rangeScale = juce::jmax (0.01f, node.getVecRange());
    const float baseRadius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.45f;
    const float scale = baseRadius * rangeScale;
    constexpr float invSqrt2 = 0.70710678f;

    g.setFont (juce::Font (9.0f));

    // Cartesian tick marks on both axes -- Side (X) and Mid (Y) -- at
    // +/-0.5 and +/-1.0 of the un-zoomed radius. Each tick's actual
    // mid/side value is (fraction / rangeScale): "Range" is a plain linear
    // zoom (not dB, unlike the other two modes' own gain knobs -- see
    // VisualizerNode::setVecRange()'s own comment), so at rangeScale=1
    // the outer tick genuinely is 1.0, at rangeScale=2 (zoomed in 2x) that
    // same pixel position instead represents 0.5, and so on -- verified
    // against the same scale factor the plotted points below actually use
    // before being written here.
    for (float fraction : { -1.0f, -0.5f, 0.5f, 1.0f })
    {
        const float offset = baseRadius * fraction;
        const juce::String label = juce::String (fraction / rangeScale, 2);

        const float x = centre.x + offset;
        const float y = centre.y - offset; // Mid increases upward on screen

        g.setColour (gridColour());
        g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());
        g.drawHorizontalLine ((int) y, bounds.getX(), bounds.getRight());

        g.setColour (axisText());
        // Side (X) ticks along the bottom edge; Mid (Y) ticks along the left edge.
        g.drawText (label, juce::Rectangle<float> (x - 18.0f, bounds.getBottom() - 11.0f, 36.0f, 11.0f), juce::Justification::centred);
        g.drawText (label, juce::Rectangle<float> (bounds.getX() + 1.0f, y - 5.5f, 30.0f, 11.0f), juce::Justification::centredLeft);
    }

    // The zero-crossing crosshair, drawn on top of the tick grid so it
    // reads as the primary reference.
    g.setColour (strongGrid());
    g.drawVerticalLine ((int) centre.x, bounds.getY(), bounds.getBottom());
    g.drawHorizontalLine ((int) centre.y, bounds.getX(), bounds.getRight());

    // Rotated 45 degrees (mid/side rather than plain Left/Right X-Y) so
    // mono content -- Left equals Right -- reads as a vertical line, the
    // conventional "goniometer" orientation most stereo scopes use.
    g.setColour (gallium::skin::get().colours.traceVector.withMultipliedAlpha (0.55f));
    for (int i = 0; i < n; ++i)
    {
        const float mid = (leftBuffer[i] + rightBuffer[i]) * invSqrt2;
        const float side = (rightBuffer[i] - leftBuffer[i]) * invSqrt2;
        const float x = centre.x + side * scale;
        const float y = centre.y - mid * scale;
        g.fillEllipse (x - 1.0f, y - 1.0f, 2.0f, 2.0f);
    }
}

void VisualizerNodeComponent::DisplayPanel::updateSpectrum()
{
    const int fftWindowSize = juce::jlimit (64, captureSize, node.getSpecResolution());
    const int n = node.readLatest (leftBuffer, rightBuffer, fftWindowSize);
    if (n < fftWindowSize)
        return; // not enough history yet -- e.g. right after the plugin loads

    const double sr = node.getSampleRate();
    if (sr <= 0.0)
        return;

    // Mono mix, windowed once here rather than separately per output point
    // below -- the window only depends on the sample index, not the
    // frequency being queried.
    for (int i = 0; i < fftWindowSize; ++i)
    {
        const float hann = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftWindowSize - 1));
        windowedScratch[i] = 0.5f * (leftBuffer[i] + rightBuffer[i]) * hann;
    }

    const float nyquist = (float) (sr * 0.5);
    const float maxFreq = juce::jmax (minFreqHz * 2.0f, nyquist);

    for (int p = 0; p < maxSpectrumPoints; ++p)
    {
        // p=0 -> lowest frequency, last point -> highest -- log-spaced so
        // the perceptually-crowded low end isn't squeezed into a sliver.
        const float t = (float) p / (float) (maxSpectrumPoints - 1);
        const float freq = minFreqHz * std::pow (maxFreq / minFreqHz, t);

        // Direct windowed-DFT magnitude at exactly this one frequency --
        // see this class's own doc comment for why this instead of
        // juce::dsp::FFT plus a bin-to-point remap.
        double real = 0.0;
        double imag = 0.0;
        const double phaseStep = 2.0 * juce::MathConstants<double>::pi * (double) freq / sr;

        for (int i = 0; i < fftWindowSize; ++i)
        {
            const double phase = phaseStep * (double) i;
            real += (double) windowedScratch[i] * std::cos (phase);
            imag -= (double) windowedScratch[i] * std::sin (phase);
        }

        const float magnitude = (float) (std::sqrt (real * real + imag * imag) / (double) fftWindowSize);
        const float magnitudeDb = 20.0f * std::log10 (juce::jmax (magnitude, 1.0e-6f));

        // Fast attack, slow release: jump up to a louder reading
        // immediately, but only fall a few dB per update when the signal
        // gets quieter -- what gives a real analyzer's curve its
        // recognisable smooth "breathing" look instead of jittering.
        currentSpectrumDb[p] = juce::jmax (currentSpectrumDb[p] - 3.0f, magnitudeDb);
    }
}

void VisualizerNodeComponent::DisplayPanel::paintSpectrum (juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();
    const float dbRange = juce::jmax (1.0f, node.getSpecDbRange());

    const double sr = node.getSampleRate();
    const float nyquist = (float) (sr * 0.5);
    const float maxFreq = juce::jmax (minFreqHz * 2.0f, nyquist);
    const float logSpan = std::log (maxFreq / minFreqHz);

    constexpr float leftMargin = 26.0f;
    constexpr float bottomMargin = 12.0f;

    auto plot = full;
    plot.removeFromLeft (leftMargin);
    plot.removeFromBottom (bottomMargin);

    auto dbToY = [&] (float db) -> float
    {
        const float t = juce::jlimit (0.0f, 1.0f, (db + dbRange) / dbRange); // 0dB at top, -dbRange at bottom
        return plot.getBottom() - t * plot.getHeight();
    };

    auto freqToX = [&] (float freq) -> float
    {
        const float t = juce::jlimit (0.0f, 1.0f, std::log (freq / minFreqHz) / logSpan);
        return plot.getX() + t * plot.getWidth();
    };

    g.setFont (juce::Font (9.0f));

    // Y-axis: dB gridlines evenly spaced from 0 at the top to -dbRange at
    // the bottom, in 4 divisions -- the exact step always matches
    // whatever the current dB Range knob says, rather than a fixed dB
    // step that could drift out of sync with it.
    constexpr int numDbDivisions = 4;
    for (int i = 0; i <= numDbDivisions; ++i)
    {
        const float db = -dbRange * (float) i / (float) numDbDivisions;
        const float y = dbToY (db);

        if (i > 0) // top edge (0dB) already framed by the panel's own border
        {
            g.setColour (gridColour());
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        }

        g.setColour (axisText());
        g.drawText (juce::String ((int) std::round (db)) + "dB",
                     juce::Rectangle<float> (0.0f, y - 6.0f, leftMargin - 3.0f, 12.0f),
                     juce::Justification::centredRight);
    }

    // X-axis: a handful of standard reference frequencies, log-spaced to
    // match the curve itself, so a gridline always lands exactly where
    // that labelled frequency actually falls on the curve.
    struct FreqLabel { float freq; const char* text; };
    constexpr FreqLabel freqLabels[] = { { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } };

    for (auto& label : freqLabels)
    {
        if (label.freq > maxFreq)
            continue;

        const float x = freqToX (label.freq);
        g.setColour (gridColour());
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (axisText());
        g.drawText (label.text, juce::Rectangle<float> (x - 16.0f, plot.getBottom() + 1.0f, 32.0f, bottomMargin - 1.0f), juce::Justification::centred);
    }

    juce::Path curve;
    juce::Path fill;

    for (int p = 0; p < maxSpectrumPoints; ++p)
    {
        const float t = (float) p / (float) (maxSpectrumPoints - 1);
        const float x = plot.getX() + t * plot.getWidth();
        const float y = dbToY (currentSpectrumDb[p]);

        if (p == 0)
        {
            curve.startNewSubPath (x, y);
            fill.startNewSubPath (x, plot.getBottom());
            fill.lineTo (x, y);
        }
        else
        {
            curve.lineTo (x, y);
            fill.lineTo (x, y);
        }
    }

    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.closeSubPath();

    const auto trace = gallium::skin::get().colours.trace;
    g.setGradientFill (juce::ColourGradient (trace.withMultipliedAlpha (0.35f), 0.0f, plot.getY(),
                                             trace.withMultipliedAlpha (0.05f), 0.0f, plot.getBottom(), false));
    g.fillPath (fill);

    g.setColour (trace);
    g.strokePath (curve, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// ------------------------------------------------------------------------
// ResizeGrip
// ------------------------------------------------------------------------

void VisualizerNodeComponent::ResizeGrip::paint (juce::Graphics& g)
{
    g.setColour (gallium::skin::get().colours.textDim);
    const auto b = getLocalBounds().toFloat();

    // A triangle of dots, like the window's own resize corner.
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j <= i; ++j)
            g.fillEllipse (b.getRight() - 4.6f - (float) j * 4.0f, b.getBottom() - 4.6f - (float) (i - j) * 4.0f, 2.2f, 2.2f);
}

// The drag is measured in the node's own coordinates, which stay put while
// it resizes (this grip moves with its corner), so the corner follows the
// mouse whatever the canvas zoom and interface size.
void VisualizerNodeComponent::ResizeGrip::mouseDown (const juce::MouseEvent& e)
{
    if (auto* owner = getParentComponent())
    {
        dragStart = owner->getLocalPoint (nullptr, e.getScreenPosition());
        startWidth = owner->getWidth();
        startHeight = owner->getHeight();
    }
}

void VisualizerNodeComponent::ResizeGrip::mouseDrag (const juce::MouseEvent& e)
{
    auto* owner = getParentComponent();
    if (owner == nullptr)
        return;

    const auto delta = owner->getLocalPoint (nullptr, e.getScreenPosition()) - dragStart;

    if (onResize)
        onResize (startWidth + delta.x, startHeight + delta.y);
}

} // namespace gallium::editor
