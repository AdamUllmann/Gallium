#pragma once

#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "../Nodes/VisualizerNode.h"

#include <functional>

namespace gallium::editor
{

/**
    Tabs to pick oscilloscope / spectrum / vectorscope (reusing
    SegmentedModeToggle, the same "lit up text" switch the tempo-sync
    nodes use), three knobs specific to whichever mode is currently
    selected, a display panel that draws it, and a resize grip in the
    bottom-right corner -- this is the one node type in Gallium that's
    user-resizable (see NodeComponent::setEditorSize()).

    All the actual signal analysis -- reading the ring buffer, running the
    direct-frequency-query DFT the spectrum analyzer uses (see
    DisplayPanel's own comment for why that instead of juce::dsp::FFT),
    building the smoothed spectrum curve -- happens here, on the message
    thread, on a Timer. VisualizerNode::process() itself never does more
    than write samples into a ring buffer; none of this is real-time-thread
    work.
*/
class VisualizerNodeComponent : public NodeComponent
{
public:
    explicit VisualizerNodeComponent (gallium::VisualizerNode& visualizerNode);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    /** A small rotary slider with a caption above it and a value readout below -- the reusable shape all nine per-mode knobs share. */
    class KnobControl : public juce::Component
    {
    public:
        KnobControl();

        void setCaption (const juce::String& text);

        juce::Label captionLabel;
        juce::Slider slider;

    private:
        void resized() override;
    };

    /**
        Draws whichever of the three modes is currently selected, reading
        fresh samples from VisualizerNode's ring buffer each time, at
        whichever update rate the currently-active mode's own "Update"
        knob asks for.

        The spectrum analyzer deliberately does not use juce::dsp::FFT.
        Instead, for each of a fixed set of log-spaced target frequencies
        -- one per displayed point, spanning 20Hz to Nyquist -- it directly
        computes the windowed DFT magnitude at exactly that one frequency:
        a plain O(windowSize) sum per point, using only sin/cos, no
        complex-number handling needed at all. Cheap enough at this update
        rate (a handful of times a second, not per-audio-block) that the
        simplicity and certainty of hand-verified basic trigonometry won a
        considered tradeoff against a library FFT call whose exact
        buffer-layout contract would otherwise need to be gotten exactly
        right without a compiler in the loop to check against.

        This is a live analyzer curve -- magnitude now, across frequency
        -- not a scrolling time/frequency waterfall: there's no accumulated
        history at all, just one smoothed value per displayed frequency,
        recomputed (with a fast-attack/slow-release decay, so it doesn't
        visually jitter) every time the "Update" knob's interval elapses.
    */
    class DisplayPanel : public juce::Component,
                          private juce::Timer
    {
    public:
        explicit DisplayPanel (gallium::VisualizerNode& nodeToDisplay);
        ~DisplayPanel() override;

        void paint (juce::Graphics& g) override;

        /** Called whenever the active tab changes, so the next tick updates immediately instead of waiting out whatever was left of the old mode's interval. */
        void resetUpdateTiming() noexcept { lastUpdateMs = 0.0; }

    private:
        void timerCallback() override;

        void paintOscilloscope (juce::Graphics& g);
        void paintSpectrum (juce::Graphics& g);
        void paintVectorscope (juce::Graphics& g);

        void updateSpectrum();

        gallium::VisualizerNode& node;

        // Big enough for the largest oscilloscope window (100ms even at a
        // high 192kHz sample rate) and the largest spectrum resolution
        // (4096), matching VisualizerNode's own ring buffer size.
        static constexpr int captureSize = 1 << 15;
        float leftBuffer[captureSize] = {};
        float rightBuffer[captureSize] = {};
        float windowedScratch[captureSize] = {}; // spectrum analysis only -- windowed mono mix, reused each update

        // Kept modest (rather than, say, 160+) specifically because the
        // direct-DFT cost below is O(resolution * points) -- at the
        // largest resolution (4096) and this many points, a worst-case
        // Update rate still costs well under half of one CPU core; a
        // meaningfully larger point count would push that further than
        // seems like a good tradeoff for a smoother-looking curve.
        static constexpr int maxSpectrumPoints = 100;
        static constexpr float minFreqHz = 20.0f;
        // Raw dB magnitude per displayed frequency point, smoothed/decayed
        // over time -- kept in real dB (not pre-normalised to 0..1) so
        // changing the "dB Range" knob doesn't retroactively distort
        // already-decaying values.
        float currentSpectrumDb[maxSpectrumPoints];

        double lastUpdateMs = 0.0;
    };

    /** A small diagonal-lines grip in the bottom-right corner; dragging it resizes the whole node via NodeComponent::setEditorSize(). */
    class ResizeGrip : public juce::Component
    {
    public:
        std::function<void (int newWidth, int newHeight)> onResize;

        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& e) override;
        void mouseDrag (const juce::MouseEvent& e) override;

    private:
        juce::Point<int> dragStartScreenPos;
        int startWidth = 0;
        int startHeight = 0;
    };

    void setUpKnobRow();
    void showKnobsForCurrentMode();

    gallium::VisualizerNode& viz;
    SegmentedModeToggle modeTabs { "Scope", "Spectrum", "Vector" };

    // Index [0..2] within each mode's own row is always Update first, then
    // two mode-specific controls, in the order the node's own doc comment
    // lists them (Window/dB Range for Scope; Resolution/dB Range for
    // Spectrum; Range/Sample Count for Vector).
    KnobControl oscKnobs[3];
    KnobControl specKnobs[3];
    KnobControl vecKnobs[3];

    DisplayPanel display;
    ResizeGrip resizeGrip;
};

} // namespace gallium::editor
