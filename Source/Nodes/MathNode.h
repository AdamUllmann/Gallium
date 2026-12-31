#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    Sample-by-sample binary math on two audio-rate signals -- either input
    can be a constant, a connection, or MIDI-driven, same as any InputPort.

    Fully implemented, with a few audio-safety decisions worth knowing
    about (all in MathNode.cpp):
      - Division and modulo output silence, rather than +-infinity or NaN,
        when the divisor's magnitude drops below a small threshold. This
        matters more than it might sound like it should: B is very often
        another audio-rate signal (e.g. an oscillator), which crosses zero
        every single cycle -- without this, that crossing would produce a
        full-scale spike on every cycle, not a rare edge case.
      - Power uses a plain std::pow for everything except one specific
        case: a negative base with a non-integer exponent, which is
        genuinely undefined (NaN) in the reals -- and audio signals
        routinely go negative (a plain oscillator swings -1..1), so a raw
        std::pow between two oscillators would hit that case constantly.
        For an integer exponent, negative bases are already well-defined
        and sign-correct (negative^even is positive, negative^odd stays
        negative) and are left completely alone; only the genuinely
        undefined case falls back to a "signed power" (the magnitude
        raised to the exponent, with the original sign reapplied).
      - Every operation's result is also sanitised against NaN/Inf as a
        final safety net. This isn't redundant with the two points above:
        neither reliably gets caught by anything downstream --
        AudioOutputNode's clamp included, since IEEE 754 comparisons
        against NaN are always false, so a NaN clamped against [-1, 1]
        comes out as NaN, unchanged.
*/
class MathNode : public Node
{
public:
    enum class Operation : int
    {
        add = 0,
        subtract,
        multiply,
        divide,
        modulo,
        power
        // TODO(gallium): factorial was in the original spec too. It only
        // makes sense on one operand (not a binary op like the rest), so it
        // likely wants its own unary node rather than living here.
    };

    explicit MathNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;

    void setOperation (Operation op) noexcept { operation.store ((int) op, std::memory_order_relaxed); }
    Operation getOperation() const noexcept { return (Operation) operation.load (std::memory_order_relaxed); }

    InputPort& inputA;
    InputPort& inputB;
    OutputPort& result;

private:
    void work (const float* a, const float* b, float* out, int numSamples) const noexcept;

    std::atomic<int> operation { (int) Operation::add };
};

} // namespace gallium
