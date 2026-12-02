#pragma once

#include "NodeGraph.h"

namespace gallium
{

/**
    Brings a graph saved before MIDI sockets up to date, so it sounds
    exactly as it did: every node that followed MIDI the old way -- an
    Oscillator whose Frequency was set to follow MIDI ("frequency": "midi"),
    a Sampler or Envelope with "midi": true -- gets its MIDI socket wired
    to a MIDI In instead, and the old setting is cleared. One MIDI In (an
    existing one that listens to everything, else a new one) feeds them
    all, as the whole MIDI stream did before.

    Inputs set to other "midi:..." values (velocity, mod wheel...) are left
    as they are: they still read the whole stream, and still work.

    Returns the id of the MIDI In it added, or an empty string if it
    didn't need to add one. Run by parseGraphFromVar() on every graph it
    loads, the text view's and subgraphs' included.
*/
juce::String upgradeLegacyMidi (NodeGraph& graph);

/** Puts a MIDI In just to the left of the nodes its MIDI output feeds,
    moving the rest of the graph right to make room if it would otherwise
    be the leftmost node (and so start out of view). */
void placeMidiInBesideListeners (NodeGraph& graph, const juce::String& midiInId);

} // namespace gallium
