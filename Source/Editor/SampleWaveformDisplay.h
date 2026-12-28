#pragma once

#include <JuceHeader.h>
#include "../Nodes/SamplerNode.h"
#include "MacroLinkableSlider.h"

#include <vector>

namespace gallium::editor
{

/**
    A small inline waveform view, live on the Sampler node itself --
    shows the loaded file's own shape, with two vertical lines marking
    Start/End and the region outside them dimmed, so cropping a sample
    is something you can *see*, not just numbers on a slider. See
    Editor/FilterResponseGraph.h for the established pattern this
    follows closely (a small inline graph, polled on a Timer, only
    actually rebuilding/repainting when something's changed since the
    last tick).

    Two genuinely different costs, handled differently on purpose:

    - **The waveform's own shape** (a min/max pair per pixel column,
      computed by scanning every frame of the file at least once) is
      expensive for a long file and doesn't change unless a *different*
      file loads -- cached, and only ever rebuilt when the owning
      SamplerNodeComponent calls refreshSample() after a successful
      SamplerNode::loadFile(), never from paint() or the Timer below.
    - **Start/End's own current values** are two floats, trivially cheap
      to re-read every tick -- reads them from the *sliders* passed in,
      not SamplerNode's InputPorts directly, for the exact reason
      FilterResponseGraph reads through its own cutoff/resonance
      sliders: MacroLinkableSlider already keeps its own displayed value
      live-tracking an attached macro (see its own class comment), so
      this draws correctly while a macro is sweeping either one, for
      free, by reusing that instead of duplicating it.

    The two markers can also be dragged here, as a second way to set
    Start and End alongside the sliders. A marker drag goes through its
    slider (MacroLinkableSlider::externalDragTo()), so it behaves exactly
    like dragging that slider: it sets the value; while a macro drives
    that input it slides the macro's range (shown here as a band in the
    macro's colour, with the marker in that colour too); an armed macro
    is claimed by the drag; and a marker whose input is driven by a cable
    or MIDI can't be grabbed, just as its slider is disabled. Only the
    area right around a marker takes the mouse (hitTest()), so dragging
    anywhere else on the waveform still moves the node -- except while the
    sample plays, when pressing anywhere else grabs the playhead (below).

    While the sample plays, a playhead for each voice playing it (Play, a
    MIDI note, each Poly voice) moves across the waveform, polled from
    SamplerNode::playheads. Grabbing one (or pressing anywhere on the
    waveform but a marker, since a moving line is hard to catch) jumps
    there and holds every voice where it is,
    silently (SamplerNode::holdPlayheads()); dragging moves them all
    (seekPlayheads()), within Start - End; letting go carries on playing
    from there.
*/
class SampleWaveformDisplay : public juce::Component,
                               public juce::SettableTooltipClient,
                               private juce::Timer
{
public:
    SampleWaveformDisplay (gallium::SamplerNode& samplerNode,
                            MacroLinkableSlider& startSliderToUse,
                            MacroLinkableSlider& endSliderToUse);
    ~SampleWaveformDisplay() override;

    /** Call after SamplerNode::loadFile() -- successful or not; either
        way this re-reads SamplerNode::getCurrentSample() and rebuilds
        the cached waveform shape (or clears it, if nothing's loaded). */
    void refreshSample();

    void paint (juce::Graphics& g) override;
    void resized() override;

    bool hitTest (int x, int y) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    // `both`: the markers sit on top of each other; the drag's direction picks one.
    enum class Marker { none, start, end, both, playhead };

    void timerCallback() override;
    void rebuildSummary();

    float xFor (double value) const;
    Marker markerAt (float x) const;
    MacroLinkableSlider& sliderFor (Marker m) { return m == Marker::start ? startSlider : endSlider; }

    /** Reads the sampler's playheads into `playheads`; true if any changed enough to redraw. */
    bool updatePlayheads();
    float playheadValueAt (float x) const; // file fraction for an x, kept within Start - End
    float distanceToPlayhead (float x) const; // px to the nearest playhead (huge when none)

    gallium::SamplerNode& sampler;
    MacroLinkableSlider& startSlider;
    MacroLinkableSlider& endSlider;

    Marker hovered = Marker::none;
    Marker dragging = Marker::none;
    bool dragStarted = false;   // past the small threshold that separates a drag from a click
    float dragDownX = 0.0f;

    // Where each playing voice is (file fraction), as last drawn in full; empty when nothing plays.
    // Only updated alongside a full repaint -- see updatePlayheads().
    std::vector<float> playheads;
    float heldPlayheadValue = 0.0f; // where a grabbed playhead is drawn while dragged
    int timerRate = 0;

    const void* summaryOf = nullptr; // the sample it's a picture of: a recording can be made again at any time

    // One {min, max} pair per horizontal pixel column, at whatever
    // width rebuildSummary() last actually ran for -- see
    // rebuildSummary()'s own comment. Empty whenever nothing's loaded.
    std::vector<std::pair<float, float>> summary;

    // What the crop lines were last actually drawn from -- timerCallback()
    // only repaints when either has changed since the last tick (an
    // epsilon comparison, same reasoning as FilterResponseGraph's own).
    // Start at an impossible sentinel so the very first tick always
    // repaints regardless of Start/End's real starting values.
    float lastDrawnStart = -1.0f;
    float lastDrawnEnd = -1.0f;
};

} // namespace gallium::editor
