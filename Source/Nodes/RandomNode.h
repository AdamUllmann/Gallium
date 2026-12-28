#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    One output: random values from -1 to 1 -- the same [-1, 1] convention
    every other raw signal in Gallium uses.

    Two inputs and three settings decide how often a new value comes and
    how the output gets there:

      - Time: how long each value lasts before a new one is picked, read
        in one of three units (TimeMode):
          - samples (default): Time is a sample count. At the default of
            1 this is white noise -- a fresh value every sample, exactly
            what this node always did.
          - milliseconds.
          - hz: new values per second (Time 4 = four a second), so it
            reads like an LFO's rate.
          - bpm: a note length from the same 4/4 / Trip / Dot families
            Delay and Oscillator use (Graph/TempoSync.h). While the host
            is playing, new values land exactly on that grid of the
            song position, so a 1/8 random changes on every eighth note;
            stopped, it runs freely at that length. The note length
            itself is anchored the way Delay's is (see DelayNode.h): a
            plain on-node value keeps one chosen length and follows the
            live tempo; a connected Time is read as milliseconds and
            snapped to the nearest enabled length.
      - Smooth (0-1, shown as 0-100%): how much of each step is spent
        gliding from the old value to the new one, instead of jumping.
        0 is an instant jump (the default). 1 glides for the whole step,
        so the output never stops moving. Read again at every new value,
        so it can be modulated.
      - Glide shape (GlideShape): the curve of that glide -- linear, or
        cubic ease in, ease out or both.

    A glide always starts from wherever the output actually is, so a new
    value picked part-way through a glide (a long Smooth with Time
    shortened, say) never makes the output jump.

    Uses: noise as sound (Time 1 sample), sample-and-hold style stepped
    modulation (Time in ms or BPM, Smooth 0), smooth random drift (Smooth
    high), or decorrelating each unison layer's Phase (see
    OscillatorNode.h's startPhaseInput).

    Deliberately uncalibrated, unlike Oscillator's -13 dB output: scale
    it with a Math multiply if it's too loud.
*/
class RandomNode : public Node
{
public:
    enum class TimeMode : int
    {
        samples = 0,
        milliseconds = 1,
        hz = 2,
        bpm = 3
    };

    enum class GlideShape : int
    {
        linear = 0,
        easeIn = 1,
        easeOut = 2,
        easeInOut = 3
    };

    explicit RandomNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;
    void reset() override;
    void copyDisplayStateFrom (const Node& voice) noexcept override;

    // Unlike Delay, changing mode keeps the anchored note length: a saved
    // patch's "notelength" then loads intact whichever order its keys come
    // in. The editor sets a fresh length itself when you switch to BPM.
    void setTimeMode (TimeMode m) noexcept { timeMode.store ((int) m, std::memory_order_relaxed); }
    TimeMode getTimeMode() const noexcept { return (TimeMode) timeMode.load (std::memory_order_relaxed); }

    void setGlideShape (GlideShape s) noexcept { glideShape.store ((int) s, std::memory_order_relaxed); }
    GlideShape getGlideShape() const noexcept { return (GlideShape) glideShape.load (std::memory_order_relaxed); }

    void setSyncStraight (bool enabled) noexcept { syncStraight.store (enabled, std::memory_order_relaxed); }
    bool getSyncStraight() const noexcept { return syncStraight.load (std::memory_order_relaxed); }
    void setSyncTriplet (bool enabled) noexcept { syncTriplet.store (enabled, std::memory_order_relaxed); }
    bool getSyncTriplet() const noexcept { return syncTriplet.load (std::memory_order_relaxed); }
    void setSyncDotted (bool enabled) noexcept { syncDotted.store (enabled, std::memory_order_relaxed); }
    bool getSyncDotted() const noexcept { return syncDotted.load (std::memory_order_relaxed); }

    // The note length BPM mode uses for a plain on-node Time, in quarter
    // notes. Set by the editor; derived once from Time (as ms) if nothing
    // has set it, e.g. a loaded patch playing before its editor opens.
    void setAnchoredLength (double lengthInQuarterNotes) noexcept
    {
        anchoredLengthInQuarterNotes.store (lengthInQuarterNotes, std::memory_order_relaxed);
        hasAnchoredLength.store (true, std::memory_order_relaxed);
    }
    double getAnchoredLength() const noexcept { return anchoredLengthInQuarterNotes.load (std::memory_order_relaxed); }
    bool hasNoteLength() const noexcept { return hasAnchoredLength.load (std::memory_order_relaxed); }

    // Published from process() for the editor: the live tempo, the step
    // length last used (ms), and the Smooth last used.
    double getLastKnownBpm() const noexcept { return lastKnownBpm.load (std::memory_order_relaxed); }
    float getLastEffectiveIntervalMs() const noexcept { return lastEffectiveIntervalMs.load (std::memory_order_relaxed); }
    float getLastSmooth() const noexcept { return lastSmooth.load (std::memory_order_relaxed); }

    /** Where a glide of the given shape is at progress p (0..1), from 0 to 1. */
    static float shapeGlide (GlideShape shape, float p) noexcept;

    InputPort& timeInput;   // unit depends on getTimeMode()
    InputPort& smoothInput; // 0..1
    OutputPort& output;

    static constexpr float maxTimeMs = 10000.0f;
    static constexpr float minTimeHz = 0.1f;     // one value every 10 s, matching maxTimeMs
    static constexpr float maxTimeHz = 192000.0f; // every sample, at any sample rate
    static constexpr float maxTimeSamples = 480000.0f;

    /** For offline rendering and tests only (tools/render): every RandomNode
        made after this call seeds from `base` instead of the clock, so the same
        patch renders the same noise on every run. Each node still gets its own
        seed (from its id and the order nodes are made), so copies don't share
        noise. Calling it again restarts that order, so a second processor
        made afterwards gets the same seeds as the first. Never called by the
        plugin, whose noise differs every session. */
    static void useFixedSeeds (juce::int64 base) noexcept;

    /** Gives this node (and, in a voice box, each copy made of it later) the
        same noise every time: a recording made again has to come out the same
        (Graph/Resample.h). Before it plays. */
    void useSeed (juce::int64 seed) noexcept;

    /** For a voice's copy: if `master` has a seed, one of its own from that. */
    void useSeedFrom (const RandomNode& master) noexcept;

private:
    // Seeded from the node's id, the moment it's made, and a count of
    // every RandomNode made -- id alone would replay the same noise every
    // session; id and time alone gave copies of one subgraph (same inner
    // ids, same millisecond) the same seed and identical noise.
    juce::Random randomGen;
    static juce::int64 makeSeed (const juce::String& nodeId);
    bool seeded = false; // by useSeed()
    juce::int64 ownSeed = 0;
    mutable int copiesMade = 0;

    float nextValue() noexcept { return randomGen.nextFloat() * 2.0f - 1.0f; }

    // Audio-thread state.
    double samplesUntilNext = 0.0; // free-running countdown (samples, ms, or BPM while stopped)
    juce::int64 lastGridIndex = std::numeric_limits<juce::int64>::min(); // BPM while playing
    float current = 0.0f, from = 0.0f, to = 0.0f;
    double glideLength = 0.0, glidePosition = 0.0;

    std::atomic<int> timeMode { (int) TimeMode::samples };
    std::atomic<int> glideShape { (int) GlideShape::linear };
    std::atomic<bool> syncStraight { true };
    std::atomic<bool> syncTriplet { false };
    std::atomic<bool> syncDotted { false };
    std::atomic<double> anchoredLengthInQuarterNotes { 0.5 };
    std::atomic<bool> hasAnchoredLength { false };

    std::atomic<double> lastKnownBpm { 120.0 };
    std::atomic<float> lastEffectiveIntervalMs { 0.0f };
    std::atomic<float> lastSmooth { 0.0f };
};

} // namespace gallium
