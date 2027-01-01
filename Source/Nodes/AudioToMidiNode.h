#pragma once

#include "../Graph/MidiState.h"
#include "../Graph/Node.h"
#include "PitchFinder.h"

#include <array>
#include <atomic>

namespace gallium
{

/**
    Listens to any signal and plays notes from it: a drum on the track that
    fires a sample, a voice that plays a synth, an LFO that keeps a pattern
    going with nobody holding a key. Its outputs are laid out like a MIDI
    In's (the first five), so voice boxes and per-note Subgraphs follow it
    the same way.

    **When.** A note starts as the signal passes Threshold and lasts while
    it stays above. Threshold is measured one of two ways:
      - as a level, in dB: how loud the sound is, whichever way its wave is
        pointing. It counts as above until it has been 3 dB under for 20 ms,
        so one hit is one note rather than one for each cycle of its wave;
      - as a value: the signal itself, sample by sample. For LFOs, Randoms,
        Envelopes and macros.

    **Which.** Note, a slider or whatever's wired in, read as the note
    starts. Or, with `followPitch`, the pitch of the sound itself (see
    PitchFinder.h), one note at a time: the note starts once the pitch is
    clear, a couple of cycles in, and changes when the sound settles on
    another, even if it never got quieter in between. Either way it goes to
    the nearest note of Key and Scale.

    **Heard** is the pitch of the sound as it is, in Hz, and **In Tune** the
    note of Key and Scale nearest to that. One divided by the other is how far
    out of tune it is. Pitch waits for a slide to settle, as notes have to;
    these two don't wait for anything. They're exactly `heardLatency` behind
    the sound, whatever its pitch and however fast it slides, so a Delay of
    the same length lines the sound up with them.

    **Exactly when.** Notes are read once per piece of a block, and a
    crossing is only seen while its piece is running, too late to cut the
    piece there. So every note goes out exactly `latency` samples after its
    crossing (1.3 ms at 48 kHz, the longest a piece can be), and GraphEngine
    cuts a piece there (samplesToNextNote()): always as late, and the same at
    any block size.
*/
class AudioToMidiNode : public Node
{
public:
    explicit AudioToMidiNode (juce::String nodeId);

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (const BlockContext& ctx) override;

    bool schedulesNotes() const noexcept override { return true; }
    int samplesToNextNote (const TransportState& transport) const noexcept override;

    static constexpr int latency = 64; // GraphEngine::controlInterval

    /** How far behind the sound Heard and In Tune are, in seconds: as old as an
        estimate can be, and one more to draw a line to. */
    static constexpr double heardLatency = PitchFinder::oldest + PitchFinder::interval;

    InputPort& audioInput;
    InputPort& thresholdInput; // in dB, or the signal's own value
    InputPort& noteInput;      // 0 - 127
    InputPort& velocityInput;  // 0 - 1; at 0 there's no note

    OutputPort& midiOutput;
    OutputPort& pitchOutput;
    OutputPort& gateOutput;
    OutputPort& velocityOutput;
    OutputPort& noteOutput;
    OutputPort& heardOutput;
    OutputPort& inTuneOutput;

    // -- Settings (any thread) ------------------------------------------------
    enum class Measure { level = 0, value };
    std::atomic<Measure> measure { Measure::level };
    std::atomic<bool> followPitch { false };

    static constexpr float minThresholdDb = -60.0f, defaultThresholdDb = -24.0f;

    enum class Scale { any = 0, major, minor, harmonicMinor, dorian, phrygian, lydian, mixolydian, majorPentatonic, minorPentatonic, blues };
    static constexpr int numScales = 11;
    std::atomic<int> key { 0 }; // 0 is C
    std::atomic<Scale> scale { Scale::any };

    // Whether the editor shows the value outputs (message thread only; saved with the patch).
    bool showValues = false;

    static juce::String scaleName (Scale s);    // as shown: "Harmonic minor"
    static juce::String scaleToText (Scale s);  // as saved: "harmonicminor"
    static bool scaleFromText (const juce::String& text, Scale& result);
    static juce::String keyName (int key);      // "C#"
    static int keyFromText (const juce::String& text); // -1 if it isn't one

    /** The note of a scale nearest to `note`, which can be between two. */
    static int nearestInScale (double note, int key, Scale scale, int highest = 127) noexcept;
    static bool isInScale (int note, int key, Scale scale) noexcept;

    // -- For the editor ----------------------------------------------------------
    /** The last two seconds of what came in, a column at a time. */
    static constexpr int numColumns = 160;
    struct Column { float low = 0.0f, high = 0.0f; bool note = false, starts = false; };
    Column getColumn (int ageInColumns) const noexcept;
    juce::uint32 getColumnCount() const noexcept     { return columnCount.load (std::memory_order_acquire); }

    float getLastThreshold() const noexcept          { return thresholdShown.load (std::memory_order_relaxed); }

    /** The note playing, or -1; and what it hears, in notes (-1 if that's no clear pitch). */
    int getShownNote() const noexcept                { return noteShown.load (std::memory_order_relaxed); }
    float getHeardNote() const noexcept              { return heardShown.load (std::memory_order_relaxed); }

protected:
    bool switchesItself() const noexcept override { return true; } // off, it hears nothing

private:
    struct Change { juce::int64 due = 0; bool on = false; int note = -1; }; // note: found by pitch, or -1 to read Note

    void queue (juce::int64 due, bool on, int note) noexcept;
    void apply (const Change&, const BlockContext&);
    void heardPitch (double hz, juce::int64 due) noexcept;
    void choose (int note, juce::int64 due) noexcept;
    void forgetPitch() noexcept;
    void remember (double hz, juce::int64 at, juce::int64 now) noexcept;
    void updateHeard (juce::int64 at) noexcept;
    void updateInTune (bool newSound) noexcept;
    void addToPicture (float x) noexcept;

    MidiState state;
    juce::MidiBuffer events;

    juce::int64 clock = 0;               // where the next piece starts
    std::array<Change, 64> pending {};   // in order
    int numPending = 0;
    int sounding = -1;                   // the note that's on

    bool above = false;
    int quietFor = 0, sinceChange = 1 << 30;
    int holdSamples = 960, shortestSamples = 48;
    float cachedThreshold = 1.0e9f, cachedGain = 1.0f;
    bool cachedInDb = true;

    // Following the pitch: the note chosen for the sound going on now, how
    // many estimates it's been away from that, and the last two, as notes.
    PitchFinder finder;
    int chosen = -1, away = 0, numHeard = 0;
    std::array<double, 2> heardNotes {};
    int unclearFor = 0;

    // Heard and In Tune: the last few estimates, each at the moment it's of,
    // and a line drawn from one to the next.
    struct Estimate { juce::int64 at = 0; double hz = 0.0; bool slides = false; }; // slides: it's the same sound as the one before
    std::array<Estimate, 16> estimates {};
    int numEstimates = 0;
    int heardDelay = 1152, longestGap = 720;
    double heard = 0.0, inTune = 0.0;
    double inTuneFrom = 0.0, inTuneTo = 0.0; // while Heard is between these, In Tune stays
    int tunedKey = -1;
    Scale tunedScale = Scale::any;
    bool lost = false;                       // a sound, but no pitch in it for a while

    int lastNote = 60;
    float lastVelocity = 0.0f;

    // -- Shown by the editor --
    std::array<std::atomic<float>, numColumns> lows {}, highs {};
    std::array<std::atomic<juce::uint8>, numColumns> marks {};
    std::atomic<juce::uint32> columnCount { 0 };
    std::atomic<float> thresholdShown { defaultThresholdDb }, heardShown { -1.0f };
    std::atomic<int> noteShown { -1 };
    int columnSamples = 600, inColumn = 0;
    float columnLow = 0.0f, columnHigh = 0.0f;
    bool columnNote = false, columnStarts = false;
};

} // namespace gallium
