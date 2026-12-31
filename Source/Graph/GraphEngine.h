#pragma once

#include "MidiState.h"
#include "NodeGraph.h"
#include "RenderSequence.h"
#include "TransportState.h"

#include <array>
#include <atomic>
#include <vector>
#include <memory>
#include <mutex>

namespace gallium
{

/**
    Bridges the message-thread NodeGraph model to the audio thread.

    rebuild() compiles a fresh RenderSequence and publishes it; process()
    runs one block through whatever sequence is currently published.

    Lock-free, and nothing is freed on the audio thread. The message thread
    owns every sequence (`owned`, plus `retired` ones it has replaced) and
    publishes the current one through an atomic pointer (`live`). The audio
    thread marks the sequence it's running in `inUse` -- a hazard pointer:
    it stores it, then checks `live` still holds it, retrying if not --
    and clears it when the block is done. A replaced sequence is freed on
    the message thread (rebuild() or the timer) once `inUse` isn't it. (This
    used to be a SpinLock around a shared_ptr, which also meant the audio
    thread could end up dropping the last reference to a replaced sequence,
    freeing every node copy in it mid-block -- tools/render --rt-check
    caught it.)
*/
class GraphEngine : private juce::Timer
{
public:
    /** `offline`: for playing a graph of its own on one thread, whichever that
        is (Graph/Resample.h). Then nothing is edited while it plays, so it
        needs no timer. */
    explicit GraphEngine (bool offline = false) { if (! offline) startTimerHz (timerHz); }
    ~GraphEngine() override { stopTimer(); }

    void prepare (double newSampleRate, int maxBlockSize);

    /** Message thread: compiles `graph` and publishes it for the audio thread. */
    void rebuild (const NodeGraph& graph);

    /** Audio thread: runs one block through the currently published graph.

        The graph runs in pieces: at each MIDI event, so a note sounds on
        the sample the host put it on, and at every multiple of
        controlInterval samples counted from prepare(), so values a node
        reads once per piece (a detune, a macro fed into a subgraph) are read
        at the same moments whatever block size the host uses. Together they
        make the output identical for any host block size that's a multiple
        of controlInterval. The transport is moved on to where each piece
        starts.

        `playedByHand` gets what's played on the MIDI Ins themselves. Without
        it, nothing is. */
    void process (juce::AudioBuffer<float>& output,
                   juce::AudioBuffer<float>* input,
                   const juce::MidiBuffer& midiMessages,
                   const TransportState& transport,
                   juce::MidiBuffer* playedByHand = nullptr);

    /** Resets per-node playback state (e.g. oscillator phase) -- call from AudioProcessor::reset(). */
    void reset();

    /** Empties whatever holds sound (delays, feedback, filters) without letting
        go of the notes being played: for a loop that has run away. Audio thread. */
    void restartLoops();

    /** Gives the voices' copies of every Sampler the recording it now plays. Message thread. */
    void shareRecordings();

    /** Why the graph can't be played, or an empty string if it can. */
    juce::String getLastError() const;

private:
    mutable std::mutex handover;                                // for the next two: a host may restore a project off the message thread, where the timer runs. Never the audio thread
    std::shared_ptr<RenderSequence> owned;                 // message thread: the published sequence
    struct Retired { std::shared_ptr<RenderSequence> sequence; juce::uint32 since; };
    std::vector<Retired> retired;                          // message thread: replaced, freed once not in use
    std::atomic<RenderSequence*> live { nullptr };         // what the audio thread runs
    std::atomic<RenderSequence*> inUse { nullptr };        // hazard pointer: what the audio thread is running now

    RenderSequence* acquireForAudio() noexcept;            // audio thread: live sequence, marked in use
    void releaseFromAudio() noexcept { inUse.store (nullptr); }
    void freeRetired();                                    // message thread

    static constexpr int timerHz = 10;
    int quietTicks = 0;                                    // since the voices' settings were last compared: see timerCallback()

    MidiState midiState;
    juce::uint64 blockCounter = 0;
    juce::MidiBuffer pieceMidi;   // the events that start one piece of a split block (pre-sized in prepare())
    juce::uint64 samplesProcessed = 0;   // since prepare()/reset(): where the control grid falls

public:
    /** The longest piece the graph runs in, in samples. See process(). */
    static constexpr int controlInterval = BlockContext::longestPiece;
private:

    std::array<float, 65> meterDecayForLength {};   // cable-meter decay over a piece of n samples (n <= controlInterval)

    /** Runs the graph over one piece of a block: `midiMessages` all at its start. */
    void processPiece (RenderSequence* seq,
                       juce::AudioBuffer<float>& output,
                       juce::AudioBuffer<float>* input,
                       const juce::MidiBuffer& midiMessages,
                       const TransportState& transport,
                       juce::MidiBuffer* playedByHand,
                       juce::uint32 meterTimeMs,
                       bool firstPieceOfBlock,
                       bool lastPieceOfBlock,
                       bool startsOnGrid);

    /** Copies node settings (a waveform, a filter type) to per-note copies -- see VoiceGroup. */
    void timerCallback() override;

    double sampleRate = 44100.0;
};

} // namespace gallium
