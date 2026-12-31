#include "AudioInputNode.h"

namespace gallium
{

AudioInputNode::AudioInputNode (juce::String nodeId)
    : Node (std::move (nodeId), "Audio In"),
      leftOutput (addOutput ("Left", SignalKind::audio)),
      rightOutput (addOutput ("Right", SignalKind::audio)),
      stereoOutput (addOutput ("Stereo", SignalKind::audio))
{
}

void AudioInputNode::process (const BlockContext& ctx)
{
    float* left = leftOutput.buffer.getWritePointer (0);
    float* right = rightOutput.buffer.getWritePointer (0);
    const int n = ctx.numSamples;

    if (ctx.hostInput == nullptr || ctx.hostInput->getNumChannels() <= 0)
    {
        leftOutput.buffer.clear (0, n);
        rightOutput.buffer.clear (0, n);
        stereoOutput.buffer.clear (0, n);
        stereoOutput.setMono();
        return;
    }

    auto& in = *ctx.hostInput;
    const int numHostChannels = in.getNumChannels();

    const float* leftSrc = in.getReadPointer (0);
    for (int i = 0; i < n; ++i)
        left[i] = leftSrc[i];

    // Falls back to the same (only) channel the host gave us if it only
    // provided mono -- reading past the end of what's actually there
    // would be an out-of-bounds access.
    const float* rightSrc = in.getReadPointer (numHostChannels > 1 ? 1 : 0);
    for (int i = 0; i < n; ++i)
        right[i] = rightSrc[i];

    if (numHostChannels > 1)
    {
        juce::FloatVectorOperations::copy (stereoOutput.sides.getWritePointer (0), left, n);
        juce::FloatVectorOperations::copy (stereoOutput.sides.getWritePointer (1), right, n);
        stereoOutput.mixSides (n);
    }
    else
    {
        juce::FloatVectorOperations::copy (stereoOutput.buffer.getWritePointer (0), left, n);
        stereoOutput.setMono();
    }
}

} // namespace gallium
