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
    // No piece is longer than this: GraphEngine cuts a block at least this often.
    static constexpr int longestPiece = 64;

    int numSamples = 0;
    juce::uint64 blockIndex = 0; // counts up once per piece -- lets a VoiceGroup do its per-piece work once
    double sampleRate = 44100.0;

    const MidiState* midi = nullptr;

    // This block's MIDI events, exactly as the host sent them -- what each
    // MIDI In node filters (channel, note range, transpose) into its own
    // MidiState. `midi` above is the whole, unfiltered stream, still read
    // by inputs set to a "midi:..." value in the text view.
    const juce::MidiBuffer* midiEvents = nullptr;
    const TransportState* transport = nullptr;

    // Where a MIDI In says which keys were pressed on it by hand (MidiInNode::press()),
    // in the first piece of each block. nullptr where that isn't heard: while the host
    // renders to a file, and in a graph that's played on its own (Resample.h).
    juce::MidiBuffer* playedByHand = nullptr;

    // Raw host buffers, for nodes that need to talk to the DAW directly
    // (AudioInputNode reads hostInput, AudioOutputNode writes hostOutput).
    // Either may be null (e.g. hostInput when the host has no input bus
    // enabled for this track).
    juce::AudioBuffer<float>* hostInput = nullptr;
    juce::AudioBuffer<float>* hostOutput = nullptr;

    // For the editor's cable meters (OutputPort::level), worked out once per
    // piece by GraphEngine rather than by every node that meters: the time
    // stamp, how much a held peak decays over this piece, and whether this
    // is the last piece of the host's block (display-only checks run then).
    juce::uint32 meterTimeMs = 0;
    float meterDecay = 1.0f;
    bool firstPieceOfBlock = true;   // settings copied from the editor only need picking up once a block
    // True when this piece starts on GraphEngine's control grid (a multiple
    // of controlInterval samples since prepare()), not just where the host's
    // block happened to start: anything decided once per piece that would
    // change the sound (freeing a finished voice) waits for one of these, so
    // it happens at the same moment whatever block size the host uses.
    bool startsOnGrid = true;
    bool lastPieceOfBlock = true;
};


} // namespace gallium
