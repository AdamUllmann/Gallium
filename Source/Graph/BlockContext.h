#pragma once

#include <JuceHeader.h>

namespace gallium
{

class MidiState;
struct TransportState;

/**
    Everything a Node needs to process one block, gathered in one place so
    Node subclasses don't each need to know how to reach the host, MIDI
    state, or transport info independently.

    Constructed fresh by GraphEngine::process() every block and handed by
    const reference down through the RenderSequence -- never stored.
*/
struct BlockContext
{
    int numSamples = 0;
    double sampleRate = 44100.0;

    const MidiState* midi = nullptr;
    const TransportState* transport = nullptr;

    // Raw host buffers, for nodes that need to talk to the DAW directly
    // (AudioInputNode reads hostInput, AudioOutputNode writes hostOutput).
    // Either may be null (e.g. hostInput when the host has no input bus
    // enabled for this track).
    juce::AudioBuffer<float>* hostInput = nullptr;
    juce::AudioBuffer<float>* hostOutput = nullptr;
};

} // namespace gallium
