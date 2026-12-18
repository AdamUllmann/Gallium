#include "GraphEngine.h"

namespace gallium
{

void GraphEngine::prepare (double newSampleRate, int newMaxBlockSize)
{
    sampleRate = newSampleRate;
    maxBlockSize = newMaxBlockSize;
    midiState.reset();
    pieceMidi.ensureSize (2048);   // so splitting a block never allocates on the audio thread
    samplesProcessed = 0;

    for (size_t n = 0; n < meterDecayForLength.size(); ++n)
        meterDecayForLength[n] = (float) std::exp (-(double) n / (sampleRate * 0.15));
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
    {
        n->prepare (sampleRate, maxBlockSize);
        for (auto& out : n->outputs)
            out->level.store (0.0f, std::memory_order_relaxed); // a graph that can't run (a cycle) shows no signal
    }

    auto seq = graph.compile();

    const juce::SpinLock::ScopedLockType lock (sequenceLock);
    currentSequence = seq;
}

void GraphEngine::process (juce::AudioBuffer<float>& output,
                            juce::AudioBuffer<float>* input,
                            const juce::MidiBuffer& midiMessages,
                            const TransportState& transport)
{
    const int total = output.getNumSamples();

    // Split the block at each MIDI event, so a note starts on the sample the
    // host put it on rather than at the start of the block (up to a whole
    // block late, and a different amount at every buffer size), and at every
    // controlInterval boundary of the running sample count (see process()'s
    // comment in the header). Events at the same position share a piece;
    // events past the end of the block (a host shouldn't send them) join the
    // last piece.
    std::shared_ptr<RenderSequence> seq;
    {
        const juce::SpinLock::ScopedLockType lock (sequenceLock);
        seq = currentSequence;
    }

    const auto meterTimeMs = juce::Time::getMillisecondCounter();
    const double ppqPerSample = transport.bpm / (60.0 * sampleRate);
    auto next = midiMessages.cbegin();
    const auto end = midiMessages.cend();
    int start = 0;

    while (start < total)
    {
        pieceMidi.clear();
        while (next != end && ((*next).samplePosition <= start || (*next).samplePosition >= total))
        {
            pieceMidi.addEvent ((*next).getMessage(), 0);
            ++next;
        }

        const int toGrid = controlInterval - (int) ((samplesProcessed + (juce::uint64) start) % (juce::uint64) controlInterval);
        int stop = juce::jmin (total, start + toGrid);
        if (next != end)
            stop = juce::jlimit (start + 1, stop, (*next).samplePosition);
        const int length = stop - start;

        juce::AudioBuffer<float> outPiece (output.getArrayOfWritePointers(), output.getNumChannels(), start, length);

        juce::AudioBuffer<float> inPiece;
        const bool inputCovers = input != nullptr && input->getNumSamples() >= stop;
        if (inputCovers)
            inPiece.setDataToReferTo (input->getArrayOfWritePointers(), input->getNumChannels(), start, length);

        TransportState pieceTransport = transport;
        if (transport.isPlaying)
            pieceTransport.ppqPosition += start * ppqPerSample;

        processPiece (seq, outPiece, inputCovers ? &inPiece : input, pieceMidi, pieceTransport, meterTimeMs, start == 0, stop == total,
                      (samplesProcessed + (juce::uint64) start) % (juce::uint64) controlInterval == 0);
        start = stop;
    }

    samplesProcessed += (juce::uint64) juce::jmax (0, total);
}

void GraphEngine::processPiece (const std::shared_ptr<RenderSequence>& seq,
                                 juce::AudioBuffer<float>& output,
                                 juce::AudioBuffer<float>* input,
                                 const juce::MidiBuffer& midiMessages,
                                 const TransportState& transport,
                                 juce::uint32 meterTimeMs,
                                 bool firstPieceOfBlock,
                                 bool lastPieceOfBlock,
                                 bool startsOnGrid)
{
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
    ctx.blockIndex = ++blockCounter;
    ctx.sampleRate = sampleRate;
    ctx.midi = &midiState;
    ctx.midiEvents = &midiMessages;
    ctx.transport = &transport;
    ctx.hostInput = input;
    ctx.hostOutput = &output;

    // Signal levels for the editor's cables (OutputPort::level): a peak
    // per output per block, held and decaying over ~150 ms so a cable
    // doesn't flicker between blocks.
    const auto nowMs = meterTimeMs;
    const auto decay = ctx.numSamples < (int) meterDecayForLength.size()
                         ? meterDecayForLength[(size_t) ctx.numSamples]
                         : (float) std::exp (-(double) ctx.numSamples / (sampleRate * 0.15));
    ctx.meterTimeMs = nowMs;
    ctx.meterDecay = decay;
    ctx.firstPieceOfBlock = firstPieceOfBlock;
    ctx.startsOnGrid = startsOnGrid;
    ctx.lastPieceOfBlock = lastPieceOfBlock;

    const bool anyDeferred = ! seq->deferredIndices.empty();
    for (size_t k = 0; k < seq->order.size(); ++k)
    {
        auto& node = seq->order[k];
        if (anyDeferred && seq->deferInput[k])
            node->processBeforeInput (ctx);   // closes a feedback loop: history now, input below
        else
            node->process (ctx);

        for (auto& out : node->outputs)
        {
            if (out->buffer.getNumChannels() == 0 || out->buffer.getNumSamples() < ctx.numSamples)
                continue;

            const auto peak = out->buffer.getMagnitude (0, 0, ctx.numSamples);
            const auto held = out->level.load (std::memory_order_relaxed) * decay;
            out->level.store (std::isfinite (peak) ? juce::jmax (peak, held) : held, std::memory_order_relaxed);
            out->levelTimeMs.store (nowMs, std::memory_order_relaxed);

            // An `either` output is a value if it holds steady (a constant,
            // or a macro) or is far louder than sound gets. Silence says
            // nothing either way, so it keeps what it was.
            if (lastPieceOfBlock && out->kind == SignalKind::either && peak > 1.0e-6f && std::isfinite (peak))
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax (out->buffer.getReadPointer (0), ctx.numSamples);
                const bool steady = range.getLength() <= 1.0e-5f * juce::jmax (1.0f, peak);
                out->carriesValue.store (steady || peak > 4.0f, std::memory_order_relaxed);
            }
        }
    }

    // Feedback loops closed through a Delay: now that everything feeding
    // them has run, each takes in this piece's input.
    for (const auto k : seq->deferredIndices)
        seq->order[k]->finishDeferredInput (ctx);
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
    samplesProcessed = 0;
}

void GraphEngine::timerCallback()
{
    std::shared_ptr<RenderSequence> seq;
    {
        const juce::SpinLock::ScopedLockType lock (sequenceLock);
        seq = currentSequence;
    }

    if (seq != nullptr)
        for (auto& g : seq->voiceGroups)
            g->syncSettings();
}

juce::String GraphEngine::getLastError() const
{
    const juce::SpinLock::ScopedLockType lock (sequenceLock);
    return currentSequence != nullptr ? currentSequence->error : juce::String();
}

} // namespace gallium
