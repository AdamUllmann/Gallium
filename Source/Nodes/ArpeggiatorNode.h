#pragma once

#include "../Graph/MidiState.h"
#include "../Graph/Node.h"

#include <array>

namespace gallium
{

/**
    Plays the notes held on its MIDI socket one after another, and sends
    them on from its own MIDI output. It sits between a MIDI In and whatever
    should play the pattern: MIDI in, MIDI out, like a MIDI In that plays by
    itself. Its outputs are laid out like a MIDI In's (the first five), so
    voice boxes and per-note Subgraphs follow it the same way.

    **Steps.** Time is cut into steps of one note length (Rate), 1 to 32 of
    them to a pattern. What each step plays is either a ready-made shape of
    the chord held (Up, Down, ...) or drawn on a grid (Pattern): a row is a
    note of the chord, counted from the lowest, and rows past the chord wrap
    round an octave higher, so a pattern suits any chord. A note drawn there
    lasts a number of steps. Every step also has a velocity, which scales how
    hard the key was struck; at 0 it's a rest, whatever the shape. Density
    thins the steps out, keeping the ones with the highest velocity longest.

    **Rate** is stored as steps per whole note, as a power of two (4 is a
    sixteenth, 3 an eighth), so a macro or a cable sweeps it evenly. Driven
    that way it lands on the nearest of the note lengths switched on (4/4,
    Trip, Dot); set by hand it can be any length at all.

    **When.** While the host plays, steps fall on the song's own grid
    (multiples of the note length from its start), through loops and jumps.
    A chord's first note sounds as the key goes down, wherever that is. With
    `restartOnChord` the pattern starts from its first step with each new
    chord; without it, the pattern is always where the song is. While the
    host is stopped, a chord starts the pattern, and a clock of its own at
    the host's tempo.

    **Exactly when.** Notes are read once per piece of a block, so one can
    only start or end where a piece does. GraphEngine therefore asks this
    node how far off its next one is (samplesToNextNote()), and cuts a piece
    there, as it does at the host's own MIDI events. A pattern is as exact as
    the same notes sent by the host, at any block size.
*/
class ArpeggiatorNode : public Node
{
public:
    explicit ArpeggiatorNode (juce::String nodeId);

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (const BlockContext& ctx) override;

    bool schedulesNotes() const noexcept override { return true; }
    int samplesToNextNote (const TransportState& transport) const noexcept override;

    InputPort& midiInput;
    InputPort& rateInput;
    InputPort& gateInput;     // how much of its length a note is held: 1 = right up to the next
    InputPort& swingInput;    // 0 - 1: how late every second step is, up to half a step
    InputPort& octavesInput;  // 1 - 4: how many octaves it climbs through
    InputPort& densityInput;  // 0 - 1: how many of the steps play (see playsAt())

    OutputPort& midiOutput;
    OutputPort& pitchOutput;
    OutputPort& gateOutput;
    OutputPort& velocityOutput;
    OutputPort& noteOutput;

    // -- Settings (any thread) ------------------------------------------------
    enum class Shape { up = 0, down, upDown, asPlayed, random, pattern };
    static constexpr int numShapes = 6;

    static constexpr int maxSteps = 32, numRows = 8;
    static constexpr int maxOctaves = 4;
    static constexpr float minGate = 0.01f, maxGate = 2.0f;

    void setShape (Shape s) noexcept          { shape.store ((int) s, std::memory_order_relaxed); }
    Shape getShape() const noexcept           { return (Shape) shape.load (std::memory_order_relaxed); }
    void setSteps (int n) noexcept            { steps.store (juce::jlimit (1, maxSteps, n), std::memory_order_relaxed); }
    int getSteps() const noexcept             { return steps.load (std::memory_order_relaxed); }

    /** The drawn note at a step and row: how many steps it lasts, or 0 for none. */
    int getNote (int step, int row) const noexcept;
    void setNote (int step, int row, int length) noexcept;
    void clearPattern() noexcept;
    bool hasPattern() const noexcept;

    /** A step's velocity, 0 - 100 %. */
    int getStepVelocity (int step) const noexcept;
    void setStepVelocity (int step, int percent) noexcept;

    /** Whether a step plays at this Density: of the steps with something to
        play, that share of them does (always one at least). The loudest stay
        longest, and among equals the ones on the beat. A step left out keeps
        its place in a shape, so the others play the notes they did. */
    bool playsAt (double density, int step) const noexcept;

    std::atomic<bool> restartOnChord { true };

    std::atomic<bool> syncStraight { true };
    std::atomic<bool> syncTriplet { false };
    std::atomic<bool> syncDotted { false };

    // Whether the editor shows the value outputs (message thread only; saved with the patch).
    bool showValues = false;

    // -- Rate ------------------------------------------------------------------
    /** Rate's value for a step this long, and the other way round, in quarter notes. */
    static double rateForLength (double quarterNotes) noexcept;
    static double lengthForRate (double rate) noexcept;

    // -- As text ---------------------------------------------------------------
    // The pattern, a word per step: the rows it plays, the lowest note
    // being 1, joined with "+", each with ":n" if it lasts n steps, or "-"
    // for none. "1 2 3:2 - 1+2+3". Velocities are a percentage per step.
    juce::String patternToText() const;
    bool patternFromText (const juce::String& text); // sets the number of steps too; false if it can't be read
    juce::String velocitiesToText() const;
    bool velocitiesFromText (const juce::String& text);

    static juce::String shapeName (Shape s);       // as shown: "Up and down"
    static juce::String shapeToText (Shape s);     // as saved: "updown"
    static bool shapeFromText (const juce::String& text, Shape& result);

    /** Row `row` of a chord, rows past the end of it an octave up (never more than three). */
    static int noteForRow (const int* sortedNotes, int numNotes, int row) noexcept;

    /** Which of `count` notes the `position`th step of a shape plays (Random and Pattern aside). */
    static int shapeIndex (Shape s, juce::int64 position, int count) noexcept;

    /** Which of `count` notes Random plays at a line of the song: always the
        same one there, and never the same as the line before (given three or more). */
    static int randomIndex (juce::int64 line, int count) noexcept;

    // -- For the editor ----------------------------------------------------------
    /** Density as it is now, whatever drives it. */
    float getLastDensity() const noexcept     { return densityShown.load (std::memory_order_relaxed); }

    /** The step playing now, or -1. */
    int getCurrentStep() const noexcept       { return currentStep.load (std::memory_order_relaxed); }

    /** The chord's lowest notes, up to one for each row; returns how many. */
    int getHeldNotes (std::array<int, numRows>& notes) const noexcept;

    /** How far through its shape it was at the first step of this time round. */
    juce::int64 getShapePositionAtStart() const noexcept { return shapePositionShown.load (std::memory_order_relaxed); }

    /** The line of the song that first step was on, for randomIndex(). */
    juce::int64 getFirstLineShown() const noexcept { return firstLineShown.load (std::memory_order_relaxed); }

    /** How many steps play something (aren't rests), before `end`. */
    int countPlayedSteps (int end) const noexcept;

protected:
    bool switchesItself() const noexcept override { return true; } // off, the keys go through as they're played

private:
    double lineTime (juce::int64 line) const noexcept;
    juce::int64 lineAt (double position, double tolerance) const noexcept;
    juce::int64 nextLineFrom (double position, double tolerance) const noexcept;
    juce::int64 nearestLine (double position) const noexcept;

    double stepLengthNow (const BlockContext& ctx) noexcept;
    bool readKeys (const MidiState* in) noexcept;
    void playStep (juce::int64 line, double position, double quartersPerSample, bool chordMayStillArrive);
    void playWaitingRows (double position, double quartersPerSample, bool wrap);
    int noteForStep (juce::int64 position, juce::int64 line, int& key) const noexcept;
    void startNote (int note, double endPosition, double position, double quartersPerSample, int velocity);
    void endNote (int index);
    void endAllNotes();
    void showKeys() noexcept;

    // -- Settings --
    std::atomic<int> shape { (int) Shape::up };
    std::atomic<int> steps { 16 };
    std::array<std::array<std::atomic<juce::uint8>, numRows>, maxSteps> cells {};
    std::array<std::atomic<juce::uint8>, maxSteps> velocities;

    // -- Audio thread --
    MidiState state;            // what the MIDI output carries
    juce::MidiBuffer events;    // this piece's notes, on their way into it

    // Positions and lengths of time are in quarter notes throughout.
    // Lines are the steps' starts, numbered along the grid.
    double clock = 0.0;         // where the next piece should start
    double gridStart = 0.0;     // where line 0 is: the song's start, or the chord's with the host stopped
    double stepLength = 0.25;
    double swing = 0.0;
    double gate = 0.8;
    int octaves = 1;
    double density = 1.0;
    bool wasPlaying = false;

    bool running = false;       // a chord is held
    juce::int64 nextLine = 0;   // the next step to start
    juce::int64 patternLine = 0; // the line the pattern's first step was on
    double sinceStep = 1.0e9;   // how long ago one last started

    std::array<int, 128> sorted {}, played {}; // the keys held: lowest first, and in the order they were struck
    std::array<int, 128> keyVelocity {};       // 1 - 127, by note
    int numKeys = 0;

    struct Sounding { int note = -1; double left = 0.0; };
    std::array<Sounding, 64> sounding {};
    int numSounding = 0;

    // The first step of a chord played by hand: its keys land a few
    // milliseconds apart, so a row past those down so far waits a moment for
    // more, rather than play an octave of the first key.
    juce::uint32 waitingRows = 0;
    juce::int64 waitingLine = 0;
    double waitLeft = 0.0;

    double cachedRate = 1.0e9, cachedLength = 0.25;
    int cachedFamilies = -1;

    int lastNote = 60;
    float lastVelocity = 0.0f;

    // -- Shown by the editor --
    std::atomic<int> currentStep { -1 };
    std::atomic<float> densityShown { 1.0f };
    std::atomic<juce::uint64> heldShown { 0 }; // a byte per note, plus one
    std::atomic<juce::int64> shapePositionShown { 0 }, firstLineShown { 0 };
};

} // namespace gallium
