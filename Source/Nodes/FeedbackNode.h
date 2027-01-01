#pragma once

#include "../Graph/Node.h"
#include "DelayRing.h"

namespace gallium
{

/**
    A delay line with its own feedback loop already closed *internally* --
    each repeat is this node's own previous output, delayed and fed back
    in, attenuated by Feedback -- the classic echo/comb-filter topology,
    without ever needing a cycle in the graph itself to build one.

    This exists specifically because that's surprisingly easy to get
    wrong when built by hand from a plain Delay node instead (see
    DelayNode.h's own suggestion to wire a Math multiply node into the
    loop for exactly this reason): forgetting that attenuation stage, or
    wiring the raw delayed output straight back in unattenuated, produces
    a unity-or-greater-gain feedback loop with nothing to make it decay --
    it just accumulates, without bound, for as long as anything keeps
    playing through it, one step per delay repeat (Node::breaksCyclesAsDelay() lets a hand-wired loop
    compile, but says nothing about whether the loop it compiles is
    actually stable). Feedback here is clamped to [-maxFeedback,
    maxFeedback] in process() regardless of what drives it -- a constant,
    a connection, MIDI, or a macro -- which is what actually guarantees
    this can't happen: with |feedback| always held strictly below 1, the
    loop is mathematically guaranteed to decay toward a finite steady
    state, never sustain or grow without bound, no matter what's plugged
    into Feedback or how it's modulated.

    Time is a plain millisecond input, clamped to [1 sample, maxDelayMs]
    -- deliberately simpler than DelayNode's own three-mode Time (no
    BPM/Samples modes, no tempo-sync UI): this node exists to make the
    common case (a safe, easy echo) hard to get wrong, not to duplicate
    everything DelayNode already offers. Wire a plain DelayNode instead
    if you need BPM-synced timing on a feedback loop -- breaksCyclesAsDelay()
    still makes that combination compile.

    The 1-sample floor (rather than allowing a true 0, the way DelayNode's
    own Time can) is deliberate too: a 0-sample *feedback* loop has no
    well-defined discrete-time meaning the way a 0-sample plain delay
    does -- true instantaneous feedback isn't something a block-based,
    per-sample processor can express at all -- so this simply never
    offers that value rather than silently doing something surprising
    with it.

    Output is the delayed tap only -- 100% wet, no dry signal mixed in --
    the same convention DelayNode itself already uses, and with Feedback
    at 0 this node's output is identical to a plain DelayNode's, sample
    for sample (verified directly, not assumed -- see the project's own
    verification notes). Mix in the dry signal yourself via a Math Add
    node if you want it, the same composable way you would with a plain
    Delay.

    Fully implemented.
*/
class FeedbackNode : public Node
{
public:
    explicit FeedbackNode (juce::String nodeId);

    void prepare (double newSampleRate, int newMaxBlockSize) override;
    void process (const BlockContext& ctx) override;
    void reset() override;

    // This node's own feedback loop never needs this -- it's entirely
    // internal to one process() call, no cycle in the graph at all. True
    // regardless: wiring this node's *output* back into an upstream input
    // elsewhere (a second, outer loop on top of this node's own inner
    // one) is still a real, valid thing to build, and needs the same
    // relaxation NodeGraph::compile() already gives DelayNode for exactly
    // that case.
    bool breaksCyclesAsDelay() const override { return true; }
    InputPort* cycleBreakingInput() noexcept override { return &audioInput; }
    void processBeforeInput (const BlockContext& ctx) override;
    void finishDeferredInput (const BlockContext& ctx) override;

    InputPort& audioInput;
    InputPort& timeInput;
    InputPort& feedbackInput;
    OutputPort& audioOutput;

    static constexpr float maxDelayMs = 2000.0f;

    // Strictly less than 1 in magnitude -- the one thing that actually
    // guarantees this node can never sustain or grow without bound. See
    // this class's own comment for the full reasoning.
    static constexpr float maxFeedback = 0.98f;

protected:
    InputPort* inputWhenOff() noexcept override { return &audioInput; }

private:
    // processBeforeInput(): each sample's delayed value and feedback amount,
    // kept for finishDeferredInput() to write input + feedback * delayed.
    juce::AudioBuffer<float> deferredDelayed, deferredFeedback;

    // Once something stereo has come in, it goes round and round: the two sides
    // stay apart until reset().
    DelayRing ring;
};

} // namespace gallium
