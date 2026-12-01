#include "ConstantNode.h"

namespace gallium
{

ConstantNode::ConstantNode (juce::String nodeId)
    : Node (std::move (nodeId), "Constant"),
      valueInput (addInput ("Value")),
      output (addOutput ("Out", SignalKind::value))
{
    valueInput.constantValue = 1.0f; // preserves this node's old default (its bare atomic used to start at 1.0f too)
}

void ConstantNode::process (const BlockContext& ctx)
{
    const float* resolved = valueInput.resolve (ctx);
    juce::FloatVectorOperations::copy (output.buffer.getWritePointer (0), resolved, ctx.numSamples);
}

} // namespace gallium
