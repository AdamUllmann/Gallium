#include "RangeNode.h"

#include <cmath>

namespace gallium
{

RangeNode::RangeNode (juce::String nodeId)
    : Node (std::move (nodeId), "Range"),
      valueInput (addSignalInput ("Input")),
      minInput (addInput ("Min")),
      maxInput (addInput ("Max")),
      midInput (addInput ("Mid")),
      output (addOutput ("Out", SignalKind::value))
{
    minInput.constantValue = 0.0f;
    maxInput.constantValue = 1.0f;
    midInput.constantValue = 0.5f;
}

float RangeNode::map (float input, float lo, float hi, float mid, bool useLog, bool fromZero) noexcept
{
    const float span = hi - lo;
    if (std::abs (span) < 1.0e-9f)
        return lo; // no range at all: just that one value

    const float t = juce::jlimit (0.0f, 1.0f, fromZero ? input : (input + 1.0f) * 0.5f);
    if (! useLog)
        return lo + span * t;

    // Log: a power curve bent so that the middle (t = 0.5, input 0) lands on Mid. Mid
    // is kept just inside the range, so the curve never takes log(0).
    constexpr float lnHalf = -0.69314718f; // std::log (0.5f), without a function-local static's first-use guard
    const float midFraction = juce::jlimit (0.001f, 0.999f, (mid - lo) / span);
    const float skew = std::log (midFraction) / lnHalf;
    return lo + span * std::pow (t, skew);
}

void RangeNode::process (const BlockContext& ctx)
{
    const float* in = valueInput.resolve (ctx);
    const float* minVal = minInput.resolve (ctx);
    const float* maxVal = maxInput.resolve (ctx);
    const float* midVal = midInput.resolve (ctx);
    float* out = output.buffer.getWritePointer (0);

    const bool useLog = getLogMode(), from0 = isFromZero();

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        // The log curve is costly, and often nothing has moved since the last sample.
        const auto still = [i] (const float* x) { return juce::exactlyEqual (x[i], x[i - 1]); };
        const bool same = i > 0 && still (in) && still (minVal) && still (maxVal) && still (midVal);
        out[i] = same ? out[i - 1] : map (in[i], minVal[i], maxVal[i], midVal[i], useLog, from0);
    }

    if (ctx.numSamples > 0)
    {
        const int last = ctx.numSamples - 1;
        lastInput.store (in[last], std::memory_order_relaxed);
        lastMin.store (minVal[last], std::memory_order_relaxed);
        lastMax.store (maxVal[last], std::memory_order_relaxed);
        lastMid.store (midVal[last], std::memory_order_relaxed);
        hasRun.store (true, std::memory_order_relaxed);
    }
}

void RangeNode::copyDisplayStateFrom (const Node& voice) noexcept
{
    if (auto* other = dynamic_cast<const RangeNode*> (&voice))
    {
        lastInput.store (other->getLastInput(), std::memory_order_relaxed);
        lastMin.store (other->getLastMin(), std::memory_order_relaxed);
        lastMax.store (other->getLastMax(), std::memory_order_relaxed);
        lastMid.store (other->getLastMid(), std::memory_order_relaxed);
        hasRun.store (other->hasRunOnce(), std::memory_order_relaxed);
    }
}

} // namespace gallium
