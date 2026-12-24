#include "ShaperNode.h"

#include <cmath>
#include <utility>

namespace gallium
{

namespace
{
    // A steep half-band filter: flat to 0.45 of the lower sample rate, 69 dB down from 0.55.
    constexpr double chainA[4] = { 0.07711507983241622, 0.4820706250610472, 0.7968204713315797, 0.9412514277740471 };
    constexpr double chainB[4] = { 0.2659685265210946, 0.6651041532634957, 0.8841015085506159, 0.9820054141886075 };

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
    upA = upB = downA = downB = {};
    fresh = silent = true;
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
void ShaperNode::run (const BlockContext& ctx, const Shape&) noexcept
{
    const float* in = audioInput.resolve (ctx);
    const float* driveDb = driveInput.resolve (ctx);
    const float* bias = biasInput.resolve (ctx);
    float* out = audioOutput.buffer.getWritePointer (0);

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
        double bent[2];
        const double up[2] = { upA.run (chainA, x), upB.run (chainB, x) };
        for (int k = 0; k < 2; ++k)
        {
            const double u = up[k] * gain + b;
            const double integral = Shape::integral (u);
            if (std::exchange (fresh, false))
            {
                lastBent = b;
                lastIntegral = Shape::integral (b);
            }
            const double step = u - lastBent;
            bent[k] = (std::abs (step) > 1.0e-5 ? (integral - lastIntegral) / step : Shape::at (0.5 * (u + lastBent))) - atRest;
            lastBent = u;
            lastIntegral = integral;
        }
        out[i] = (float) (0.5 * (downB.run (chainB, bent[0]) + downA.run (chainA, bent[1])));
    }
}

void ShaperNode::process (const BlockContext& ctx)
{
    const auto in = juce::FloatVectorOperations::findMinAndMax (audioInput.resolve (ctx), ctx.numSamples);
    const bool nothingIn = juce::exactlyEqual (in.getStart(), 0.0f) && juce::exactlyEqual (in.getEnd(), 0.0f);

    if (OutputPort::watchers.load (std::memory_order_relaxed) > 0)
    {
        const float reach = juce::jmax (-in.getStart(), in.getEnd());
        displayPeak.store (juce::jmax (std::isfinite (reach) ? reach : 0.0f, displayPeak.load (std::memory_order_relaxed) * ctx.meterDecay),
                           std::memory_order_relaxed);
    }

    // Silence costs nothing, once the filters have emptied.
    if (nothingIn && silent)
    {
        audioOutput.buffer.clear (0, 0, ctx.numSamples);
        return;
    }

    const auto now = getCurve();
    if (now != lastCurve)
        fresh = true;
    lastCurve = now;

    switch (now)
    {
        case Curve::tube: run (ctx, Tube()); break;
        case Curve::hard: run (ctx, Hard()); break;
        case Curve::fold: run (ctx, Fold()); break;
        case Curve::soft: run (ctx, Soft()); break;
    }

    silent = nothingIn && audioOutput.buffer.getMagnitude (0, 0, ctx.numSamples) < 1.0e-7f;
    fresh = fresh || silent;
}

} // namespace gallium
