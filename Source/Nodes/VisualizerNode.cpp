#include "VisualizerNode.h"

namespace gallium
{

VisualizerNode::VisualizerNode (juce::String nodeId)
    : Node (std::move (nodeId), "Visualizer"),
      leftInput (addSignalInput ("Left")),
      rightInput (addSignalInput ("Right"))
{
    ring.clear();
}

void VisualizerNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);
}

void VisualizerNode::process (const BlockContext& ctx)
{
    const float* left = leftInput.resolve (ctx);
    const float* right = rightInput.resolve (ctx);

    int pos = writePos.load (std::memory_order_relaxed);
    auto* destLeft = ring.getWritePointer (0);
    auto* destRight = ring.getWritePointer (1);

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        destLeft[pos] = left[i];
        destRight[pos] = right[i];
        pos = (pos + 1) % ringSize;
    }

    writePos.store (pos, std::memory_order_release);
}

int VisualizerNode::readLatest (float* destinationLeft, float* destinationRight, int numSamplesRequested) const
{
    const int n = juce::jmin (numSamplesRequested, ringSize);
    const int pos = writePos.load (std::memory_order_acquire);
    const auto* srcLeft = ring.getReadPointer (0);
    const auto* srcRight = ring.getReadPointer (1);

    for (int i = 0; i < n; ++i)
    {
        const int idx = ((pos - n + i) % ringSize + ringSize) % ringSize;
        destinationLeft[i] = srcLeft[idx];
        destinationRight[i] = srcRight[idx];
    }

    return n;
}

} // namespace gallium
