#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    The mandatory terminal node: stereo in, writes straight to the host's
    output buffer. Every graph needs exactly one of these reachable for
    anything to be audible (there's no engine-level requirement that there
    be exactly one -- multiple Audio Out nodes would just sum -- but one is
    the expected/default setup).

    Does *not* clamp/limit sample amplitude to [-1, 1] -- deliberately.
    An earlier version did, on every sample, unconditionally; that made a
    genuinely hot signal (several oscillators summed, a Resonance-heavy
    Filter's own peak, a macro-swept gain) sound artificially squashed
    rather than just loud, which is a real, audible difference (fast
    hard limiting isn't transparent) and not this plugin's decision to
    make on a patch's behalf -- most real synths don't limit their own
    output at all, leaving gain staging to whatever's downstream, whether
    that's a DAW channel strip or another plugin. What process() still
    does unconditionally is replace a non-finite (NaN/Inf) sample with
    silence -- not loudness protection, just making sure a value that
    should never legitimately occur in the first place (e.g. from an
    unstable hand-wired feedback loop, see the "Feedback loops"
    section of docs/dev/NOTES_BY_CLAUDE.md) can't reach the host as one.

    Fully implemented per the initial scope. A future revision could expand
    beyond stereo (see the Dawdle spec's "we might add more later"); doing
    that is just adding more addInput() calls and writing to more host
    channels below.
*/
class AudioOutputNode : public Node
{
public:
    explicit AudioOutputNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;

    InputPort& leftInput;
    InputPort& rightInput;

protected:
    bool switchesItself() const noexcept override { return true; }
};

} // namespace gallium
