#pragma once

#include "UnisonPicture.h"
#include "WarpPicture.h"
#include "../Nodes/OscillatorNode.h"

#include <JuceHeader.h>
#include <functional>
#include <vector>

namespace gallium::editor
{

/**
    Drawing a wavetable, the same wherever there is one: on the node, in the
    browser's list, in the editor.

    In 3D its waves stand one behind the other, the first at the front, each
    hiding what's behind it. A picture is small, so of a table with many only
    some are drawn. Between them goes what WT Blend makes of the way from one
    to the next: at 100% they're one surface, and as it's turned down that
    fades and gathers around the waves themselves, until they're all there is.
*/
namespace wavepicture
{
    /** `waves` is `count` waves of Wavetable::waveSize samples; `blend` is WT Blend; `warps` is what they're played through. */
    void drawStack (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float blend, float strength = 1.0f, const WarpPicture& warps = {});

    /** The wave at `at` (3.25: a quarter of the way from the fourth to the fifth) where it stands among them, lit. */
    void drawInStack (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float at, const WarpPicture& warps = {});

    /** One of Unison's other copies, where it stands: only a line. */
    void drawGhostInStack (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float at, juce::Colour colour, const WarpPicture& warps = {});

    /** The wave at `at` as `points` numbers. */
    std::vector<float> lineOf (const float* waves, int count, float at, int points);

    /** The wave at `at` by itself: as a line across `area`, and drawn. */
    juce::Path pathAlone (const float* waves, int count, juce::Rectangle<float> area, float at);
    void drawAlone (juce::Graphics& g, const float* waves, int count, juce::Rectangle<float> area, float at, juce::Colour colour, float thickness = 1.4f);
}

/**
    An Oscillator's wavetable, on its node: every wave in 3D, with the one
    that's playing lit up. (That one by itself is the picture every Oscillator
    has, WavePreview.) Dragging up and down goes through them, and a click
    opens the editor.

    It follows WT Position as it plays: with WT Blend up, the lit wave glides
    over the surface they make, and without it, it steps from one to the next.
*/
class WavetableView : public juce::Component,
                      public juce::SettableTooltipClient,
                      private juce::Timer
{
public:
    explicit WavetableView (gallium::OscillatorNode& node);
    ~WavetableView() override;

    std::function<void()> onEdit; // it was clicked
    std::function<void()> onFind; // it was, and its file is missing
    /** It's being dragged: WT Position should be this. */
    std::function<void (float)> onDrag;

    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    /** Shows what's changed now, rather than a moment later. */
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    bool canDrag() const;
    juce::Rectangle<float> pictureArea() const { return getLocalBounds().toFloat().reduced (7.0f, 5.0f); }

    /** What doesn't move: drawn once, and kept. */
    struct Still : juce::Component
    {
        explicit Still (WavetableView& v) : view (v) { setInterceptsMouseClicks (false, false); setBufferedToImage (true); }
        void paint (juce::Graphics& g) override;
        WavetableView& view;
    };
    struct Moving : juce::Component
    {
        explicit Moving (WavetableView& v) : view (v) { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override;
        WavetableView& view;
    };

    gallium::OscillatorNode& osc;
    std::shared_ptr<const gallium::Wavetable> table; // what it's showing
    float at = -1.0f, blend = -1.0f, dragFrom = 0.0f;
    WarpPicture warps;
    bool justWarped = false;
    UnisonPicture unison;
    bool missing = false, pressed = false;
    Still still { *this };
    Moving moving { *this };
};

} // namespace gallium::editor
