#include "Node.h"
#include "MidiState.h"

#include <cmath>
#include <utility>

namespace gallium
{

void InputPort::prepare (int newMaxBlockSize)
{
    scratch.setSize (1, newMaxBlockSize, false, false, true);
    steadySamples = 0;
}

const float* InputPort::steady (float value, int n) noexcept
{
    if (n > steadySamples || ! juce::exactlyEqual (value, steadyValue))
    {
        juce::FloatVectorOperations::fill (scratch.getWritePointer (0), value, n);
        steadyValue = value;
        steadySamples = n;
    }
    return scratch.getReadPointer (0);
}

void InputPort::releaseMacro() noexcept
{
    if (mode.load() == InputSourceMode::macro)
    {
        if (const auto* macro = macroSource.load(); macro != nullptr && ! signalOnly)
            constantValue = macroRangeMin.load() + macro->value.load() * (macroRangeMax.load() - macroRangeMin.load());
        mode = InputSourceMode::constant; // before the macro goes: until then the audio thread reads it
    }
    macroSource = nullptr;
}

InputPort::Shown InputPort::getShown() const noexcept
{
    const auto steadyAt = [] (float v) { return Shown { v, v, v }; };

    switch (mode.load (std::memory_order_relaxed))
    {
        case InputSourceMode::macro:
        {
            const float lo = macroRangeMin.load (std::memory_order_relaxed), hi = macroRangeMax.load (std::memory_order_relaxed);
            const auto* macro = macroSource.load (std::memory_order_acquire);
            return steadyAt (macro != nullptr ? lo + macro->value.load (std::memory_order_relaxed) * (hi - lo) : lo);
        }

        case InputSourceMode::connection:
        case InputSourceMode::midi:
            if (seen.load (std::memory_order_acquire))
                return { seenNow.load (std::memory_order_relaxed), seenLow.load (std::memory_order_relaxed), seenHigh.load (std::memory_order_relaxed) };
            break;

        case InputSourceMode::constant:
            break;
    }
    return steadyAt (constantValue.load (std::memory_order_relaxed));
}

void InputPort::watch (const InputPort& running, int numSamples, juce::uint32 nowMs) noexcept
{
    float first = running.steadyValue, last = first, travel = 0.0f;
    juce::Range<float> range (first, first);

    const auto runningMode = running.mode.load (std::memory_order_relaxed);
    if (runningMode == InputSourceMode::connection)
    {
        const auto* src = running.sourceNode.load (std::memory_order_acquire);
        const int outIdx = running.sourceOutputIndex.load (std::memory_order_relaxed);
        if (src == nullptr || ! juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
            return;
        const auto& buffer = src->outputs[(size_t) outIdx]->buffer;
        if (numSamples <= 0 || buffer.getNumSamples() < numSamples)
            return;
        const float* values = buffer.getReadPointer (0);
        first = values[0];
        last = values[numSamples - 1];
        range = juce::FloatVectorOperations::findMinAndMax (values, numSamples);
        for (int i = 1; i < numSamples; ++i)
            travel += std::abs (values[i] - values[i - 1]);
    }
    else if (runningMode != InputSourceMode::midi)
    {
        return;
    }

    if (! std::isfinite (range.getStart()) || ! std::isfinite (range.getEnd()))
        return;

    if (! std::exchange (watching, true))
    {
        watchStart = nowMs;
        watchLast = first;
        watchTravel = 0.0f;
        watchLow = range.getStart();
        watchHigh = range.getEnd();
    }
    watchLow = juce::jmin (watchLow, range.getStart());
    watchHigh = juce::jmax (watchHigh, range.getEnd());
    watchTravel += std::abs (first - watchLast) + travel;
    watchLast = last;

    if (nowMs - watchStart < watchMs)
        return;
    watching = false;

    // Gone from one place to another, or back and forth on the way? One way
    // only, it has travelled just as far as its ends are apart. (Where it
    // started and stopped says nothing: a fast wave can do that anywhere.)
    const bool wobbles = watchTravel > 1.5f * (watchHigh - watchLow);
    seenNow.store (last, std::memory_order_relaxed);
    seenLow.store (wobbles ? watchLow : last, std::memory_order_relaxed);
    seenHigh.store (wobbles ? watchHigh : last, std::memory_order_relaxed);
    seen.store (true, std::memory_order_release);
}

InputPort::Side InputPort::sideCalled (const juce::String& portName)
{
    for (const auto& word : juce::StringArray::fromTokens (portName.toLowerCase(), " _-", {}))
    {
        if (word == "left" || word == "l")
            return Side::left;
        if (word == "right" || word == "r")
            return Side::right;
    }
    return Side::both;
}

const float* InputPort::resolveUnwired (const BlockContext& ctx)
{
    switch (mode.load (std::memory_order_relaxed))
    {
        case InputSourceMode::connection:
        {
            // Dangling/mid-rewire connection -- fall back to silence rather
            // than risk reading from an invalid index.
            return steady (0.0f, ctx.numSamples);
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

            return steady (value, ctx.numSamples);
        }

        case InputSourceMode::macro:
        {
            float value = macroRangeMin.load (std::memory_order_relaxed);

            if (auto* macro = macroSource.load (std::memory_order_acquire))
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
                    steadySamples = 0;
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

            return steady (value, ctx.numSamples);
        }

        case InputSourceMode::constant:
        default:
        {
            return steady (constantValue.load (std::memory_order_relaxed), ctx.numSamples);
        }
    }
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
    if (const int longest = juce::jmin (newMaxBlockSize, BlockContext::longestPiece); sides.getNumSamples() != longest)
    {
        sides.setSize (2, longest, false, false, true);
        sides.clear();
    }
}

void OutputPort::fill (float value) noexcept
{
    juce::FloatVectorOperations::fill (buffer.getWritePointer (0), value, buffer.getNumSamples());
}

void OutputPort::mixSides (int numSamples) noexcept
{
    jassert (numSamples <= sides.getNumSamples());
    const float *left = sides.getReadPointer (0), *right = sides.getReadPointer (1);
    float* both = buffer.getWritePointer (0);
    for (int i = 0; i < numSamples; ++i)
        both[i] = 0.5f * (left[i] + right[i]);
    stereo.store (true, std::memory_order_relaxed);
}

float OutputPort::getMagnitude (int numSamples) const noexcept
{
    return isStereo() ? juce::jmax (sides.getMagnitude (0, 0, numSamples), sides.getMagnitude (1, 0, numSamples))
                      : buffer.getMagnitude (0, 0, numSamples);
}

Node::Node (juce::String nodeId, juce::String name)
    : id (std::move (nodeId)), displayName (std::move (name))
{
}

void Node::prepare (double newSampleRate, int newMaxBlockSize)
{
    sampleRate = newSampleRate;
    maxBlockSize = newMaxBlockSize;
    prepared = true;

    for (auto& in : inputs)
        in->prepare (newMaxBlockSize);

    for (auto& out : outputs)
        out->prepare (newMaxBlockSize);
}

Node::Switching Node::moveSwitch (const BlockContext& ctx) noexcept
{
    const float target = off.load (std::memory_order_relaxed) ? 1.0f : 0.0f;
    if (! std::exchange (hasRun, true))
        offAmount = target;
    const float from = offAmount, most = (float) ((double) ctx.numSamples / juce::jmax (1.0, ctx.sampleRate * 0.01));
    offAmount += juce::jlimit (-most, most, target - from);
    return { from, offAmount };
}

void Node::fadeOff (const BlockContext& ctx, bool inputIsIn) noexcept
{
    if (switchesItself())
    {
        hasRun = true;
        return;
    }

    const auto [from, to] = moveSwitch (ctx);
    if (from <= 0.0f && to <= 0.0f)
        return;

    const int n = ctx.numSamples;
    const bool isOff = from >= 1.0f && to >= 1.0f;
    auto* through = inputIsIn ? inputWhenOff() : nullptr;
    for (auto& out : outputs)
    {
        auto* in = std::exchange (through, nullptr); // only for the first
        if (out->kind.load (std::memory_order_relaxed) == SignalKind::midi || out->buffer.getNumSamples() < n)
            continue;

        const bool stereo = (out->isStereo() && ! isOff) || (in != nullptr && in->isStereo());
        for (int side = 0; side < (stereo ? 2 : 1); ++side)
        {
            float* const written = stereo ? out->sides.getWritePointer (side) : out->buffer.getWritePointer (0);
            const float* wet = stereo && ! out->isStereo() ? out->buffer.getReadPointer (0) : written;
            const float* dry = in == nullptr ? nullptr : stereo ? in->resolveSide (ctx, side) : in->resolve (ctx);
            if (isOff && dry != nullptr)
                juce::FloatVectorOperations::copy (written, dry, n);
            else if (isOff)
                juce::FloatVectorOperations::clear (written, n);
            else
                for (int i = 0; i < n; ++i)
                    written[i] = wet[i] + ((dry != nullptr ? dry[i] : 0.0f) - wet[i]) * (from + (to - from) * (float) (i + 1) / (float) n);
        }
        if (stereo)
            out->mixSides (n);
        else
            out->setMono();
    }
}

InputPort& Node::addInput (const juce::String& portName)
{
    auto port = std::make_unique<InputPort>();
    port->name = portName;
    port->side = InputPort::sideCalled (portName);
    inputs.push_back (std::move (port));
    return *inputs.back();
}

InputPort& Node::addSignalInput (const juce::String& portName)
{
    auto& port = addInput (portName);
    port.signalOnly = true;
    return port;
}

InputPort& Node::addRecordingInput (const juce::String& portName)
{
    auto& port = addSignalInput (portName);
    port.recorded = true;
    return port;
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

    if (auto* src = sourceNode.load (std::memory_order_acquire))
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
    port->prepare (BlockContext::longestPiece); // now: it can be wired to something that's playing before anything prepares this
    outputs.push_back (std::move (port));
    return *outputs.back();
}

} // namespace gallium
