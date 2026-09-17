#pragma once

#include <JuceHeader.h>
#include "../Nodes/SamplerNode.h"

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

    Purely a display -- setInterceptsMouseClicks(false, false), same as
    FilterResponseGraph; the actual crop control is the two sliders
    SamplerNodeComponent owns and lays out alongside this.
*/
class SampleWaveformDisplay : public juce::Component,
                               private juce::Timer
{
public:
    SampleWaveformDisplay (gallium::SamplerNode& samplerNode,
                            juce::Slider& startSliderToRead,
                            juce::Slider& endSliderToRead);
    ~SampleWaveformDisplay() override;

    /** Call after SamplerNode::loadFile() -- successful or not; either
        way this re-reads SamplerNode::getCurrentSample() and rebuilds
        the cached waveform shape (or clears it, if nothing's loaded). */
    void refreshSample();

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void rebuildSummary();

    gallium::SamplerNode& sampler;
    juce::Slider& startSlider;
    juce::Slider& endSlider;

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
