#include "DelayNode.h"
#include "../Graph/TempoSync.h"
#include "../Graph/TransportState.h"

#include <cmath>

namespace gallium
{

DelayNode::DelayNode (juce::String nodeId)
    : Node (std::move (nodeId), "Delay"),
      audioInput (addSignalInput ("In")),
      timeInput (addInput ("Time")),
      audioOutput (addOutput ("Out", SignalKind::audio))
{
    timeInput.constantValue = 300.0f; // a clearly audible slap-delay default
}

void DelayNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);

    // +4 samples of margin so the interpolated read (which looks one
    // sample past the truncated read position) never walks past what
    // maxDelayMs actually needs.
    const int requiredRingSize = juce::jmax (4, (int) std::ceil (maxDelayMs * 0.001 * newSampleRate)) + 4;

    // Only reallocates (and therefore only clears) when the required
    // size actually changes -- the very first prepare(), or a genuine
    // sample-rate change. GraphEngine::rebuild() re-prepares every
    // node on *every* structural graph edit (see its own comments for
    // why), so if this ran unconditionally, adding an unrelated node
    // anywhere on the canvas would silently wipe every delay line's
    // history -- exactly the kind of fragile behaviour that made a
    // cruder "just force the topological order" approach a bad idea
    // to begin with.
    ring.setSize (requiredRingSize);
}

void DelayNode::reset()
{
    ring.clear();
    stereoLeft = 0;
}

void DelayNode::followSides() noexcept
{
    if (audioInput.isStereo())
    {
        if (stereoLeft == 0)
            ring.makeStereo();
        stereoLeft = ring.size;
    }
}

void DelayNode::countDownStereo (int numSamples) noexcept
{
    if (stereoLeft > 0 && (stereoLeft = juce::jmax (0, stereoLeft - numSamples)) == 0)
        ring.makeMono();
}

void DelayNode::process (const BlockContext& ctx)
{
    render (ctx, false);
}

void DelayNode::finishDeferredInput (const BlockContext& ctx)
{
    // This piece's input, now that the loop feeding it has run, written
    // where render (ctx, true) left off.
    followSides();
    const float *left = audioInput.resolveSide (ctx, 0), *right = stereoLeft > 0 ? audioInput.resolveSide (ctx, 1) : nullptr;
    for (int i = 0; i < ctx.numSamples; ++i)
    {
        ring.left[ring.writePos] = left[i];
        if (right != nullptr)
            ring.right[ring.writePos] = right[i];
        ring.advance();
    }
    countDownStereo (ctx.numSamples);
}

void DelayNode::render (const BlockContext& ctx, bool deferred)
{
    // Published unconditionally (regardless of mode) so the UI's live
    // BPM-mode readout has an accurate tempo the moment it's needed,
    // rather than a stale default from before BPM mode was selected.
    const double bpm = ctx.transport != nullptr ? ctx.transport->bpm : 120.0;
    lastKnownBpm.store (bpm, std::memory_order_relaxed);

    if (! deferred)
        followSides();
    const bool stereo = stereoLeft > 0;
    const float *in = deferred ? nullptr : audioInput.resolveSide (ctx, 0), *inRight = deferred || ! stereo ? nullptr : audioInput.resolveSide (ctx, 1);
    const float* timeRaw = timeInput.resolve (ctx);
    float* out = stereo ? audioOutput.sides.getWritePointer (0) : audioOutput.buffer.getWritePointer (0);
    float* outRight = stereo ? audioOutput.sides.getWritePointer (1) : nullptr;

    const TimeMode mode = getTimeMode();
    const float maxSamplesInRing = (float) (ring.size - 4); // matches the safety margin reserved in prepare()

    // Fixed-size stack array: no allocation on the audio thread.
    double msCandidates[TempoSync::maxCandidates];
    int numMsCandidates = 0;
    bool useAnchoredDirect = false;
    float anchoredDelaySamples = 0.0f;

    if (mode == TimeMode::bpm)
    {
        // Direct, no-search computation only applies to a plain on-node
        // constant with "Live tempo" off -- a connection or MIDI input has
        // no single "chosen length" to anchor to in the first place, and
        // gets the search-based path below regardless of the flag.
        const bool isConstantInput = timeInput.mode.load (std::memory_order_relaxed) == InputSourceMode::constant;
        useAnchoredDirect = isConstantInput && ! getFollowLiveTempo();

        if (useAnchoredDirect)
        {
            if (! hasAnchoredLength.load (std::memory_order_relaxed))
            {
                // Lazy one-time self-initialization: derive an anchor from
                // wherever the raw constant currently sits, snapped once
                // against a live-tempo candidate set. Covers e.g. a saved
                // patch being loaded and played before its editor has ever
                // been opened, where nothing else would have set an
                // anchor yet -- audio can run before any UI exists at all.
                double initDurations[TempoSync::maxCandidates];
                const int initN = TempoSync::collectDurationsInSeconds (
                    bpm, getSyncStraight(), getSyncTriplet(), getSyncDotted(), initDurations);

                double initMsCandidates[TempoSync::maxCandidates];
                int numInitCandidates = 0;
                for (int i = 0; i < initN; ++i)
                    initMsCandidates[numInitCandidates++] = initDurations[i] * 1000.0;

                const double rawConstantMs = (double) timeInput.constantValue.load (std::memory_order_relaxed);
                const double snappedMs = TempoSync::snapToNearest (rawConstantMs, initMsCandidates, numInitCandidates);
                const double derivedLength = (snappedMs > 0.0 && bpm > 0.0) ? (snappedMs * 0.001 * bpm / 60.0) : 1.0;

                anchoredLengthInQuarterNotes.store (derivedLength, std::memory_order_relaxed);
                hasAnchoredLength.store (true, std::memory_order_relaxed);
            }

            const double anchoredLength = anchoredLengthInQuarterNotes.load (std::memory_order_relaxed);
            const double anchoredMs = (anchoredLength > 0.0 && bpm > 0.0) ? (1000.0 * (60.0 / bpm) * anchoredLength) : 0.0;
            const float clampedAnchoredMs = juce::jlimit (0.0f, maxDelayMs, (float) anchoredMs);
            anchoredDelaySamples = clampedAnchoredMs * 0.001f * (float) ctx.sampleRate;
        }
        else
        {
            double durationsSeconds[TempoSync::maxCandidates];
            const int n = TempoSync::collectDurationsInSeconds (
                bpm, getSyncStraight(), getSyncTriplet(), getSyncDotted(), durationsSeconds);

            for (int i = 0; i < n; ++i)
                msCandidates[numMsCandidates++] = durationsSeconds[i] * 1000.0;
        }
    }

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        // Write first, then read from the *same* writePos below -- this is
        // what makes a 0-sample delay a transparent pass-through (reading
        // writePos immediately after writing it returns exactly what was
        // just written) rather than stale content from a full lap around
        // the ring buffer ago, which is what read-then-write would give.
        if (! deferred)
        {
            ring.left[ring.writePos] = in[i];
            if (inRight != nullptr)
                ring.right[ring.writePos] = inRight[i];
        }

        float delaySamples;

        switch (mode)
        {
            case TimeMode::milliseconds:
            {
                const float ms = juce::jlimit (0.0f, maxDelayMs, timeRaw[i]);
                delaySamples = ms * 0.001f * (float) ctx.sampleRate;
                break;
            }

            case TimeMode::bpm:
            {
                if (useAnchoredDirect)
                {
                    delaySamples = anchoredDelaySamples; // fixed for the whole block
                }
                else
                {
                    const double snappedMs = TempoSync::snapToNearest ((double) timeRaw[i], msCandidates, numMsCandidates);
                    const float clampedMs = juce::jlimit (0.0f, maxDelayMs, (float) snappedMs);
                    delaySamples = clampedMs * 0.001f * (float) ctx.sampleRate;
                }
                break;
            }

            case TimeMode::samples:
            default:
            {
                delaySamples = juce::jlimit (0.0f, maxSamplesInRing, timeRaw[i]);
                break;
            }
        }

        // Deferred, this piece's input isn't written yet and writePos stays
        // put: sample i will be written at writePos + i, so read d before
        // that -- and never newer than the last sample already stored (only
        // a loop shorter than a piece, about 1.3 ms, ever needs that).
        const float shownDelaySamples = delaySamples;
        if (deferred)
            delaySamples = juce::jmax (delaySamples, (float) i + 1.0f) - (float) i;

        const auto at = ring.before (delaySamples);
        out[i] = DelayRing::read (ring.left, at);
        if (outRight != nullptr)
            outRight[i] = DelayRing::read (ring.right, at);

        if (! deferred)
            ring.advance();

        if (i == ctx.numSamples - 1)
            lastEffectiveDelayMs.store (shownDelaySamples / (float) ctx.sampleRate * 1000.0f, std::memory_order_relaxed);
    }

    if (stereo)
        audioOutput.mixSides (ctx.numSamples);
    else
        audioOutput.setMono();
    if (! deferred)
        countDownStereo (ctx.numSamples);
}

} // namespace gallium
