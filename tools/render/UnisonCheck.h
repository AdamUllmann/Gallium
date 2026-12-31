#pragma once

/** gallium-render --unison-check: an Oscillator's Unison (Nodes/Unison.h) and
    the stereo cables it needs (OutputPort). One stereo cable through a node
    gives exactly what two mono ones through two of it give; Unison is as loud
    as one copy, as loud on both sides, gone from the sides at no Width, and the
    same at any block size; and none of it is saved in a patch that doesn't use
    it. Prints what's wrong; true if nothing is. */
bool checkUnison();
