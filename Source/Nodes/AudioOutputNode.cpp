#include "AudioOutputNode.h"

#include <cmath>

namespace gallium
{

namespace
{
    // Sanitizes NaN/Inf only -- deliberately *not* an amplitude clamp or
    // limiter. See AudioOutputNode.h's own comment for the reasoning:
    // this node no longer forces every sample into [-1, 1] at all, only
    // ever replaces a non-finite value (which should never legitimately
    // occur, but could from e.g. an unstable hand-wired feedback loop --
    // see the "Feedback loops" section of
    // docs/dev/NOTES_BY_CLAUDE.md) with silence, rather than let it reach the host.
    float sanitize (float x) noexcept
    {
        return std::isfinite (x) ? x : 0.0f;
    }
}

AudioOutputNode::AudioOutputNode (juce::String nodeId)
    : Node (std::move (nodeId), "Audio Out"),
      leftInput (addSignalInput ("Left")),
      rightInput (addSignalInput ("Right"))
{
}

void AudioOutputNode::process (const BlockContext& ctx)
{
    if (ctx.hostOutput == nullptr)
        return;

    const float* left = leftInput.resolve (ctx);
    const float* right = rightInput.resolve (ctx);

    auto& out = *ctx.hostOutput;
    const int numChannels = out.getNumChannels();
    const int n = ctx.numSamples;

    if (numChannels > 0)
        for (int i = 0; i < n; ++i)
            out.setSample (0, i, sanitize (left[i]));

    if (numChannels > 1)
        for (int i = 0; i < n; ++i)
            out.setSample (1, i, sanitize (right[i]));

    if (const auto [from, to] = moveSwitch (ctx); from > 0.0f || to > 0.0f)
        for (int ch = 0; ch < juce::jmin (2, numChannels); ++ch)
            out.applyGainRamp (ch, 0, n, 1.0f - from, 1.0f - to);

    // If the host's output bus somehow has more than two channels, mirror
    // L/R across the extras rather than leaving them silent.
    for (int ch = 2; ch < numChannels; ++ch)
        out.copyFrom (ch, 0, out, ch % 2, 0, n);
}

} // namespace gallium
