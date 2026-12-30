#include "MathNode.h"

#include <cmath>
#include <cstring>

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

    // sanitize() for a whole buffer. A number that isn't finite has every
    // exponent bit set, so one pass over the bits (which the compiler does
    // many samples at a time) finds whether there's anything to put right.
    void sanitize (float* x, int n) noexcept
    {
        juce::uint32 bad = 0;
        for (int i = 0; i < n; ++i)
        {
            juce::uint32 bits;
            std::memcpy (&bits, x + i, sizeof (bits));
            bad |= (bits & 0x7f800000u) == 0x7f800000u ? 1u : 0u;
        }
        if (bad != 0)
            for (int i = 0; i < n; ++i)
                x[i] = sanitize (x[i]);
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

    // The exponents that turn up everywhere (squares, roots, one over a
    // root) without std::pow, which costs many times more. The sign rules
    // are safePower()'s.
    bool isQuickExponent (float exponent) noexcept
    {
        return juce::exactlyEqual (exponent, 2.0f) || juce::exactlyEqual (std::abs (exponent), 0.5f);
    }

    float quickPower (float base, float exponent) noexcept
    {
        if (juce::exactlyEqual (exponent, 2.0f))
            return sanitize (base * base);

        const double size = std::abs ((double) base);
        const double root = juce::exactlyEqual (exponent, 0.5f) ? std::sqrt (size) : 1.0 / std::sqrt (size);
        return sanitize ((float) (base < 0.0f ? -root : root));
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
    if (inputA.isStereo() || inputB.isStereo())
    {
        for (int side = 0; side < 2; ++side)
            work (inputA.resolveSide (ctx, side), inputB.resolveSide (ctx, side), result.sides.getWritePointer (side), ctx.numSamples);
        result.mixSides (ctx.numSamples);
        return;
    }
    result.setMono();
    work (inputA.resolve (ctx), inputB.resolve (ctx), result.buffer.getWritePointer (0), ctx.numSamples);
}

void MathNode::work (const float* a, const float* b, float* out, int numSamples) const noexcept
{
    switch (getOperation())
    {
        case Operation::add:
            juce::FloatVectorOperations::add (out, a, b, numSamples);
            sanitize (out, numSamples);
            break;

        case Operation::subtract:
            juce::FloatVectorOperations::subtract (out, a, b, numSamples);
            sanitize (out, numSamples);
            break;

        case Operation::multiply:
            juce::FloatVectorOperations::multiply (out, a, b, numSamples);
            sanitize (out, numSamples);
            break;

        case Operation::divide:
            for (int i = 0; i < numSamples; ++i)
                out[i] = std::abs (b[i]) > minDivisorMagnitude ? sanitize (a[i] / b[i]) : 0.0f;
            break;

        case Operation::modulo:
            for (int i = 0; i < numSamples; ++i)
                out[i] = std::abs (b[i]) > minDivisorMagnitude ? sanitize (std::fmod (a[i], b[i])) : 0.0f;
            break;

        case Operation::power:
            for (int i = 0; i < numSamples; ++i)
            {
                if (i > 0 && juce::exactlyEqual (a[i], a[i - 1]) && juce::exactlyEqual (b[i], b[i - 1]))
                    out[i] = out[i - 1]; // nothing has moved
                else if (isQuickExponent (b[i]))
                    out[i] = quickPower (a[i], b[i]);
                else
                    out[i] = safePower (a[i], b[i]);
            }
            break;
    }
}

} // namespace gallium
