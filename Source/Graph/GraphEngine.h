#pragma once

#include "MidiState.h"
#include "NodeGraph.h"
#include "RenderSequence.h"
#include "TransportState.h"

#include <memory>

namespace gallium
{

/**
    Bridges the message-thread NodeGraph model to the audio thread.

    rebuild() compiles a fresh RenderSequence and publishes it; process()
    runs one block through whatever sequence is currently published. The two
    are synchronised with a juce::SpinLock held only long enough to swap a
    shared_ptr -- rebuilds happen rarely (a structural graph edit, not a knob
    move, since knob values are atomics read straight off the live nodes),
    so a brief lock here is a perfectly reasonable trade against the
    complexity of a fully lock-free structure. This is the same "publish an
    immutable snapshot, swap it under a short lock" pattern JUCE's own
    AudioProcessorGraph uses internally.
*/
class GraphEngine : private juce::Timer
{
public:
    GraphEngine() { startTimerHz (10); }
    ~GraphEngine() override { stopTimer(); }

    void prepare (double newSampleRate, int newMaxBlockSize);

    /** Message thread: compiles `graph` and publishes it for the audio thread. */
    void rebuild (const NodeGraph& graph);

    /** Audio thread: runs one block through the currently published graph. */
    void process (juce::AudioBuffer<float>& output,
                   juce::AudioBuffer<float>* input,
                   const juce::MidiBuffer& midiMessages,
                   const TransportState& transport);

    /** Resets per-node playback state (e.g. oscillator phase) -- call from AudioProcessor::reset(). */
    void reset();

    /** Empty string if the graph compiled cleanly. */
    juce::String getLastError() const;

private:
    // mutable: getLastError() is logically const but still needs to take the
    // lock to safely read currentSequence.
    mutable juce::SpinLock sequenceLock;
    std::shared_ptr<RenderSequence> currentSequence;

    MidiState midiState;
    juce::uint64 blockCounter = 0;

    /** Copies node settings (a waveform, a filter type) to per-note copies -- see VoiceGroup. */
    void timerCallback() override;

    double sampleRate = 44100.0;
    int maxBlockSize = 512;
};

} // namespace gallium
