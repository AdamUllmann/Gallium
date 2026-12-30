#include "GraphIONodes.h"

namespace gallium
{

GraphInputNode::GraphInputNode (juce::String nodeId)
    : Node (std::move (nodeId), "Graph Input"),
      output (addOutput ("Out"))
{
}

void GraphInputNode::setMidi (bool shouldBeMidi)
{
    midi = shouldBeMidi;
    output.kind = shouldBeMidi ? SignalKind::midi : SignalKind::either;
}

void GraphInputNode::process (const BlockContext& ctx)
{
    // Inside a subgraph, SubgraphInputStage has already written the
    // parent's signal into `output` earlier this block (compile() orders
    // the stage first) -- nothing left to do but consume the flag. With
    // nothing feeding it (this graph is the root, or is being run on its
    // own), output the default value instead.
    if (fedThisBlock)
    {
        fedThisBlock = false;
        return;
    }

    if (output.kind.load (std::memory_order_relaxed) == SignalKind::midi)
    {
        // Nothing feeding a MIDI input: no notes.
        output.midiData = nullptr;
        output.buffer.clear (0, ctx.numSamples);
        return;
    }

    output.setMono();
    juce::FloatVectorOperations::fill (output.buffer.getWritePointer (0),
                                        defaultValue.load (std::memory_order_relaxed), ctx.numSamples);
}

GraphOutputNode::GraphOutputNode (juce::String nodeId)
    : Node (std::move (nodeId), "Graph Output"),
      input (addSignalInput ("In"))
{
}

} // namespace gallium
