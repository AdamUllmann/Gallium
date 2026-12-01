#include "RandomNode.h"

namespace gallium
{

RandomNode::RandomNode (juce::String nodeId)
    : Node (std::move (nodeId), "Random"),
      output (addOutput ("Out", SignalKind::value)),
      randomGen ((juce::int64) id.hashCode() ^ (juce::int64) juce::Time::getMillisecondCounterHiRes())
{
}

void RandomNode::process (const BlockContext& ctx)
{
    float* out = output.buffer.getWritePointer (0);
    for (int i = 0; i < ctx.numSamples; ++i)
        out[i] = randomGen.nextFloat() * 2.0f - 1.0f; // nextFloat() is [0,1) -- rescale to this node's own [-1,1) convention
}

} // namespace gallium
