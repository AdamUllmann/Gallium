#pragma once

#include <JuceHeader.h>

namespace gallium::editor
{

/** The picture on an Oscillator's button for a waveform, by its number
    (OscillatorNode::Waveform). A drawn one is as uneven as something drawn by hand,
    and a wavetable is waves standing one behind another, as WavetableView shows it. */
void drawWaveIcon (juce::Graphics& g, int waveform, juce::Rectangle<float> area, juce::Colour colour);

} // namespace gallium::editor
