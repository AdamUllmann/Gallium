#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    Reads directly from the plugin's own input bus and exposes it as two
    plain outputs, Left and Right, and both together as Stereo -- exactly what any ordinary audio
    effect plugin does with whatever's on the track/mixer channel it's
    inserted on. No channel-select or mixing choice on this node itself:
    you get both of whatever the host actually routed in, as-is, the same
    way a delay or EQ plugin would.

    Which signal actually reaches that bus is entirely your DAW's own
    decision, not this node's -- see the "Getting audio in"
    section of docs/dev/NOTES_BY_CLAUDE.md for what that does and doesn't mean. As an Instrument
    (Gallium's default build; see GALLIUM_BUILD_AS_INSTRUMENT in the
    top-level CMakeLists.txt), most hosts won't route anything into this
    bus at all, which isn't an error condition, just the normal case for
    that slot -- this node falls back to silence on either output the
    host doesn't provide, rather than failing or reading out of bounds.
    Build as Gallium FX (an Effect) instead, and inserting it as a normal
    track effect gets you that track's live audio automatically, the same
    way it would for any other plugin, no special routing required.

    Fully implemented.
*/
class AudioInputNode : public Node
{
public:
    explicit AudioInputNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;

    OutputPort& leftOutput;
    OutputPort& rightOutput;
    OutputPort& stereoOutput; // the two of them in one cable
};

} // namespace gallium
