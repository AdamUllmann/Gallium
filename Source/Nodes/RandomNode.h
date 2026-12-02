#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    No inputs, one output: a fresh, independent uniform-random sample in
    [-1, 1) every sample -- the same [-1, 1] convention every other raw
    audio-style signal in Gallium uses (Oscillator's own pre-outputGain
    waveform, AudioInput's pass-through, ...), so it's directly usable
    anywhere a signal is expected, no special-casing needed downstream.

    Two distinct uses, both from the exact same output:

      - As an audio signal in its own right: uniform white noise, full
        bandwidth, unweighted (every frequency at equal energy, not
        perceptually equal loudness -- pinking/shaping it is a Filter
        node's job, not this one's). Deliberately UNCALIBRATED, unlike
        Oscillator's own -13dB outputGain: that figure came from a
        specific, documented comparison against a reference synth's
        measured sine level, and there's no equally-grounded reference
        point for "how loud should this engine's noise read" to justify
        inventing one here. Scale it with a Math multiply if it's too
        loud, the same way any other raw signal in this engine gets
        scaled downstream rather than baked in at the source.
      - Rescaled through a Range node (into whatever narrower span a
        destination actually expects) and patched into some other node's
        own modulation input -- Oscillator's Phase being the motivating
        case (see OscillatorNode.h's own comment on phaseInput): several
        RandomNode instances, one per detuned unison layer, each feeding
        its own layer's Phase input through its own Range, decorrelates
        every layer's starting phase per note rather than letting them
        all start perfectly aligned. Phase resolves once a block, not
        per sample, so what actually gets picked up there is whichever
        of this node's own per-sample values happens to land at index 0
        of that block -- effectively a new value roughly once a block,
        not truly per-sample, for that particular downstream use.

    Fully implemented. No reset() override -- see Node::reset()'s own
    default (a no-op); randomGen's own accumulated state has nothing that
    ever needs clearing the way a phase or an envelope would.
*/
class RandomNode : public Node
{
public:
    explicit RandomNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;

    OutputPort& output;

private:
    // Seeded once at construction from a combination of this node's own
    // id and the wall-clock moment it was constructed -- deliberately
    // neither alone. Id alone would mean the same patch, loaded twice,
    // produces bit-identical "random" noise both times, which is a
    // strange property for a noise generator to have (nobody expects a
    // synth's noise source to replay the exact same texture every
    // session the way they'd expect a deterministic oscillator to).
    // Time alone risks the exact correlation problem this node exists to
    // avoid: two RandomNode instances constructed within the same
    // millisecond -- the ordinary case when a patch loads, since every
    // node in it is constructed in a tight loop -- would get the same
    // seed, and since both are then called the same number of times
    // every single block (every sample, unconditionally, unlike
    // OscillatorNode's old per-instance phaseRandom, which only advanced
    // once per newly-assigned voice), identical seeds would produce
    // fully correlated, identical noise streams -- exactly defeating the
    // decorrelation this node's own header comment describes as its
    // main point. Combining both closes both gaps -- except for copies of
    // one subgraph, whose inner nodes all share the same id, so a count
    // of nodes made is mixed in too (see makeSeed()).
    juce::Random randomGen;

    /** Id, the moment it's made, and a count of every RandomNode made --
        the count keeps copies of one subgraph (same inner ids, same
        millisecond) from all getting the same seed. */
    static juce::int64 makeSeed (const juce::String& nodeId);
};

} // namespace gallium
