#include "FeedbackNode.h"

#include <cmath>

namespace gallium
{

namespace
{
    // Sanitized the same way MathNode sanitizes every operation's own
    // result -- this node's whole reason for existing is guaranteeing
    // a stable loop, so its own internal state shouldn't be the one
    // place left unguarded against a stray NaN/Inf reaching it from
    // somewhere further upstream.
    float toStore (float x) noexcept { return std::isfinite (x) ? x : 0.0f; }
}

FeedbackNode::FeedbackNode (juce::String nodeId)
    : Node (std::move (nodeId), "Feedback"),
      audioInput (addSignalInput ("In")),
      timeInput (addInput ("Time")),
      feedbackInput (addInput ("Feedback")),
      audioOutput (addOutput ("Out"))
{
    timeInput.constantValue = 300.0f;     // matches DelayNode's own "clearly audible slap-delay" default
    feedbackInput.constantValue = 0.5f;   // a reasonable, audible, decaying echo out of the box
}

void FeedbackNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);

    deferredDelayed.setSize (2, juce::jmax (1, newMaxBlockSize), false, false, true);
    deferredFeedback.setSize (1, juce::jmax (1, newMaxBlockSize), false, false, true);

    // Same sizing as DelayNode::prepare() -- +4 samples of margin so the
    // interpolated read (which looks one sample past the truncated read
    // position) never walks past what maxDelayMs actually needs.
    const int requiredRingSize = juce::jmax (4, (int) std::ceil (maxDelayMs * 0.001 * newSampleRate)) + 4;

    // Only reallocates (and therefore only clears) when the required
    // size actually changes -- see DelayNode::prepare()'s own comment
    // on why: GraphEngine::rebuild() re-prepares every node on every
    // structural graph edit, so doing this unconditionally would
    // silently wipe this node's own feedback history (not just an
    // input signal's history, its *own accumulated repeats*) any time
    // an unrelated node was added anywhere on the canvas.
    ring.setSize (requiredRingSize);
}

void FeedbackNode::reset()
{
    ring.clear();
}

void FeedbackNode::processBeforeInput (const BlockContext& ctx)
{
    // Closing an outer feedback loop: this piece's input isn't ready yet. Read
    // the delayed signal relative to where each sample will be written (never
    // newer than what's already stored -- only a delay shorter than a piece,
    // about 1.3 ms, needs that), output it, and keep it for
    // finishDeferredInput() to write input + feedback * delayed.
    const float* timeRaw = timeInput.resolve (ctx);
    const float* fbRaw = feedbackInput.resolve (ctx);
    float *delayed = deferredDelayed.getWritePointer (0), *delayedRight = deferredDelayed.getWritePointer (1);
    float* fbOut = deferredFeedback.getWritePointer (0);
    const float maxSamplesInRing = (float) (ring.size - 4);
    const bool stereo = ring.isStereo();

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float ms = juce::jlimit (0.0f, maxDelayMs, timeRaw[i]);
        const float delaySamples = juce::jlimit (1.0f, maxSamplesInRing, ms * 0.001f * (float) ctx.sampleRate);
        const float relative = juce::jmax (delaySamples, (float) i + 1.0f) - (float) i;

        const auto at = ring.before (relative);
        delayed[i] = DelayRing::read (ring.left, at);
        if (stereo)
            delayedRight[i] = DelayRing::read (ring.right, at);
        fbOut[i] = juce::jlimit (-maxFeedback, maxFeedback, fbRaw[i]);
    }

    if (stereo)
    {
        for (int side = 0; side < 2; ++side)
            juce::FloatVectorOperations::copy (audioOutput.sides.getWritePointer (side), deferredDelayed.getReadPointer (side), ctx.numSamples);
        audioOutput.mixSides (ctx.numSamples);
        return;
    }
    juce::FloatVectorOperations::copy (audioOutput.buffer.getWritePointer (0), delayed, ctx.numSamples);
    audioOutput.setMono();
}

void FeedbackNode::finishDeferredInput (const BlockContext& ctx)
{
    const bool wasStereo = ring.isStereo();
    if (audioInput.isStereo())
        ring.makeStereo();
    const bool stereo = ring.isStereo();
    const float *in = audioInput.resolveSide (ctx, 0), *inRight = stereo ? audioInput.resolveSide (ctx, 1) : nullptr;
    const float *delayed = deferredDelayed.getReadPointer (0), *delayedRight = deferredDelayed.getReadPointer (wasStereo ? 1 : 0);
    const float* fb = deferredFeedback.getReadPointer (0);
    for (int i = 0; i < ctx.numSamples; ++i)
    {
        ring.left[ring.writePos] = toStore (in[i] + fb[i] * delayed[i]);
        if (stereo)
            ring.right[ring.writePos] = toStore (inRight[i] + fb[i] * delayedRight[i]);
        ring.advance();
    }
    ring.wrote (ctx.numSamples);
}

void FeedbackNode::process (const BlockContext& ctx)
{
    if (audioInput.isStereo())
        ring.makeStereo();
    const bool stereo = ring.isStereo();
    const float *in = audioInput.resolveSide (ctx, 0), *inRight = stereo ? audioInput.resolveSide (ctx, 1) : nullptr;
    const float* timeRaw = timeInput.resolve (ctx);
    const float* fbRaw = feedbackInput.resolve (ctx);
    float* out = stereo ? audioOutput.sides.getWritePointer (0) : audioOutput.buffer.getWritePointer (0);
    float* outRight = stereo ? audioOutput.sides.getWritePointer (1) : nullptr;

    const float maxSamplesInRing = (float) (ring.size - 4); // matches the safety margin reserved in prepare()

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float ms = juce::jlimit (0.0f, maxDelayMs, timeRaw[i]);
        const float rawDelaySamples = ms * 0.001f * (float) ctx.sampleRate;

        // At least 1 sample -- see this class's own header comment for
        // why a true 0-sample *feedback* loop (unlike a plain delay's)
        // has no well-defined meaning here.
        const float delaySamples = juce::jlimit (1.0f, maxSamplesInRing, rawDelaySamples);

        // Read the delayed tap *before* this sample's write -- unlike
        // DelayNode (whose write value is just the raw input, independent
        // of anything being read), this node's write value depends on the
        // tap it's about to read, so the read has to come first: reading
        // ring[writePos] before it's overwritten this sample is what
        // makes the 1-sample-minimum case well-defined ("what was written
        // here one sample ago"), the same way DelayNode's write-then-read
        // is what makes *its* 0-sample case well-defined.
        const auto at = ring.before (delaySamples);
        const float delayedValue = DelayRing::read (ring.left, at);
        out[i] = delayedValue; // 100% wet -- see this class's own header comment

        const float fb = juce::jlimit (-maxFeedback, maxFeedback, fbRaw[i]);
        ring.left[ring.writePos] = toStore (in[i] + fb * delayedValue);
        if (stereo)
        {
            const float delayedRight = DelayRing::read (ring.right, at);
            outRight[i] = delayedRight;
            ring.right[ring.writePos] = toStore (inRight[i] + fb * delayedRight);
        }
        ring.advance();
    }
    ring.wrote (ctx.numSamples);

    if (stereo)
        audioOutput.mixSides (ctx.numSamples);
    else
        audioOutput.setMono();
}

} // namespace gallium
