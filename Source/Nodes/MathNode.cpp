#include "MathNode.h"

#include <cmath>

namespace gallium
{

namespace
{
    // A NaN or Inf reaching the audio output is a real hazard, not just a
    // wrong sample -- see MathNode.h's class comment for why the jlimit()
    // clamp already in AudioOutputNode doesn't catch it. Every operation
    // below funnels its result through this before writing it out.
    float sanitize (float x) noexcept
    {
        return std::isfinite (x) ? x : 0.0f;
    }

    // See MathNode.h: for a negative base, std::pow is only genuinely
    // undefined (NaN) when the exponent is non-integer -- for an integer
    // exponent it's already well-defined and sign-correct (negative^even
    // is positive, negative^odd is negative), so this only overrides
    // std::pow in the one case where it actually needs to be.
    float safePower (float base, float exponent) noexcept
    {
        if (base < 0.0f)
        {
            const bool exponentIsInteger = std::floor (exponent) == exponent;
            if (! exponentIsInteger)
                return sanitize (-std::pow (-base, exponent));
        }

        return sanitize (std::pow (base, exponent));
    }

    // Below this magnitude, treat the divisor as zero rather than let the
    // result spike toward +-infinity. See MathNode.h for why this is more
    // generous than "the smallest representable nonzero float" would be.
    constexpr float minDivisorMagnitude = 0.001f;
}

MathNode::MathNode (juce::String nodeId)
    : Node (std::move (nodeId), "Math"),
      inputA (addInput ("A")),
      inputB (addInput ("B")),
      result (addOutput ("Result"))
{
}

void MathNode::process (const BlockContext& ctx)
{
    const float* a = inputA.resolve (ctx);
    const float* b = inputB.resolve (ctx);
    float* out = result.buffer.getWritePointer (0);

    switch (getOperation())
    {
        case Operation::add:
            for (int i = 0; i < ctx.numSamples; ++i)
                out[i] = sanitize (a[i] + b[i]);
            break;

        case Operation::subtract:
            for (int i = 0; i < ctx.numSamples; ++i)
                out[i] = sanitize (a[i] - b[i]);
            break;

        case Operation::multiply:
            for (int i = 0; i < ctx.numSamples; ++i)
                out[i] = sanitize (a[i] * b[i]);
            break;

        case Operation::divide:
            for (int i = 0; i < ctx.numSamples; ++i)
                out[i] = std::abs (b[i]) > minDivisorMagnitude ? sanitize (a[i] / b[i]) : 0.0f;
            break;

        case Operation::modulo:
            for (int i = 0; i < ctx.numSamples; ++i)
                out[i] = std::abs (b[i]) > minDivisorMagnitude ? sanitize (std::fmod (a[i], b[i])) : 0.0f;
            break;

        case Operation::power:
            for (int i = 0; i < ctx.numSamples; ++i)
                out[i] = safePower (a[i], b[i]);
            break;
    }
}

} // namespace gallium
