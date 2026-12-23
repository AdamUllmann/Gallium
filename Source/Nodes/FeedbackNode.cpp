#include "FeedbackNode.h"

#include <cmath>

namespace gallium
{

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

    deferredDelayed.setSize (1, juce::jmax (1, newMaxBlockSize), false, false, true);
    deferredFeedback.setSize (1, juce::jmax (1, newMaxBlockSize), false, false, true);

    // Same sizing as DelayNode::prepare() -- +4 samples of margin so the
    // interpolated read (which looks one sample past the truncated read
    // position) never walks past what maxDelayMs actually needs.
    const int requiredRingSize = juce::jmax (4, (int) std::ceil (maxDelayMs * 0.001 * newSampleRate)) + 4;

    if (requiredRingSize != ringSize)
    {
        // Only reallocate (and therefore only clear) when the required
        // size actually changes -- see DelayNode::prepare()'s own comment
        // on why: GraphEngine::rebuild() re-prepares every node on every
        // structural graph edit, so doing this unconditionally would
        // silently wipe this node's own feedback history (not just an
        // input signal's history, its *own accumulated repeats*) any time
        // an unrelated node was added anywhere on the canvas.
        ringSize = requiredRingSize;
        ringBuffer.setSize (1, ringSize, false, false, true);
        ringBuffer.clear();
        writePos = 0;
    }
}

void FeedbackNode::reset()
{
    ringBuffer.clear();
    writePos = 0;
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
    float* out = audioOutput.buffer.getWritePointer (0);
    float* delayed = deferredDelayed.getWritePointer (0);
    float* fbOut = deferredFeedback.getWritePointer (0);
    const float* ring = ringBuffer.getReadPointer (0);
    const float maxSamplesInRing = (float) (ringSize - 4);

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float ms = juce::jlimit (0.0f, maxDelayMs, timeRaw[i]);
        const float delaySamples = juce::jlimit (1.0f, maxSamplesInRing, ms * 0.001f * (float) ctx.sampleRate);
        const float relative = juce::jmax (delaySamples, (float) i + 1.0f) - (float) i;

        float readPosF = (float) writePos - relative;
        while (readPosF < 0.0f)
            readPosF += (float) ringSize;
        const int truncated = (int) readPosF;
        const float frac = readPosF - (float) truncated;
        const int readPos0 = truncated % ringSize;
        const int readPos1 = (readPos0 + 1) % ringSize;

        delayed[i] = ring[readPos0] + frac * (ring[readPos1] - ring[readPos0]);
        out[i] = delayed[i];
        fbOut[i] = juce::jlimit (-maxFeedback, maxFeedback, fbRaw[i]);
    }
}

void FeedbackNode::finishDeferredInput (const BlockContext& ctx)
{
    const float* in = audioInput.resolve (ctx);
    const float* delayed = deferredDelayed.getReadPointer (0);
    const float* fb = deferredFeedback.getReadPointer (0);
    float* ring = ringBuffer.getWritePointer (0);
    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float toWrite = in[i] + fb[i] * delayed[i];
        ring[writePos] = std::isfinite (toWrite) ? toWrite : 0.0f;
        writePos = (writePos + 1) % ringSize;
    }
}

void FeedbackNode::process (const BlockContext& ctx)
{
    const float* in = audioInput.resolve (ctx);
    const float* timeRaw = timeInput.resolve (ctx);
    const float* fbRaw = feedbackInput.resolve (ctx);
    float* out = audioOutput.buffer.getWritePointer (0);
    float* ring = ringBuffer.getWritePointer (0);

    const float maxSamplesInRing = (float) (ringSize - 4); // matches the safety margin reserved in prepare()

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
        float readPosF = (float) writePos - delaySamples;
        while (readPosF < 0.0f)
            readPosF += (float) ringSize;

        const int truncated = (int) readPosF;
        const float frac = readPosF - (float) truncated;

        // Defensive modulo even though delaySamples < ringSize should
        // already guarantee this is in range -- an out-of-bounds read
        // here would be a memory-safety bug, not just a wrong sample, so
        // it's worth never trusting the arithmetic alone (same reasoning
        // as DelayNode::process()).
        const int readPos0 = truncated % ringSize;
        const int readPos1 = (readPos0 + 1) % ringSize;

        const float delayedValue = ring[readPos0] + frac * (ring[readPos1] - ring[readPos0]);
        out[i] = delayedValue; // 100% wet -- see this class's own header comment

        const float fb = juce::jlimit (-maxFeedback, maxFeedback, fbRaw[i]);
        const float toWrite = in[i] + fb * delayedValue;

        // Sanitized the same way MathNode sanitizes every operation's own
        // result -- this node's whole reason for existing is guaranteeing
        // a stable loop, so its own internal state shouldn't be the one
        // place left unguarded against a stray NaN/Inf reaching it from
        // somewhere further upstream.
        ring[writePos] = std::isfinite (toWrite) ? toWrite : 0.0f;

        writePos = (writePos + 1) % ringSize;
    }
}

} // namespace gallium
