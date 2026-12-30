#include "ShaperNode.h"

#include <cmath>
#include <utility>

namespace gallium
{

namespace
{
    // Each curve, and its integral.
    struct Soft
    {
        static double at (double u) noexcept       { return std::tanh (u); }
        static double integral (double u) noexcept { const double a = std::abs (u); return a + std::log1p (std::exp (-2.0 * a)); } // ln cosh u, + ln 2
    };

    struct Tube
    {
        static constexpr double lower = 0.6; // as far as the bottom goes
        static double at (double u) noexcept { return u >= 0.0 ? 1.0 - std::exp (-u) : lower * std::tanh (u / lower); }
        static double integral (double u) noexcept
        {
            return u >= 0.0 ? u + std::exp (-u) - 1.0
                            : lower * lower * (Soft::integral (u / lower) - 0.6931471805599453);
        }
    };

    struct Hard
    {
        static double at (double u) noexcept       { return juce::jlimit (-1.0, 1.0, u); }
        static double integral (double u) noexcept { const double a = std::abs (u); return a <= 1.0 ? 0.5 * u * u : a - 0.5; }
    };

    struct Fold
    {
        static double at (double u) noexcept       { return std::sin (u); }
        static double integral (double u) noexcept { return -std::cos (u); }
    };

    double gainFor (float driveDb) noexcept
    {
        return juce::Decibels::decibelsToGain ((double) juce::jlimit (ShaperNode::minDriveDb, ShaperNode::maxDriveDb, driveDb), -200.0);
    }

    double limitBias (float bias) noexcept { return (double) juce::jlimit (-1.0f, 1.0f, bias); }
}

ShaperNode::ShaperNode (juce::String nodeId)
    : Node (std::move (nodeId), "Shaper"),
      audioInput (addSignalInput ("Audio In")),
      driveInput (addInput ("Drive")),
      biasInput (addInput ("Bias")),
      audioOutput (addOutput ("Out", SignalKind::audio))
{
    driveInput.constantValue = defaultDriveDb;
}

void ShaperNode::reset()
{
    state[0] = state[1] = {};
}

void ShaperNode::copyDisplayStateFrom (const Node& voice) noexcept
{
    if (auto* other = dynamic_cast<const ShaperNode*> (&voice))
        displayPeak.store (other->displayPeak.load (std::memory_order_relaxed), std::memory_order_relaxed);
}

float ShaperNode::shape (Curve curve, float input, float driveDb, float bias) noexcept
{
    const double u = (double) input * gainFor (driveDb), b = limitBias (bias);
    const auto bent = [u, b] (auto c) { return (float) (decltype (c)::at (u + b) - decltype (c)::at (b)); };
    switch (curve)
    {
        case Curve::tube: return bent (Tube());
        case Curve::hard: return bent (Hard());
        case Curve::fold: return bent (Fold());
        case Curve::soft: break;
    }
    return bent (Soft());
}

template <typename Shape>
void ShaperNode::run (const BlockContext& ctx, const Shape&, const float* in, float* out, State& s) noexcept
{
    const float* driveDb = driveInput.resolve (ctx);
    const float* bias = biasInput.resolve (ctx);

    float lastBias = 2.0f;
    double b = 0.0, atRest = 0.0;

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        if (! juce::exactlyEqual (driveDb[i], lastDrive))
        {
            lastDrive = driveDb[i];
            gain = gainFor (lastDrive);
        }
        if (! juce::exactlyEqual (bias[i], lastBias))
        {
            lastBias = bias[i];
            b = limitBias (lastBias);
            atRest = Shape::at (b);
        }

        const double x = std::isfinite (in[i]) ? (double) in[i] : 0.0;
        double bent[2], up[2];
        s.halfBand.up (x, up);
        for (int k = 0; k < 2; ++k)
        {
            const double u = up[k] * gain + b;
            const double integral = Shape::integral (u);
            if (std::exchange (s.fresh, false))
            {
                s.lastBent = b;
                s.lastIntegral = Shape::integral (b);
            }
            const double step = u - s.lastBent;
            bent[k] = (std::abs (step) > 1.0e-5 ? (integral - s.lastIntegral) / step : Shape::at (0.5 * (u + s.lastBent))) - atRest;
            s.lastBent = u;
            s.lastIntegral = integral;
        }
        out[i] = (float) s.halfBand.down (bent);
    }
}

void ShaperNode::process (const BlockContext& ctx)
{
    const auto now = getCurve();
    if (now != lastCurve)
        state[0].fresh = state[1].fresh = true;
    lastCurve = now;

    const bool stereo = audioInput.isStereo();
    if (stereo && ! wasStereo)
        state[1] = state[0]; // both go on from where the one was
    wasStereo = stereo;

    float reach = 0.0f;
    for (int side = 0; side < (stereo ? 2 : 1); ++side)
    {
        const float* in = stereo ? audioInput.resolveSide (ctx, side) : audioInput.resolve (ctx);
        float* out = stereo ? audioOutput.sides.getWritePointer (side) : audioOutput.buffer.getWritePointer (0);
        auto& s = state[side];

        const auto range = juce::FloatVectorOperations::findMinAndMax (in, ctx.numSamples);
        const bool nothingIn = juce::exactlyEqual (range.getStart(), 0.0f) && juce::exactlyEqual (range.getEnd(), 0.0f);
        reach = juce::jmax (reach, -range.getStart(), range.getEnd());

        // Silence costs nothing, once the filters have emptied.
        if (nothingIn && s.silent)
        {
            juce::FloatVectorOperations::clear (out, ctx.numSamples);
            continue;
        }

        switch (now)
        {
            case Curve::tube: run (ctx, Tube(), in, out, s); break;
            case Curve::hard: run (ctx, Hard(), in, out, s); break;
            case Curve::fold: run (ctx, Fold(), in, out, s); break;
            case Curve::soft: run (ctx, Soft(), in, out, s); break;
        }

        const auto left = juce::FloatVectorOperations::findMinAndMax (out, ctx.numSamples);
        s.silent = nothingIn && juce::jmax (-left.getStart(), left.getEnd()) < 1.0e-7f;
        s.fresh = s.fresh || s.silent;
    }

    if (stereo)
        audioOutput.mixSides (ctx.numSamples);
    else
        audioOutput.setMono();

    if (OutputPort::watchers.load (std::memory_order_relaxed) > 0)
        displayPeak.store (juce::jmax (std::isfinite (reach) ? reach : 0.0f, displayPeak.load (std::memory_order_relaxed) * ctx.meterDecay),
                           std::memory_order_relaxed);
}

} // namespace gallium
