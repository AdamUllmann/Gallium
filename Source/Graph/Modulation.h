#pragma once

#include "NodeGraph.h"

#include <optional>
#include <vector>

/**
    Moving a knob: what right-clicking one and choosing Add LFO does, and what
    dropping a cable on one does.

    It's only ever nodes and cables anyone could have put there: an LFO (an
    Oscillator in time with the song) or an Envelope, and a Range that turns
    what it puts out into numbers for this knob. The Range is set to go some way
    round where the knob is, so it sounds much as it did, but moving.
*/
namespace gallium::modulation
{

/** The numbers a knob goes through, and how they're spread along it, from its
    slider. Without one it's a bare number, which has no ends. */
using Travel = std::optional<juce::NormalisableRange<double>>;

/** What a Range is set to for this. */
struct Sweep
{
    float min = 0.0f, max = 1.0f, mid = 0.5f;
    bool log = false;

    /** A volume that goes from nothing to full: what's coming in can go straight there. */
    bool isWhole() const noexcept { return juce::exactlyEqual (min, 0.0f) && juce::exactlyEqual (max, 1.0f) && ! log; }
};

/** How a knob starts out being moved: round where it is by something that goes
    both ways, like an LFO; upwards from there (down from there, if it's near
    the top) by something that starts from nothing, like an Envelope. A volume
    goes from where it is down, not up. */
Sweep sweepFor (const Node& node, int input, const Travel& travel, bool fromNothing);

/** What comes out of an output, when it isn't already in numbers that mean
    something by themselves (a pitch in Hz, what a Range or a Math puts out). */
enum class Swing
{
    none,    // it is: a cable takes it as it is
    bothWays, // -1 to 1
    upwards  // 0 to 1
};
Swing swingOf (const Node& node, int output);

/** Something in the graph that could move a knob. */
struct Source
{
    juce::String nodeId;
    int output = 0;
    juce::String name; // "Envelope (Volume)"
};

/** What's there to move `target`'s input: Envelopes, LFOs, Randoms, and what a
    MIDI In makes of how a key is played. None that hears it, as that would be
    a loop, nor what's in a voice box it isn't in. */
std::vector<Source> sourcesFor (const NodeGraph& graph, const Node& target, int input);

/** Whether any of this can be done to an input: it has a number of its own,
    and if it's wired up, something else can move it as well. */
bool canMove (const Node& node, int input);

/** What moves an input that's wired up: "LFO", as it would be called in the
    list above without what it moves, however many nodes away it is. */
juce::String whatMoves (const Node& node, int input);

enum class Kind { lfo, envelope };

/** Adds an LFO or an Envelope and has it move the input. If something else
    does already, both do: a Math puts them together. Returns the new nodes,
    from left to right, or none if it can't be done. */
std::vector<Node*> add (NodeGraph& graph, Kind kind, Node& target, int input, const Travel& travel);

/** Has an output that's there already move the input, through a new Range if
    it needs one (see swingOf()), and as well as whatever does already, as add()
    does. Returns whether it does now, and the nodes that took, if any. */
struct Connected { bool done = false; std::vector<Node*> added; };
Connected connect (NodeGraph& graph, Node& source, int output, Node& target, int input, const Travel& travel);

} // namespace gallium::modulation
