#include "EnvelopeNode.h"

#include "../Graph/MidiState.h"

#include <cmath>

namespace gallium
{

EnvelopeNode::EnvelopeNode (juce::String nodeId)
    : Node (std::move (nodeId), "Envelope"),
      midiInput (addMidiInput()),
      gateInput (addInput ("Gate")),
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
    stage = Stage::idle;
    level = 0.0f;
    stageStartLevel = 0.0f;
    samplesSinceSignal = 1 << 30;
    gateWasOpen = false;
    previousHeld.reset();
    displayStage.store ((int) Stage::idle);
    displayLevel.store (0.0f);
    displayProgress.store (0.0f);
}

float EnvelopeNode::releaseCoefficient (float timeMs) const noexcept
{
    const double samples = (double) timeMs * 0.001 * sampleRate;
    return samples < 1.0 ? 0.0f : (float) std::exp (std::log (0.01) / samples);
}

float EnvelopeNode::advance (Stage& stage, float& level, bool gateOpen, bool retrigger,
                             const Shape& shape, double sr) noexcept
{
    const auto coefficient = [sr] (float ms)
    {
        const double samples = (double) juce::jlimit (0.0f, maxTimeMs, ms) * 0.001 * sr;
        return samples < 1.0 ? 0.0f : (float) std::exp (std::log (0.01) / samples);
    };

    if (retrigger || (gateOpen && stage == Stage::idle))
        stage = Stage::attack;
    else if (! gateOpen && stage != Stage::idle && stage != Stage::release)
        stage = Stage::release;

    const float sustainLevel = juce::jlimit (0.0f, 1.0f, shape.sustain);

    switch (stage)
    {
        case Stage::attack:
        {
            const float samples = juce::jlimit (0.0f, maxTimeMs, shape.attackMs) * 0.001f * (float) sr;
            level = samples < 1.0f ? 1.0f : level + 1.0f / samples;
            if (level >= 1.0f) { level = 1.0f; stage = Stage::decay; }
            break;
        }
        case Stage::decay:
            level = sustainLevel + (level - sustainLevel) * coefficient (shape.decayMs);
            if (std::abs (level - sustainLevel) < 1.0e-4f) { level = sustainLevel; stage = Stage::sustain; }
            break;
        case Stage::sustain:
            level = sustainLevel;
            break;
        case Stage::release:
            level *= coefficient (shape.releaseMs);
            if (level < 1.0e-4f) { level = 0.0f; stage = Stage::idle; }
            break;
        case Stage::idle:
        default:
            level = 0.0f;
            break;
    }
    return level;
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
        midiNewNote = midiHeld && (heldNow & ~previousHeld).any();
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
    float progress = 0.0f;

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

        if (retrigger)
        {
            stage = Stage::attack;
            stageStartLevel = level;
        }
        else if (! gateOpen && stage != Stage::idle && stage != Stage::release)
        {
            stage = Stage::release;
            stageStartLevel = level;
        }

        const float sustainLevel = juce::jlimit (0.0f, 1.0f, sustain[i]);

        switch (stage)
        {
            case Stage::attack:
            {
                const float samples = juce::jlimit (0.0f, maxTimeMs, attack[i]) * 0.001f * (float) sampleRate;
                level = samples < 1.0f ? 1.0f : level + 1.0f / samples;
                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::decay;
                    stageStartLevel = 1.0f;
                }
                progress = (level - stageStartLevel) / juce::jmax (1.0e-6f, 1.0f - stageStartLevel);
                break;
            }

            case Stage::decay:
            {
                const float c = releaseCoefficient (juce::jlimit (0.0f, maxTimeMs, decay[i]));
                level = sustainLevel + (level - sustainLevel) * c;
                if (std::abs (level - sustainLevel) < 1.0e-4f)
                {
                    level = sustainLevel;
                    stage = Stage::sustain;
                }
                progress = 1.0f - std::abs (level - sustainLevel) / juce::jmax (1.0e-6f, std::abs (stageStartLevel - sustainLevel));
                break;
            }

            case Stage::sustain:
                level = sustainLevel; // follows Sustain if it moves while held
                progress = 0.5f;
                break;

            case Stage::release:
            {
                const float c = releaseCoefficient (juce::jlimit (0.0f, maxTimeMs, release[i]));
                level *= c;
                if (level < 1.0e-4f)
                {
                    level = 0.0f;
                    stage = Stage::idle;
                }
                progress = 1.0f - level / juce::jmax (1.0e-6f, stageStartLevel);
                break;
            }

            case Stage::idle:
            default:
                level = 0.0f;
                progress = 0.0f;
                break;
        }

        out[i] = level;
    }

    displayStage.store ((int) stage, std::memory_order_relaxed);
    displayLevel.store (level, std::memory_order_relaxed);
    displayProgress.store (juce::jlimit (0.0f, 1.0f, progress), std::memory_order_relaxed);
}

} // namespace gallium
