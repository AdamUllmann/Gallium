#pragma once

#include "../Graph/Node.h"

#include <cmath>

namespace gallium
{

/**
    Writes down what's wired into it. Never part of a patch: Graph/Resample.cpp
    puts one in the copy it plays to make a recording.
*/
class RecordingTapNode : public Node
{
public:
    RecordingTapNode (juce::String nodeId, int numChannels, int numFrames)
        : Node (std::move (nodeId), "Recording"), recording (numChannels, numFrames)
    {
        recording.clear();
        for (int ch = 0; ch < numChannels; ++ch)
            addSignalInput (ch == 0 ? "Left" : "Right");
    }

    bool canBeOff() const noexcept override { return false; }

    void process (const BlockContext& ctx) override
    {
        const int n = juce::jmin (ctx.numSamples, recording.getNumSamples() - written);
        if (n <= 0)
            return; // that's all of it
        for (int ch = 0; ch < recording.getNumChannels(); ++ch)
        {
            const float* from = inputs[(size_t) ch]->resolve (ctx);
            float* to = recording.getWritePointer (ch, written);
            for (int i = 0; i < n; ++i)
                to[i] = std::isfinite (from[i]) ? from[i] : 0.0f;
        }
        written += n;
    }

    juce::AudioBuffer<float> recording;

private:
    int written = 0;
};

} // namespace gallium
