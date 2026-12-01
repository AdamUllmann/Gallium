#include "RangeNode.h"

#include <cmath>

namespace gallium
{

RangeNode::RangeNode (juce::String nodeId)
    : Node (std::move (nodeId), "Range"),
      valueInput (addInput ("Input")),
      minInput (addInput ("Min")),
      maxInput (addInput ("Max")),
      midInput (addInput ("Mid")),
      output (addOutput ("Out", SignalKind::value))
{
    minInput.constantValue = 0.0f;
    maxInput.constantValue = 1.0f;
    midInput.constantValue = 0.5f;
}

void RangeNode::process (const BlockContext& ctx)
{
    const float* in = valueInput.resolve (ctx);
    const float* minVal = minInput.resolve (ctx);
    const float* maxVal = maxInput.resolve (ctx);
    const float* midVal = midInput.resolve (ctx);
    float* out = output.buffer.getWritePointer (0);

    const bool useLog = getLogMode();
    const float lnHalf = std::log (0.5f); // computed once per block, not per sample -- it never changes

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float lo = minVal[i];
        const float hi = maxVal[i];
        const float span = hi - lo;

        // No meaningful range at all -- the output can only ever be that
        // single value, regardless of Input or Mid.
        if (std::abs (span) < 1.0e-9f)
        {
            out[i] = lo;
            continue;
        }

        const float t = juce::jlimit (0.0f, 1.0f, (in[i] + 1.0f) * 0.5f);

        if (! useLog)
        {
            out[i] = lo + span * t;
            continue;
        }

        // Same "skew from midpoint" shape as
        // juce::Slider::setSkewFactorFromMidPoint(), just computed per
        // sample here instead of once for a UI control -- see this
        // class's own doc comment for what was verified before porting
        // this to C++. midFraction is clamped well short of 0 or 1 so an
        // out-of-range Mid still produces a finite skew rather than
        // log(0) or log(a negative number).
        const float midFraction = juce::jlimit (0.001f, 0.999f, (midVal[i] - lo) / span);
        const float skew = std::log (midFraction) / lnHalf;
        const float shaped = std::pow (t, skew);
        out[i] = lo + span * shaped;
    }
}

} // namespace gallium
