#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    Outputs a fixed value, unconditionally, every block. Exists specifically
    so a literal number can be its own visible node on the canvas, wired to
    as many destinations as you like: an output can fan out to any number of
    inputs (unlike an InputPort's own "constant" mode, which is private to
    whichever one input holds it), so changing the value here updates
    everywhere it's wired, rather than needing to be set independently on
    each destination.

    valueInput is a real InputPort -- not a bare atomic float the way this
    node used to store its value -- purely so it can be macro-linked the
    same way every other macro-linkable parameter in Gallium already is
    (Filter's Cutoff/Resonance, Range's Min/Max/Mid, ...): through
    InputPort's own constant/macro machinery, rather than duplicating that
    mapping bespoke for just this one node. It's still not a *visible*
    input on the canvas -- Editor/ConstantNodeComponent::getVisibleInputCount()
    returns 0 unconditionally, which both hides its port dot and (via
    NodeGraphCanvas's drag-to-connect hit-testing, which already respects
    that same visibility) keeps it genuinely unwireable through the UI, not
    just visually tidied away. Nothing at the engine level actually
    forbids the "connection" or "midi" modes InputPort otherwise supports
    -- a hand-written text-mode patch could still set one -- but nothing in
    the editor ever offers a way to reach them, matching how this node's
    whole point has always been being a value with nowhere else for it to
    come from except a macro or its own on-node slider.

    process() just copies valueInput's resolved block straight through to
    the output -- there isn't really anything else to implement.
*/
class ConstantNode : public Node
{
public:
    explicit ConstantNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;

    InputPort& valueInput;
    OutputPort& output;
};

} // namespace gallium
