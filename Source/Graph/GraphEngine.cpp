#include "GraphEngine.h"
#include "RecentEdits.h"
#include "../Nodes/DelayNode.h"
#include "../Nodes/FeedbackNode.h"
#include "../Nodes/FilterNode.h"

#include <algorithm>

namespace gallium
{

void GraphEngine::prepare (double newSampleRate, int)
{
    sampleRate = newSampleRate;
    midiState.reset();
    pieceMidi.ensureSize (2048);   // so splitting a block never allocates on the audio thread
    samplesProcessed = 0;

    for (size_t n = 0; n < meterDecayForLength.size(); ++n)
        meterDecayForLength[n] = (float) std::exp (-(double) n / (sampleRate * 0.15));
}

void GraphEngine::rebuild (const NodeGraph& graph)
{
    // Only the new ones: the others may be playing as this runs.
    //
    // collectRunnableNodes(), not getNodes(): every subgraph's own inner
    // nodes (and its input stage) are scheduled by compile() too, and need
    // their buffers sized just the same.
    for (auto& n : graph.collectRunnableNodes())
    {
        if (! n->isPreparedFor (sampleRate, BlockContext::longestPiece)) // no piece is longer, whatever the host's blocks are
            n->prepare (sampleRate, BlockContext::longestPiece);
        for (auto& out : n->outputs)
            out->level.store (0.0f, std::memory_order_relaxed); // a graph that can't run (a cycle) shows no signal
    }

    auto seq = graph.compile();

    // What's left out (Node::idle) hasn't heard any notes end meanwhile: it
    // starts afresh when it's needed again. Nothing is running it now.
    for (auto& n : graph.collectRunnableNodes())
    {
        const bool idle = std::find (seq->leftOut.begin(), seq->leftOut.end(), n.get()) != seq->leftOut.end();
        if (n->idle && ! idle)
            n->reset();
        n->idle = idle;
    }

    const std::lock_guard<std::mutex> guard (handover);
    if (owned != nullptr)
        retired.push_back ({ owned, juce::Time::getMillisecondCounter() });
    owned = seq;
    live.store (seq.get());
    freeRetired();
}

RenderSequence* GraphEngine::acquireForAudio() noexcept
{
    // Hazard pointer: mark it, then make sure it's still the live one -- if
    // the message thread published another in between, it may already have
    // checked `inUse` and be about to free this one, so take the new one.
    RenderSequence* seq = live.load();
    for (;;)
    {
        inUse.store (seq);
        RenderSequence* again = live.load();
        if (again == seq)
            return seq;
        seq = again;
    }
}

void GraphEngine::freeRetired()
{
    // With `handover` held. Anything replaced that the audio thread isn't running
    // can go -- it can't pick it up again, since `live` no longer holds it.
    // Not at once, though: it keeps its macros alive too, and the audio thread
    // may have been about to write to one (MacroParameterPool::syncFromHost()).
    RenderSequence* busy = inUse.load();
    const auto now = juce::Time::getMillisecondCounter();
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [busy, now] (const Retired& r) { return r.sequence.get() != busy && now - r.since > 250u; }),
                   retired.end());
}

namespace
{
    bool changesNotes (const juce::MidiBuffer& events)
    {
        for (const auto metadata : events)
        {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOnOrOff() || msg.isAllNotesOff() || msg.isAllSoundOff())
                return true;
        }
        return false;
    }

    /** Where a piece should end for the patch's Arpeggiators, if before `stop`. */
    int endForNoteSchedulers (const RenderSequence& seq, const juce::MidiBuffer& events, const TransportState& transport,
                              int start, int stop)
    {
        // What comes after a key going up or down is known once the nodes
        // have seen it, so that piece is as short as it can be.
        if (changesNotes (events))
            return start + 1;

        for (const auto* node : seq.noteSchedulers)
            stop = juce::jmin (stop, start + juce::jlimit (1, stop - start, node->samplesToNextNote (transport)));
        return stop;
    }
}

void GraphEngine::process (juce::AudioBuffer<float>& output,
                            juce::AudioBuffer<float>* input,
                            const juce::MidiBuffer& midiMessages,
                            const TransportState& transport,
                            juce::MidiBuffer* playedByHand)
{
    const int total = output.getNumSamples();

    // Split the block at each MIDI event, so a note starts on the sample the
    // host put it on rather than at the start of the block (up to a whole
    // block late, and a different amount at every buffer size), and at every
    // controlInterval boundary of the running sample count (see process()'s
    // comment in the header). Events at the same position share a piece;
    // events past the end of the block (a host shouldn't send them) join the
    // last piece.
    RenderSequence* seq = acquireForAudio();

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

        TransportState pieceTransport = transport;
        if (transport.isPlaying)
            pieceTransport.ppqPosition += start * ppqPerSample;

        if (seq != nullptr && ! seq->noteSchedulers.empty())
            stop = endForNoteSchedulers (*seq, pieceMidi, pieceTransport, start, stop);
        const int length = stop - start;

        juce::AudioBuffer<float> outPiece (output.getArrayOfWritePointers(), output.getNumChannels(), start, length);

        juce::AudioBuffer<float> inPiece;
        const bool inputCovers = input != nullptr && input->getNumSamples() >= stop;
        if (inputCovers)
            inPiece.setDataToReferTo (input->getArrayOfWritePointers(), input->getNumChannels(), start, length);

        processPiece (seq, outPiece, inputCovers ? &inPiece : input, pieceMidi, pieceTransport, playedByHand, meterTimeMs, start == 0, stop == total,
                      (samplesProcessed + (juce::uint64) start) % (juce::uint64) controlInterval == 0);
        start = stop;
    }

    samplesProcessed += (juce::uint64) juce::jmax (0, total);
    releaseFromAudio();
}

void GraphEngine::processPiece (RenderSequence* seq,
                                 juce::AudioBuffer<float>& output,
                                 juce::AudioBuffer<float>* input,
                                 const juce::MidiBuffer& midiMessages,
                                 const TransportState& transport,
                                 juce::MidiBuffer* playedByHand,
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
    ctx.playedByHand = playedByHand;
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

    const bool measureLevels = OutputPort::watchers.load (std::memory_order_relaxed) > 0;
    const bool anyDeferred = ! seq->deferredIndices.empty();
    for (size_t k = 0; k < seq->order.size(); ++k)
    {
        auto& node = seq->order[k];
        const bool inputComesLater = anyDeferred && seq->deferInput[k];
        if (inputComesLater)
            node->processBeforeInput (ctx);   // closes a feedback loop: history now, input below
        else
            node->process (ctx);
        node->applySwitch (ctx, ! inputComesLater);

        if (! measureLevels)
            continue;

        for (auto& in : node->inputs)
            if (! in->acceptsMidi && ! in->signalOnly)
                in->watch (*in, ctx.numSamples, nowMs);

        for (auto& out : node->outputs)
        {
            if (out->buffer.getNumChannels() == 0 || out->buffer.getNumSamples() < ctx.numSamples)
                continue;

            const auto peak = out->getMagnitude (ctx.numSamples);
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
    // On the message thread the sequence it owns is safe to use as is; on
    // any other (a host may call this from its audio thread, between blocks)
    // it goes through the same hazard pointer as process().
    const bool messageThread = juce::MessageManager::existsAndIsCurrentThread();
    RenderSequence* seq = messageThread ? owned.get() : acquireForAudio();

    if (seq != nullptr)
        for (auto& n : seq->order)
            n->reset();

    if (! messageThread)
        releaseFromAudio();

    midiState.reset();
    samplesProcessed = 0;
}

void GraphEngine::restartLoops()
{
    if (auto* seq = acquireForAudio())
        for (auto& n : seq->order)
            if (dynamic_cast<DelayNode*> (n.get()) != nullptr || dynamic_cast<FeedbackNode*> (n.get()) != nullptr || dynamic_cast<FilterNode*> (n.get()) != nullptr)
                n->reset();
    releaseFromAudio();
}

void GraphEngine::timerCallback()
{
    std::shared_ptr<RenderSequence> current;
    {
        const std::lock_guard<std::mutex> guard (handover);
        freeRetired();
        current = owned;
    }

    // Settings edited since: at once after an edit, else once a second.
    if (! RecentEdits::any() && ++quietTicks < timerHz)
        return;
    quietTicks = 0;

    if (current != nullptr)
        for (auto& g : current->voiceGroups)
            g->syncSettings();
}

void GraphEngine::shareRecordings()
{
    if (owned != nullptr)
        for (auto& g : owned->voiceGroups)
            g->shareRecordings();
}

juce::String GraphEngine::getLastError() const
{
    const std::lock_guard<std::mutex> guard (handover);
    return owned != nullptr ? owned->error : juce::String();
}

} // namespace gallium
