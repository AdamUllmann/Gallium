#pragma once

#include "../Graph/Node.h"

#include <bitset>

namespace gallium
{

/**
    An ADSR envelope: a 0 - 1 control signal that rises when triggered,
    settles, and falls away when released -- the usual way to fade a
    sound in and out, or to sweep a cutoff or pitch, each time a note
    plays. Wire Out into a Math Multiply to shape a sound's volume, or
    into a Range's Input to sweep any value between two limits.

    **What triggers it.** It's "on" (its gate is open) while either:
      - its MIDI socket is wired to a MIDI In and a note is held there, or
      - Gate is connected and the signal there is sounding: anything
        louder than gateThreshold counts, held on for gateHoldMs after the
        last such sample, so an audio-rate signal (an oscillator, a
        sampler, the audio input) counts as one steady "on" rather than
        flickering at every zero crossing. A constant above the threshold
        holds it open too.
    It restarts its attack, from wherever it is (no click, no jump back
    to 0), each time the gate opens and on every newly pressed key at its
    socket, even if another note is still held. Letting go of a key never
    restarts it, even when the "current" note falls back to one still held.

    **Stages.** Each timed stage takes exactly its time: Attack rises from
    0 to 1 in Attack ms, Decay falls from 1 to Sustain in Decay ms, and
    Release falls from wherever it is to exactly 0 in Release ms once the
    gate closes. Sustain is a level (0 - 1), not a time; it holds there for
    as long as the gate stays open. Times run from 0 (instant) to maxTimeMs.

    **Curves.** Each timed stage follows its own curve (attackCurve,
    decayCurve, releaseCurve), from -1 to 1: 0 is a straight line, and
    positive bows the line upward on screen, negative downward -- a decay
    or release bowed down falls fast and then eases in, the way a natural
    sound fades (the default). See bend().

    **Restarting** from a level above 0 (a new key while it's still
    sounding) picks up the attack curve where it's already at that level,
    so it reaches 1 when a fresh attack would have from there.

    Its output counts as a value, not sound, for the cable meter.

    The editor's curve display polls displayStage, displayLevel and
    displayProgress to draw where it is.
*/
class EnvelopeNode : public Node
{
public:
    enum class Stage : int { idle = 0, attack, decay, sustain, release };

    explicit EnvelopeNode (juce::String nodeId);

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (const BlockContext& ctx) override;

    InputPort& midiInput;
    InputPort& gateInput;
    InputPort& attackInput;
    InputPort& decayInput;
    InputPort& sustainInput;
    InputPort& releaseInput;
    OutputPort& envelopeOutput;

    // Envelopes saved before MIDI sockets followed MIDI with this switch
    // (the text format's "midi": true). Loading one wires its MIDI socket
    // up instead and clears this (MidiMigration); while it's set it still
    // follows the whole MIDI stream.
    std::atomic<bool> followMidi { false };

    // On (the default), every newly pressed key
    // restarts it; off, it starts with the first key and runs until every
    // key is up -- one sweep for a whole chord.
    std::atomic<bool> restartOnEachNote { true };

    // The stages' curves, -1 (bowed down) to 1 (bowed up); 0 is straight.
    static constexpr float defaultAttackCurve = 0.0f;
    static constexpr float defaultDecayCurve = -0.45f;  // about the old "natural" decay
    static constexpr float defaultReleaseCurve = -0.45f;
    std::atomic<float> attackCurve { defaultAttackCurve };
    std::atomic<float> decayCurve { defaultDecayCurve };
    std::atomic<float> releaseCurve { defaultReleaseCurve };

    /** Its Attack/Decay/Sustain/Release, as resolved this block, and its curves. */
    struct Shape
    {
        float attackMs = 10.0f, decayMs = 300.0f, sustain = 0.7f, releaseMs = 400.0f;
        float attackCurve = defaultAttackCurve, decayCurve = defaultDecayCurve, releaseCurve = defaultReleaseCurve;
    };
    Shape getShape() const noexcept
    {
        return { shapeAttack.load (std::memory_order_relaxed), shapeDecay.load (std::memory_order_relaxed),
                 shapeSustain.load (std::memory_order_relaxed), shapeRelease.load (std::memory_order_relaxed),
                 attackCurve.load (std::memory_order_relaxed), decayCurve.load (std::memory_order_relaxed),
                 releaseCurve.load (std::memory_order_relaxed) };
    }

    /** Where an envelope is: its stage, level, and how far into the stage. */
    struct State
    {
        Stage stage = Stage::idle;
        float level = 0.0f;
        float from = 0.0f;     // the level a release started from
        double elapsed = 0.0;  // samples into the stage
        float progress = 0.0f; // 0 - 1 through the stage, for the display
        float open = 0.0f;     // the gate by itself, with its corners rounded off: see unshaped()
    };

    /** One sample of the envelope: the math this node runs, also used by a
        sound's voice running its own copy (an Oscillator whose Volume
        socket is wired to an Envelope). Returns the level. */
    static float advance (State& state, bool gateOpen, bool retrigger, const Shape& shape, double sampleRate) noexcept;

    /** Turned off, an envelope has no shape: it's all the way up while a key is down
        and all the way down once it isn't. This is that, for sample `i` of `n`, faded in
        from `level`, what advance() just gave, as the switch goes from `s.from` to `s.to`. */
    static float unshaped (State& state, float level, bool gateOpen, const Switching& s, int i, int n, double sampleRate) noexcept
    {
        if (i == 0 && s.from <= 0.0f)
            state.open = gateOpen ? 1.0f : 0.0f; // it wasn't kept up to date
        const float step = (float) (1.0 / (0.002 * sampleRate));
        state.open += juce::jlimit (-step, step, (gateOpen ? 1.0f : 0.0f) - state.open);
        return level + (state.open - level) * (s.from + (s.to - s.from) * (float) (i + 1) / (float) n);
    }

    /** Where its switch was at the start of this piece and is at its end, for whoever
        runs a copy of it. Audio thread, once it has run. */
    const Switching& getSwitching() const noexcept { return switching; }
    bool isOffInPart() const noexcept { return switching.from > 0.0f || switching.to > 0.0f; }

    /** How far (0 - 1) a stage has moved toward its target at `p` (0 - 1)
        of its time, for a curve `bendAmount`: (1 - e^-kp) / (1 - e^-k),
        a straight line at k = 0. */
    static float bend (float p, float k) noexcept;

    /** The bend() k that makes a stage moving up (rising) or down look
        bowed up on screen for a positive curve. */
    static float curveToBend (float curve, bool rising) noexcept { return (rising ? 1.0f : -1.0f) * juce::jlimit (-1.0f, 1.0f, curve) * maxBend; }
    static constexpr float maxBend = 10.0f;

    static constexpr float maxTimeMs = 20000.0f;
    static constexpr float gateThreshold = 0.001f; // about -60 dB
    static constexpr float gateHoldMs = 30.0f;     // longer than one cycle of anything audible

    // For the editor's display: where it is, polled from the message thread.
    std::atomic<int> displayStage { (int) Stage::idle };
    std::atomic<float> displayLevel { 0.0f };
    std::atomic<float> displayProgress { 0.0f }; // 0 - 1 through the current stage

    /** Finished releasing (or never started). Audio thread -- for a voice to know it can stop. */
    bool isIdle() const noexcept { return state.stage == Stage::idle; }
    bool isStillSounding() const noexcept override { return ! isIdle() || (switching.to > 0.0f && state.open > 0.0f); }

    /** Copies where a voice's copy of it is, for the editor's display. */
    void copyDisplayStateFrom (const Node& voice) noexcept override
    {
        if (auto* other = dynamic_cast<const EnvelopeNode*> (&voice))
            copyDisplayFrom (*other);
    }

    void copyDisplayFrom (const EnvelopeNode& other) noexcept
    {
        displayStage.store (other.displayStage.load (std::memory_order_relaxed), std::memory_order_relaxed);
        displayLevel.store (other.displayLevel.load (std::memory_order_relaxed), std::memory_order_relaxed);
        displayProgress.store (other.displayProgress.load (std::memory_order_relaxed), std::memory_order_relaxed);
    }

protected:
    bool switchesItself() const noexcept override { return true; }

private:
    double sampleRate = 44100.0;
    State state;
    Switching switching;
    int samplesSinceSignal = 1 << 30; // for the Gate input's hold time
    bool gateWasOpen = false;
    std::bitset<128> previousHeld; // the keys held last block: a key not in here is a new note
    std::atomic<float> shapeAttack { 10.0f }, shapeDecay { 300.0f }, shapeSustain { 0.7f }, shapeRelease { 400.0f };
};

} // namespace gallium
