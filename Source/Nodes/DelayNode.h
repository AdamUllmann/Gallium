#pragma once

#include "../Graph/Node.h"
#include "DelayRing.h"

namespace gallium
{

/**
    A delay line: stores its own input and outputs whatever it stored some
    time ago, linearly interpolated (so a modulated delay time -- chorus,
    flange -- doesn't produce zipper artifacts).

    `Time` has three modes, chosen on the node itself (see
    Editor/DelayNodeComponent):
      - Milliseconds (default): the time input's resolved value is used
        directly, clamped to [0, maxDelayMs].
      - BPM: which durations are reachable is controlled by the same three
        independent "4/4"/"Trip"/"Dot" toggles Oscillator's BPM mode uses,
        built on the same shared math (see Graph/TempoSync.h).
      - Samples: the time input's resolved value is used directly as a
        sample count rather than milliseconds, clamped to the ring
        buffer's actual capacity (which itself depends on the current
        sample rate).
    Switching between modes does not attempt to preserve the same
    effective delay time -- it just changes how whatever's currently in
    the Time input gets interpreted from that point on, the same as
    OscillatorNode's Hz/BPM switch. Adjust the value again after switching
    if you need to.

    BPM mode has two different ways of turning "which note length" into
    "what delay time right now", controlled by followLiveTempo (default
    off) -- and only while the input is a plain on-node constant, not an
    external connection or MIDI (see below for that case):
      - off (default): the delay time is computed directly from a *fixed*
        musical length (anchoredLengthInQuarterNotes, e.g. "exactly one
        quarter note") and the host's *live* tempo, fresh every block --
        ms = 1000 * (60 / liveBpm) * length. A plain proportional
        relationship with no search involved, so it updates smoothly and
        automatically the instant tempo changes, with no possibility of
        landing on a different note length than the one chosen -- that
        only changes when the editor calls setAnchoredLength() (a new
        step picked on the slider) or the mode is re-entered.
      - on: the *delay time* itself is what's searched for on every block,
        snapped to the nearest of a full candidate set rebuilt from live
        tempo every time -- closer to a classic "sync" knob that can
        occasionally jump to a different note length altogether if tempo
        swings far enough, rather than smoothly tracking one fixed length.
        Also always used when the input is a connection or MIDI,
        regardless of this flag: a continuously modulated raw value has no
        single "chosen length" to anchor to in the first place.

    lastKnownBpm always reflects the live host tempo unconditionally,
    regardless of any of the above -- it's what the UI reads to build its
    own display and what a fresh anchoredLengthInQuarterNotes gets derived
    from.

    Fully implemented. This is also the one node type that can legitimately
    sit inside a feedback loop -- see Node::breaksCyclesAsDelay() and
    NodeGraph::compile() for how, and the "Feedback loops" section of
    docs/dev/NOTES_BY_CLAUDE.md. A delay that closes a loop runs in two phases
    (processBeforeInput(), then finishDeferredInput()), so the loop is
    exactly as long as its Time -- provided that's at least one control
    piece, GraphEngine::controlInterval samples (about 1.3 ms at 48 kHz);
    a shorter loop is stretched to that. A delay in a plain, non-looping
    chain is sample-accurate at any time, 0 included.

    Deliberately has no built-in feedback amount -- that's a design choice,
    not a missing feature. Wire this node's own output back into an
    upstream input (through a Math multiply node for a controllable
    feedback gain) to build an echo/feedback delay, the same composable
    way any other feedback patch gets built in Gallium -- or use
    Nodes/FeedbackNode.h instead, which does exactly that internally with
    its feedback amount clamped so the loop can never sustain or grow
    without bound, if you don't specifically need this node's own
    BPM-synced Time or don't need the loop to touch any other node along
    the way. Composing it by hand from this node is still the right tool
    for anything FeedbackNode doesn't cover -- cross-channel feedback,
    feedback routed through a filter, anything where the loop needs to
    pass through more than just a delay and a gain.
*/
class DelayNode : public Node
{
public:
    enum class TimeMode : int
    {
        milliseconds = 0,
        bpm = 1,
        samples = 2
    };

    explicit DelayNode (juce::String nodeId);

    void prepare (double newSampleRate, int newMaxBlockSize) override;
    void process (const BlockContext& ctx) override;
    void reset() override;

    bool breaksCyclesAsDelay() const override { return true; }
    InputPort* cycleBreakingInput() noexcept override { return &audioInput; }
    void processBeforeInput (const BlockContext& ctx) override { render (ctx, true); }
    void finishDeferredInput (const BlockContext& ctx) override;

    // Changing mode invalidates any previously anchored length -- see
    // hasAnchoredLength below -- so BPM mode always starts from a fresh
    // anchor derived from whatever the input's constant value currently
    // is, not a stale one from the last time BPM mode was active.
    void setTimeMode (TimeMode m) noexcept
    {
        timeMode.store ((int) m, std::memory_order_relaxed);
        hasAnchoredLength.store (false, std::memory_order_relaxed);
        noteLengthChosen.store (false, std::memory_order_relaxed);
    }
    TimeMode getTimeMode() const noexcept { return (TimeMode) timeMode.load (std::memory_order_relaxed); }

    // "4/4" / "Trip" / "Dot" in the editor -- independent, any combination.
    // Only consulted when getTimeMode() == bpm.
    void setSyncStraight (bool enabled) noexcept { syncStraight.store (enabled, std::memory_order_relaxed); }
    bool getSyncStraight() const noexcept { return syncStraight.load (std::memory_order_relaxed); }
    void setSyncTriplet (bool enabled) noexcept { syncTriplet.store (enabled, std::memory_order_relaxed); }
    bool getSyncTriplet() const noexcept { return syncTriplet.load (std::memory_order_relaxed); }
    void setSyncDotted (bool enabled) noexcept { syncDotted.store (enabled, std::memory_order_relaxed); }
    bool getSyncDotted() const noexcept { return syncDotted.load (std::memory_order_relaxed); }

    // Published once per block from process() (audio thread), read by
    // DelayNodeComponent's timer (UI thread) so the BPM-mode step slider
    // can track a modulated/connected Time input live, snapped to
    // whichever step it's currently nearest -- not just the on-node
    // constant the user last dragged it to.
    double getLastKnownBpm() const noexcept { return lastKnownBpm.load (std::memory_order_relaxed); }
    float getLastEffectiveDelayMs() const noexcept { return lastEffectiveDelayMs.load (std::memory_order_relaxed); }

    void setFollowLiveTempo (bool enabled) noexcept { followLiveTempo.store (enabled, std::memory_order_relaxed); }
    bool getFollowLiveTempo() const noexcept { return followLiveTempo.load (std::memory_order_relaxed); }

    // The musical length (in quarter notes) the direct, no-search
    // computation above uses -- e.g. 1.0 for exactly a quarter note. Set
    // by the editor when the user picks a new step on the slider; falls
    // back to a lazy one-time self-initialization inside process() if
    // nothing has set one yet (e.g. right after loading a saved patch,
    // before the editor has been opened -- audio can run before the UI
    // ever exists at all).
    void setAnchoredLength (double lengthInQuarterNotes) noexcept
    {
        anchoredLengthInQuarterNotes.store (lengthInQuarterNotes, std::memory_order_relaxed);
        hasAnchoredLength.store (true, std::memory_order_relaxed);
    }
    double getAnchoredLength() const noexcept { return anchoredLengthInQuarterNotes.load (std::memory_order_relaxed); }

    // The same, chosen by the user or read from a saved patch rather than
    // worked out from the constant: it's saved ("notelength"), so the patch
    // opens with the same note length at any tempo.
    void chooseNoteLength (double lengthInQuarterNotes) noexcept
    {
        setAnchoredLength (lengthInQuarterNotes);
        noteLengthChosen.store (true, std::memory_order_relaxed);
    }
    bool isNoteLengthChosen() const noexcept { return noteLengthChosen.load (std::memory_order_relaxed); }

    InputPort& audioInput;
    InputPort& timeInput; // interpretation depends on getTimeMode() -- see process()
    OutputPort& audioOutput;

    static constexpr float maxDelayMs = 2000.0f;

protected:
    InputPort* inputWhenOff() noexcept override { return &audioInput; }

private:
    /** deferred: closing a feedback loop -- read history only; the input is
        written afterwards by finishDeferredInput(). */
    void render (const BlockContext& ctx, bool deferred);

    /** Starts keeping the two sides apart, if what comes in is stereo. They stay
        apart for as long as anything that was is still in the ring. */
    void followSides() noexcept;
    void countDownStereo (int numSamples) noexcept;

    DelayRing ring;
    int stereoLeft = 0; // samples until both sides are the same again, all the way through it

    std::atomic<int> timeMode { (int) TimeMode::milliseconds };
    std::atomic<bool> syncStraight { true };
    std::atomic<bool> syncTriplet { false };
    std::atomic<bool> syncDotted { false };

    std::atomic<double> lastKnownBpm { 120.0 };
    std::atomic<float> lastEffectiveDelayMs { 300.0f };

    std::atomic<bool> followLiveTempo { false };
    std::atomic<double> anchoredLengthInQuarterNotes { 1.0 };
    std::atomic<bool> hasAnchoredLength { false };
    std::atomic<bool> noteLengthChosen { false }; // see chooseNoteLength()
};

} // namespace gallium
