#include "EnvelopeNode.h"

#include "../Graph/MidiState.h"

#include <cmath>

namespace gallium
{

EnvelopeNode::EnvelopeNode (juce::String nodeId)
    : Node (std::move (nodeId), "Envelope"),
      midiInput (addMidiInput()),
      gateInput (addSignalInput ("Gate")),
      attackInput (addInput ("Attack")),
      decayInput (addInput ("Decay")),
      sustainInput (addInput ("Sustain")),
      releaseInput (addInput ("Release")),
      envelopeOutput (addOutput ("Out", SignalKind::value))
{
    gateInput.constantValue = 0.0f; // closed unless something opens it
    attackInput.constantValue = 10.0f;
    decayInput.constantValue = 300.0f;
    sustainInput.constantValue = 0.7f;
    releaseInput.constantValue = 400.0f;
}

void EnvelopeNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
}

void EnvelopeNode::reset()
{
    state = {};
    samplesSinceSignal = 1 << 30;
    gateWasOpen = false;
    previousHeld.reset();
    displayStage.store ((int) Stage::idle);
    displayLevel.store (0.0f);
    displayProgress.store (0.0f);
}

float EnvelopeNode::bend (float p, float k) noexcept
{
    p = juce::jlimit (0.0f, 1.0f, p);
    if (std::abs (k) < 1.0e-3f)
        return p;
    return (1.0f - std::exp (-k * p)) / (1.0f - std::exp (-k));
}

float EnvelopeNode::advance (State& s, bool gateOpen, bool retrigger, const Shape& shape, double sr) noexcept
{
    const auto samplesFor = [sr] (float ms) { return (double) juce::jlimit (0.0f, maxTimeMs, ms) * 0.001 * sr; };
    const float sustain = juce::jlimit (0.0f, 1.0f, shape.sustain);
    const float kAttack = curveToBend (shape.attackCurve, true);

    // The gate opening again while releasing is a new note too, even if
    // the caller didn't flag it.
    if (retrigger || (gateOpen && (s.stage == Stage::idle || s.stage == Stage::release)))
    {
        // Pick the attack up where its curve is already at this level.
        const float from = juce::jlimit (0.0f, 1.0f, s.level);
        float p = from;
        if (std::abs (kAttack) >= 1.0e-3f)
            p = -std::log (1.0f - from * (1.0f - std::exp (-kAttack))) / kAttack;
        s.stage = Stage::attack;
        s.elapsed = (double) juce::jlimit (0.0f, 1.0f, p) * samplesFor (shape.attackMs);
    }
    else if (! gateOpen && s.stage != Stage::idle && s.stage != Stage::release)
    {
        s.stage = Stage::release;
        s.from = s.level;
        s.elapsed = 0.0;
    }

    switch (s.stage)
    {
        case Stage::attack:
        {
            const double length = samplesFor (shape.attackMs);
            s.elapsed += 1.0;
            if (length < 1.0 || s.elapsed >= length)
            {
                s.level = 1.0f;
                s.stage = Stage::decay;
                s.elapsed = 0.0;
                s.progress = 0.0f;
            }
            else
            {
                s.progress = (float) (s.elapsed / length);
                s.level = bend (s.progress, kAttack);
            }
            break;
        }

        case Stage::decay:
        {
            const double length = samplesFor (shape.decayMs);
            s.elapsed += 1.0;
            if (length < 1.0 || s.elapsed >= length)
            {
                s.level = sustain;
                s.stage = Stage::sustain;
                s.progress = 0.0f;
            }
            else
            {
                s.progress = (float) (s.elapsed / length);
                s.level = 1.0f + (sustain - 1.0f) * bend (s.progress, curveToBend (shape.decayCurve, false));
            }
            break;
        }

        case Stage::sustain:
            s.level = sustain; // follows Sustain if it moves while held
            s.progress = 0.0f;
            break;

        case Stage::release:
        {
            const double length = samplesFor (shape.releaseMs);
            s.elapsed += 1.0;
            if (length < 1.0 || s.elapsed >= length)
            {
                s.level = 0.0f;
                s.stage = Stage::idle;
                s.progress = 0.0f;
            }
            else
            {
                s.progress = (float) (s.elapsed / length);
                s.level = s.from * (1.0f - bend (s.progress, curveToBend (shape.releaseCurve, false)));
            }
            break;
        }

        case Stage::idle:
        default:
            s.level = 0.0f;
            s.progress = 0.0f;
            break;
    }

    return s.level;
}

void EnvelopeNode::process (const BlockContext& ctx)
{
    const float* gate = gateInput.resolve (ctx);
    const float* attack = attackInput.resolve (ctx);
    const float* decay = decayInput.resolve (ctx);
    const float* sustain = sustainInput.resolve (ctx);
    const float* release = releaseInput.resolve (ctx);
    float* out = envelopeOutput.buffer.getWritePointer (0);

    // -- MIDI: held, and whether a new note started this block (which
    // retriggers even while another note is still held) --
    const MidiState* notes = midiInput.midiSource();
    if (notes == nullptr && followMidi.load())
        notes = ctx.midi; // a patch from before MIDI sockets, not yet reloaded

    // A new note is a key held now that wasn't held last block. Comparing
    // "the current note" instead would also fire when a key of a chord is
    // let go and the current note falls back to one still held.
    bool midiHeld = false, midiNewNote = false;
    std::bitset<128> heldNow;
    if (notes != nullptr)
    {
        for (const int n : notes->getHeldNotes())
            if (juce::isPositiveAndBelow (n, 128))
                heldNow.set ((size_t) n);
        midiHeld = notes->isNoteHeld();
        // ...or a key pressed again this block (let go and pressed within
        // one block, it was held at both block edges).
        midiNewNote = midiHeld && ((heldNow & ~previousHeld).any() || notes->anyPressed());
    }
    previousHeld = heldNow;

    shapeAttack.store (attack[0], std::memory_order_relaxed);
    shapeDecay.store (decay[0], std::memory_order_relaxed);
    shapeSustain.store (sustain[0], std::memory_order_relaxed);
    shapeRelease.store (release[0], std::memory_order_relaxed);
    if (! restartOnEachNote.load (std::memory_order_relaxed))
        midiNewNote = false; // only the gate opening (the first key) starts it

    const bool gateUsed = gateInput.mode.load() != InputSourceMode::constant || gate[0] > gateThreshold;
    const int holdSamples = (int) (gateHoldMs * 0.001 * sampleRate);
    Shape shape = getShape(); // the curves; times and sustain per sample below
    switching = moveSwitch (ctx);

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        // The gate: MIDI, or signal at Gate (held briefly so audio counts as steady).
        bool signalOn = false;
        if (gateUsed)
        {
            if (std::abs (gate[i]) > gateThreshold)
                samplesSinceSignal = 0;
            else if (samplesSinceSignal < (1 << 30))
                ++samplesSinceSignal;
            signalOn = samplesSinceSignal <= holdSamples;
        }

        const bool gateOpen = midiHeld || signalOn;
        const bool retrigger = (gateOpen && ! gateWasOpen) || (i == 0 && midiNewNote && gateWasOpen);
        gateWasOpen = gateOpen;

        shape.attackMs = attack[i];
        shape.decayMs = decay[i];
        shape.sustain = sustain[i];
        shape.releaseMs = release[i];
        out[i] = advance (state, gateOpen, retrigger, shape, sampleRate);
        if (isOffInPart())
            out[i] = unshaped (state, out[i], gateOpen, switching, i, ctx.numSamples, sampleRate);
    }

    displayStage.store ((int) state.stage, std::memory_order_relaxed);
    displayLevel.store (state.level, std::memory_order_relaxed);
    displayProgress.store (juce::jlimit (0.0f, 1.0f, state.progress), std::memory_order_relaxed);
}

} // namespace gallium
