#include "GraphEngine.h"

namespace gallium
{

void GraphEngine::prepare (double newSampleRate, int newMaxBlockSize)
{
    sampleRate = newSampleRate;
    maxBlockSize = newMaxBlockSize;
    midiState.reset();
}

void GraphEngine::rebuild (const NodeGraph& graph)
{
    // Rebuilds are infrequent (structural edits only), so re-preparing every
    // node here rather than tracking a per-node "already prepared" flag is a
    // deliberate simplicity-over-micro-optimisation choice.
    //
    // collectRunnableNodes(), not getNodes(): every subgraph's own inner
    // nodes (and its input stage) are scheduled by compile() too, and need
    // their buffers sized just the same.
    for (auto& n : graph.collectRunnableNodes())
        n->prepare (sampleRate, maxBlockSize);

    auto seq = graph.compile();

    const juce::SpinLock::ScopedLockType lock (sequenceLock);
    currentSequence = seq;
}

void GraphEngine::process (juce::AudioBuffer<float>& output,
                            juce::AudioBuffer<float>* input,
                            const juce::MidiBuffer& midiMessages,
                            const TransportState& transport)
{
    std::shared_ptr<RenderSequence> seq;
    {
        const juce::SpinLock::ScopedLockType lock (sequenceLock);
        seq = currentSequence;
    }

    midiState.processBlock (midiMessages);

    if (seq == nullptr || ! seq->valid)
    {
        // No valid graph to run at all -- silence is the conservative
        // fallback here, since nothing else is going to write to `output`
        // in this case and a host isn't guaranteed to have zeroed it
        // itself first.
        output.clear();
        return;
    }

    // Deliberately NOT cleared here (unlike the invalid-graph case above).
    // A valid graph is expected to reach AudioOutputNode, which
    // unconditionally overwrites every sample of every channel of
    // `output` itself (unconnected inputs resolve to silence rather than
    // skipping the write -- see its own process()), so there's nothing
    // left for an upfront clear to protect against here -- it would just
    // be wasted work on the audio thread.
    //
    // This also used to matter for a second, more serious reason:
    // GalliumAudioProcessor::processBlock() used to pass `input` as a
    // view directly aliasing the same underlying memory as `output`
    // (which is exactly how a host's in-place processing convention
    // works for a plain insert effect -- the buffer that arrives already
    // contains that track's live audio, and the plugin's job is to
    // overwrite it with its own result). Clearing `output` here, before
    // any node had run, would have silently wiped that audio out before
    // AudioInputNode -- reading the same aliased memory via ctx.hostInput
    // -- ever got a chance to see it, muting whatever was already playing
    // on the track. GalliumAudioProcessor now passes a genuine copy
    // instead specifically to remove that dependency entirely (see its
    // own processBlock()), but GraphEngine doesn't assume that of every
    // caller, or that AudioInputNode and AudioOutputNode are even
    // connected to each other (the graph's topological sort only actually
    // orders the two relative to each other when they are) -- not
    // clearing here is the conservative choice on both counts, not
    // specific to how this one caller happens to behave today.
    BlockContext ctx;
    ctx.numSamples = output.getNumSamples();
    ctx.sampleRate = sampleRate;
    ctx.midi = &midiState;
    ctx.transport = &transport;
    ctx.hostInput = input;
    ctx.hostOutput = &output;

    for (auto& node : seq->order)
        node->process (ctx);
}

void GraphEngine::reset()
{
    std::shared_ptr<RenderSequence> seq;
    {
        const juce::SpinLock::ScopedLockType lock (sequenceLock);
        seq = currentSequence;
    }

    if (seq != nullptr)
        for (auto& n : seq->order)
            n->reset();

    midiState.reset();
}

juce::String GraphEngine::getLastError() const
{
    const juce::SpinLock::ScopedLockType lock (sequenceLock);
    return currentSequence != nullptr ? currentSequence->error : juce::String();
}

} // namespace gallium
