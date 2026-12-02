#include "RandomNode.h"

namespace gallium
{

RandomNode::RandomNode (juce::String nodeId)
    : Node (std::move (nodeId), "Random"),
      output (addOutput ("Out", SignalKind::value)),
      randomGen (makeSeed (id))
{
}

juce::int64 RandomNode::makeSeed (const juce::String& nodeId)
{
    // A count of every RandomNode made, spread across the seed's bits:
    // copies of one subgraph share their inner nodes' ids, and a patch
    // builds them all within the same millisecond, so id and time alone
    // gave each copy the same seed -- and identical noise.
    static std::atomic<juce::uint64> made { 0 };
    const auto n = made.fetch_add (1, std::memory_order_relaxed) + 1;
    return (juce::int64) ((juce::uint64) nodeId.hashCode()
                          ^ (juce::uint64) juce::Time::getMillisecondCounterHiRes()
                          ^ (n * 0x9E3779B97F4A7C15ull));
}

void RandomNode::process (const BlockContext& ctx)
{
    float* out = output.buffer.getWritePointer (0);
    for (int i = 0; i < ctx.numSamples; ++i)
        out[i] = randomGen.nextFloat() * 2.0f - 1.0f; // nextFloat() is [0,1) -- rescale to this node's own [-1,1) convention
}

} // namespace gallium
