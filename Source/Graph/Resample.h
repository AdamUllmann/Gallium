#pragma once

#include "Project.h"
#include "../Nodes/SamplerNode.h"

#include <atomic>
#include <memory>
#include <vector>

/**
    Resample: recording part of a patch by playing it.

    What's wired into a Sampler's Left and Right (InputPort::recorded) is
    never heard as it plays. Instead Gallium takes a copy of everything behind
    it, holds one note on that for a few bars, faster than real time and away
    from the audio thread, and gives the Sampler the result. There's nothing
    to arm or to time, and the same patch always gives the same recording, so a
    linked one needn't be saved: LiveRecordings.h makes it again.

    A Recipe is that copy, with everything else that decides how it sounds. Two
    recipes with the same id() make the same sound, which is how a recording is
    known to be out of date.
*/
namespace gallium::resample
{

using Audio = SamplerNode::LoadedSample;

struct Recipe
{
    juce::String patch;               // a project with just what's behind the Sampler (Project::load())
    GraphPath path;                   // the graph in it that the sound is in
    juce::String leftNode, rightNode; // which nodes make it, and at which output; no right: one sound for both sides
    int leftOutput = 0, rightOutput = 0;

    int note = SamplerNode::midiRootNote, channel = 1;
    double beats = 4.0, bpm = 120.0, sampleRate = 48000.0;
    int take = 0;

    // What it plays that isn't in the patch itself. Held on to, so it's still
    // there when the recording is made.
    std::vector<std::shared_ptr<const Audio>> uses;

    // The recordings it's made from, which have to be made first.
    std::vector<const SamplerNode*> madeFrom;

    bool goesRound = false;  // it would be made from itself: it can't be
    bool hearsInput = false; // part of it is the audio input, which is silent here
    bool isRandom = false;   // another take would be different
    bool hearsNotes = false; // part of it is played by a MIDI In, so which key is held matters

    juce::String id() const;
};

/** What `sampler`, in the graph `path` leads to, records. `bpm` and
    `sampleRate` are the host's. Message thread. */
Recipe describe (const Project& project, const GraphPath& path, const SamplerNode& sampler, double bpm, double sampleRate);

/** Makes it. nullptr if it can't be (or `stop` became true). Any thread. */
std::shared_ptr<const Audio> play (const Recipe& recipe, const std::atomic<bool>* stop = nullptr);

/** A sound somewhere in a graph: an output, or a pair for left and right. */
struct Sound
{
    const Node* left = nullptr;
    const Node* right = nullptr; // nullptr: the same on both sides
    int leftOutput = 0, rightOutput = 0;
    std::vector<InputPort*> into; // the inputs it goes into
};

/** The sound an output makes, with the other side if it's half of a pair
    ("Left" and "Right"), and everything it goes into. */
Sound soundFrom (const NodeGraph& graph, const Node& node, int outputIndex);

/** The sound going into an input, with the other side if that's half of a pair, as an Audio Out's are. Its left is nullptr if nothing does. */
Sound soundInto (Node& node, int inputIndex);

/** Whether it's sound at all, rather than notes or a value. */
bool isSound (const Sound& sound);

/** Whether a MIDI In (or, in a subgraph, a MIDI input) plays any of it, rather
    than it all going on by itself. */
bool isPlayedByKeys (const NodeGraph& graph, const Sound& sound);

/** Why a sound can't be resampled, or empty if it can: what comes from the
    audio input can't be played again, and what isn't sound can't at all. */
juce::String whyNot (const Project& project, const GraphPath& path, const Sound& sound);

/** Adds a Sampler that records `sound`, straight after it, played by the same
    keys, if any do. `key`: the one to record at (or -1). It has no recording
    yet (that's LiveRecordings::makeNow()), and nothing hears it: that's
    playInstead(). */
SamplerNode& insertSampler (NodeGraph& graph, const Sound& sound, int key);

/** Has the Sampler play wherever `sound` went. */
void playInstead (const Sound& sound, SamplerNode& sampler);

/** Adds a Sampler to the main graph that plays `audio`, which the patch keeps
    (Graph/Recordings.h), as it is by `key` and the rest of the keyboard round
    it: what Keep that makes. It plays instead of what went into Audio Out,
    unless that comes from the audio input: then it goes under everything else,
    not wired to it. nullptr if the audio can't be kept. */
SamplerNode* insertKept (const Project& project, NodeGraph& root, const Audio& audio, int key);

/** Every Sampler that records what's wired into it, in the main graph and in
    subgraphs. */
struct Linked { GraphPath path; SamplerNode* sampler; };
std::vector<Linked> findLinked (const NodeGraph& root);

} // namespace gallium::resample
