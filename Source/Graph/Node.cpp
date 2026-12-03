#include "Node.h"

#include <cmath>
#include "MidiState.h"
#include "Macro.h"

namespace gallium
{

void InputPort::prepare (int newMaxBlockSize)
{
    scratch.setSize (1, newMaxBlockSize, false, false, true);
}

const float* InputPort::resolve (const BlockContext& ctx)
{
    switch (mode.load (std::memory_order_relaxed))
    {
        case InputSourceMode::connection:
        {
            if (auto* src = sourceNode.load (std::memory_order_relaxed))
            {
                const int outIdx = sourceOutputIndex.load (std::memory_order_relaxed);
                if (juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
                {
                    const auto& output = *src->outputs[(size_t) outIdx];
                    const float* signal = output.buffer.getReadPointer (0);

                    if (! (modulates.load (std::memory_order_relaxed) && hasKnob.load (std::memory_order_relaxed)))
                        return signal; // the cable sets the value

                    // The cable moves the knob: in the knob's own 0..1
                    // travel, then back to a value (see `modulates`).
                    const float lo = knobMin.load (std::memory_order_relaxed);
                    const float hi = knobMax.load (std::memory_order_relaxed);
                    const float skew = knobSkew.load (std::memory_order_relaxed);
                    const float depth = modDepth.load (std::memory_order_relaxed) * output.modulationScale;
                    const float span = hi - lo;
                    float* out = scratch.getWritePointer (0);

                    // The centre: a subgraph macro's per-sample signal, a
                    // macro's value, or the knob's own value.
                    auto* macro = macroSource.load (std::memory_order_relaxed);
                    const bool perSampleCentre = macro != nullptr && macro->signalActive.load (std::memory_order_relaxed)
                                                 && macro->signal.getNumSamples() >= ctx.numSamples;
                    const float base = knobProportion (knobCentre());

                    if (perSampleCentre)
                    {
                        const float mLo = macroRangeMin.load (std::memory_order_relaxed);
                        const float mSpan = macroRangeMax.load (std::memory_order_relaxed) - mLo;
                        const float* t = macro->signal.getReadPointer (0);
                        for (int i = 0; i < ctx.numSamples; ++i)
                            out[i] = knobValueAt (knobProportion (mLo + t[i] * mSpan) + depth * signal[i]);
                    }
                    else if (std::abs (skew - 1.0f) < 1.0e-6f)
                    {
                        for (int i = 0; i < ctx.numSamples; ++i)
                            out[i] = lo + span * juce::jlimit (0.0f, 1.0f, base + depth * signal[i]);
                    }
                    else
                    {
                        const float inverseSkew = 1.0f / skew;
                        for (int i = 0; i < ctx.numSamples; ++i)
                            out[i] = lo + span * std::pow (juce::jlimit (0.0f, 1.0f, base + depth * signal[i]), inverseSkew);
                    }

                    if (ctx.numSamples > 0)
                        lastModulated.store (out[ctx.numSamples - 1], std::memory_order_relaxed);
                    return scratch.getReadPointer (0);
                }
            }
            // Dangling/mid-rewire connection -- fall back to silence rather
            // than risk reading from an invalid index.
            scratch.clear (0, ctx.numSamples);
            return scratch.getReadPointer (0);
        }

        case InputSourceMode::midi:
        {
            float value = 0.0f;

            if (ctx.midi != nullptr)
            {
                switch (midiType.load (std::memory_order_relaxed))
                {
                    case MidiSourceType::noteFrequencyHz:    value = ctx.midi->getCurrentNoteFrequencyHz(); break;
                    case MidiSourceType::noteNumber:         value = (float) ctx.midi->getCurrentNote(); break;
                    case MidiSourceType::velocity:           value = ctx.midi->getVelocity(); break;
                    case MidiSourceType::pitchBendSemitones: value = ctx.midi->getPitchBendSemitones(); break;
                    case MidiSourceType::modWheel:           value = ctx.midi->getModWheel(); break;
                    case MidiSourceType::channelPressure:    value = ctx.midi->getChannelPressure(); break;
                    case MidiSourceType::controller:         value = ctx.midi->getCC (midiControllerNumber.load (std::memory_order_relaxed)); break;
                }
            }

            juce::FloatVectorOperations::fill (scratch.getWritePointer (0), value, ctx.numSamples);
            return scratch.getReadPointer (0);
        }

        case InputSourceMode::macro:
        {
            float value = macroRangeMin.load (std::memory_order_relaxed);

            if (auto* macro = macroSource.load (std::memory_order_relaxed))
            {
                const float lo = macroRangeMin.load (std::memory_order_relaxed);
                const float hi = macroRangeMax.load (std::memory_order_relaxed);

                // A subgraph macro, driven per sample by the parent
                // Subgraph node's matching input -- see Macro::signal.
                if (macro->signalActive.load (std::memory_order_relaxed)
                    && macro->signal.getNumSamples() >= ctx.numSamples)
                {
                    const float* t = macro->signal.getReadPointer (0);
                    float* out = scratch.getWritePointer (0);
                    const float span = hi - lo;
                    for (int i = 0; i < ctx.numSamples; ++i)
                        out[i] = lo + t[i] * span;
                    return scratch.getReadPointer (0);
                }

                const float t = macro->value.load (std::memory_order_relaxed);
                value = lo + t * (hi - lo);
            }
            // Dangling macroSource (the macro was removed but this port's
            // mode was somehow never reset -- shouldn't happen given
            // NodeGraph::removeMacro()'s own cleanup, but resolve() never
            // trusts a pointer without checking it first) falls back to
            // this port's own macroRangeMin, matching the "silence/fallback
            // rather than a crash" contract every other mode here follows.

            juce::FloatVectorOperations::fill (scratch.getWritePointer (0), value, ctx.numSamples);
            return scratch.getReadPointer (0);
        }

        case InputSourceMode::constant:
        default:
        {
            juce::FloatVectorOperations::fill (
                scratch.getWritePointer (0), constantValue.load (std::memory_order_relaxed), ctx.numSamples);
            return scratch.getReadPointer (0);
        }
    }
}

float InputPort::knobProportion (float value) const noexcept
{
    const float lo = knobMin.load (std::memory_order_relaxed);
    const float hi = knobMax.load (std::memory_order_relaxed);
    if (std::abs (hi - lo) < 1.0e-12f)
        return 0.0f;
    const float p = juce::jlimit (0.0f, 1.0f, (value - lo) / (hi - lo));
    const float skew = knobSkew.load (std::memory_order_relaxed);
    return std::abs (skew - 1.0f) < 1.0e-6f ? p : std::pow (p, skew);
}

float InputPort::knobValueAt (float proportion) const noexcept
{
    const float lo = knobMin.load (std::memory_order_relaxed);
    const float hi = knobMax.load (std::memory_order_relaxed);
    const float skew = knobSkew.load (std::memory_order_relaxed);
    const float p = juce::jlimit (0.0f, 1.0f, proportion);
    return lo + (hi - lo) * (std::abs (skew - 1.0f) < 1.0e-6f ? p : std::pow (p, 1.0f / skew));
}

void InputPort::attachMacro (Macro* macro, float rangeMin, float rangeMax) noexcept
{
    macroRangeMin = rangeMin;
    macroRangeMax = rangeMax;
    macroSource = macro;
    const bool cableMovesKnob = mode.load() == InputSourceMode::connection && modulates.load();
    if (! cableMovesKnob)
        mode = InputSourceMode::macro;
}

void InputPort::detachMacro() noexcept
{
    macroSource = nullptr;
    if (mode.load() == InputSourceMode::macro)
        mode = InputSourceMode::constant;
}

float InputPort::knobCentre() const noexcept
{
    if (auto* macro = knobMacro())
    {
        const float lo = macroRangeMin.load (std::memory_order_relaxed);
        return lo + macro->value.load (std::memory_order_relaxed) * (macroRangeMax.load (std::memory_order_relaxed) - lo);
    }
    return constantValue.load (std::memory_order_relaxed);
}

void InputPort::copyModulationFrom (const InputPort& other) noexcept
{
    modDepth.store (other.modDepth.load (std::memory_order_relaxed), std::memory_order_relaxed);
    knobMin.store (other.knobMin.load (std::memory_order_relaxed), std::memory_order_relaxed);
    knobMax.store (other.knobMax.load (std::memory_order_relaxed), std::memory_order_relaxed);
    knobSkew.store (other.knobSkew.load (std::memory_order_relaxed), std::memory_order_relaxed);
    hasKnob.store (other.hasKnob.load (std::memory_order_relaxed), std::memory_order_relaxed);
    modulates.store (other.modulates.load (std::memory_order_relaxed), std::memory_order_relaxed);
}

void OutputPort::prepare (int newMaxBlockSize)
{
    // Silent until written: a loop through a Delay reads its last node's
    // output from the block before, so on the very first block (or after
    // the buffer grows) that has to be zeros, not whatever was in memory --
    // which could be a huge value that then rings around the loop. Only
    // when it's (re)allocated, so a rebuild doesn't drop a block from a
    // loop that's already running.
    const bool fresh = buffer.getNumChannels() != 1 || buffer.getNumSamples() != newMaxBlockSize;
    buffer.setSize (1, newMaxBlockSize, false, false, true);
    if (fresh)
        buffer.clear();
}

Node::Node (juce::String nodeId, juce::String name)
    : id (std::move (nodeId)), displayName (std::move (name))
{
}

void Node::prepare (double newSampleRate, int newMaxBlockSize)
{
    sampleRate = newSampleRate;
    maxBlockSize = newMaxBlockSize;

    for (auto& in : inputs)
        in->prepare (newMaxBlockSize);

    for (auto& out : outputs)
        out->prepare (newMaxBlockSize);
}

InputPort& Node::addInput (const juce::String& portName)
{
    auto port = std::make_unique<InputPort>();
    port->name = portName;
    inputs.push_back (std::move (port));
    return *inputs.back();
}

InputPort& Node::addMidiInput (const juce::String& portName)
{
    auto& port = addInput (portName);
    port.acceptsMidi = true;
    return port;
}

const MidiState* InputPort::midiSource() const noexcept
{
    if (! acceptsMidi || mode.load (std::memory_order_relaxed) != InputSourceMode::connection)
        return nullptr;

    if (auto* src = sourceNode.load (std::memory_order_relaxed))
    {
        const int outIdx = sourceOutputIndex.load (std::memory_order_relaxed);
        if (juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
        {
            const auto& out = *src->outputs[(size_t) outIdx];
            if (out.kind.load (std::memory_order_relaxed) == SignalKind::midi)
                return out.midiData;
        }
    }
    return nullptr;
}

OutputPort& Node::addOutput (const juce::String& portName, SignalKind kind)
{
    auto port = std::make_unique<OutputPort>();
    port->name = portName;
    port->kind = kind;
    port->carriesValue.store (kind == SignalKind::value);
    outputs.push_back (std::move (port));
    return *outputs.back();
}

} // namespace gallium
