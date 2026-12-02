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

    **Stages.** Attack rises in a straight line to 1 over Attack ms.
    Decay then falls toward Sustain, and Release falls toward 0 once the
    gate closes, both on the curve a natural decay follows: fast at first,
    then easing in, reaching within 1% of their target in the time set
    (see releaseCoefficient()). Sustain is a level (0 - 1), not a time; it
    holds there for as long as the gate stays open. Times run from 0
    (instant) to maxTimeMs.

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

    // EXPERIMENT (Volume socket): on (the default), every newly pressed key
    // restarts it; off, it starts with the first key and runs until every
    // key is up -- one sweep for a whole chord.
    std::atomic<bool> restartOnEachNote { true };

    /** Its current Attack/Decay/Sustain/Release, as resolved this block. */
    struct Shape { float attackMs = 10.0f, decayMs = 300.0f, sustain = 0.7f, releaseMs = 400.0f; };
    Shape getShape() const noexcept
    {
        return { shapeAttack.load (std::memory_order_relaxed), shapeDecay.load (std::memory_order_relaxed),
                 shapeSustain.load (std::memory_order_relaxed), shapeRelease.load (std::memory_order_relaxed) };
    }

    /** One sample of an ADSR with `shape`: the same math as this node's,
        for a sound's voice running its own copy (an Oscillator whose
        Volume socket is wired to an Envelope). Returns the level. */
    static float advance (Stage& stage, float& level, bool gateOpen, bool retrigger,
                          const Shape& shape, double sampleRate) noexcept;

    static constexpr float maxTimeMs = 20000.0f;
    static constexpr float gateThreshold = 0.001f; // about -60 dB
    static constexpr float gateHoldMs = 30.0f;     // longer than one cycle of anything audible

    // For the editor's display: where it is, polled from the message thread.
    std::atomic<int> displayStage { (int) Stage::idle };
    std::atomic<float> displayLevel { 0.0f };
    std::atomic<float> displayProgress { 0.0f }; // 0 - 1 through the current stage

    /** Finished releasing (or never started). Audio thread -- for a voice to know it can stop. */
    bool isIdle() const noexcept { return stage == Stage::idle; }
    bool isStillSounding() const noexcept override { return ! isIdle(); }

    /** Copies where `other` is, for the editor's display (a voice shown on the node everyone edits). */
    void copyDisplayFrom (const EnvelopeNode& other) noexcept
    {
        displayStage.store (other.displayStage.load (std::memory_order_relaxed), std::memory_order_relaxed);
        displayLevel.store (other.displayLevel.load (std::memory_order_relaxed), std::memory_order_relaxed);
        displayProgress.store (other.displayProgress.load (std::memory_order_relaxed), std::memory_order_relaxed);
    }

private:
    /** Per-sample multiplier that takes a decaying distance to 1% of itself in timeMs. */
    float releaseCoefficient (float timeMs) const noexcept;

    double sampleRate = 44100.0;
    Stage stage = Stage::idle;
    float level = 0.0f;
    float stageStartLevel = 0.0f; // where attack/decay/release started, for displayProgress
    int samplesSinceSignal = 1 << 30; // for the Gate input's hold time
    bool gateWasOpen = false;
    std::bitset<128> previousHeld;
    std::atomic<float> shapeAttack { 10.0f }, shapeDecay { 300.0f }, shapeSustain { 0.7f }, shapeRelease { 400.0f }; // the keys held last block: a key not in here is a new note
};

} // namespace gallium
