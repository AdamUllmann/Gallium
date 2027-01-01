#pragma once

#include "Node.h"

#include <memory>
#include <vector>

namespace gallium
{

class MidiInNode;
class SamplerNode;

/**
    A set of nodes that plays once per note.

    Built by NodeGraph::compile() from whatever marks nodes as per-note
    (see NodeGraph::collectVoiceGroups()). For each voice it makes a copy
    of every member node (cloneNodeForVoice()), wired to each other the
    way the members are, and to everything outside the group exactly as
    the members are -- outside signals are shared by every voice. Each
    copy's MIDI socket, and any cable from the group's MIDI In, reads that
    voice's own VoiceMidiNode instead: one note, with the MIDI In's bend,
    pressure and controllers.

    In the RenderSequence each member is replaced by a VoiceMemberNode at
    the member's own place in the order, which runs that member's copies
    for every sounding voice and writes the result into the member's own
    output buffers -- so everything outside the group, the editor's
    cables and meters included, reads the member as usual:
      - sound (audio/either outputs): every voice added together;
      - a value output: the newest voice's value.

    Voices: each held key gets a voice (the oldest is stolen past
    numVoices). With `restrike` (see NodeGraph::VoiceBox) every note starts
    clean: a key struck again while its note still sounds gets a new voice
    and the old one dies away by itself, and a stolen voice first fades out
    what it was playing, over stolenFadeSeconds. Without it (a patch from
    before 0.1.2), and with only one voice, the voice moves on to the new
    note from wherever it is: right for a one-voice synth's legato, a click
    on anything percussive.

    A released voice keeps sounding while any node in it is
    still sounding (Node::isStillSounding(): an Envelope releasing, or an
    Oscillator's own Volume envelope); otherwise it stops when the key is
    let go. A voice starting from silence resets its copies first
    (oscillator phase, filter state, delay lines).

    Settings that aren't inputs (a waveform, a filter type) are copied to
    the voices by syncSettings(), which GraphEngine calls from the message
    thread a few times a second; on-node values and macros are copied
    every block. Oscillator and Sampler copies have Poly forced off: each
    voice plays one note.
*/
class VoiceMidiNode : public Node
{
public:
    explicit VoiceMidiNode (const juce::String& id);
    void process (const BlockContext&) override {}
    bool canBeOff() const noexcept override { return false; }

    /** One voice's note and values, laid out like a MIDI In's outputs. Audio thread. */
    void update (const MidiState& source, int note, float velocity, bool gateOpen, int ccNumber, int numSamples, bool pressedNow = false);

    MidiState state;
};

class VoiceGroup
{
public:
    VoiceGroup (std::vector<std::shared_ptr<Node>> members, int numVoices, bool restrike,
                std::shared_ptr<std::atomic<int>> playingCounter = nullptr);

    struct Member
    {
        std::shared_ptr<Node> master;
        std::vector<std::shared_ptr<Node>> clones; // one per voice
        juce::var lastSettings;
        juce::String lastSettingsText;
        SamplerNode* sampler = nullptr; // the master, if it's a Sampler (its playheads show the voices')
        int silentSamples = 0;          // how much of the master's outputs is already silent, with no voice playing
    };

    /** The node whose MIDI output decides the notes, or nullptr (then one voice plays all the time). */
    Node* getMidiSourceNode() const noexcept { return midiSourceNode; }
    int getNumVoices() const noexcept { return (int) voices.size(); }
    bool contains (const Node* n) const noexcept;

    // -- Audio thread --
    /** beforeInput: the member closes a feedback loop (see
        Node::processBeforeInput()) -- each voice's copy runs that way, and
        finishMemberInput() later gives each its input. */
    void processMember (size_t memberIndex, const BlockContext& ctx, bool beforeInput = false);
    void finishMemberInput (size_t memberIndex, const BlockContext& ctx);
    void resetMember (size_t memberIndex);

    /** How many voices are sounding right now (for the editor). */
    std::atomic<int> activeVoices { 0 };

    // -- Message thread --
    void syncSettings();
    void shareRecordings(); // a Sampler's new recording, to its copies

    std::vector<Member> members;

private:
    struct Voice
    {
        int note = -1;
        bool held = false;
        bool active = false;
        bool needsReset = false;
        bool needsSettings = true;   // copy the master's settings before this voice next runs
        float velocity = 0.0f;
        juce::uint64 startedAt = 0;
        int releasedSamples = 0;   // how long since the key was let go
        bool leftBehind = false;   // its key was struck again: another voice plays that now, this one dies away
        int nextNote = -1;         // stolen: the note it plays once it has faded out
        float nextVelocity = 0.0f;
        int fadeStart = 0;         // samples into that fade, at the start of this piece
    };

    static constexpr double stolenFadeSeconds = 0.0025;
    static float fadeGain (int sample, int length) noexcept;

    /** Adds the two sides of one note to those of all of them, if either is
        stereo. Before the two mixed together are, since a note that isn't
        stereo goes on both. `alone`: it replaces what's there. fadeStart -1:
        it isn't fading out. */
    void addSides (OutputPort& sum, const OutputPort& note, int numSamples, bool alone, bool value, int fadeStart) const noexcept;
    int fadeLength = 128;          // stolenFadeSeconds, in whole control intervals
    int lastPieceLength = 0;

    void beginBlock (const BlockContext& ctx);
    static void copyPortState (const InputPort& from, InputPort& to) noexcept;
    static void forceSingleVoice (Node& clone) noexcept;

    std::vector<Voice> voices;
    std::vector<std::shared_ptr<VoiceMidiNode>> voiceMidi;
    std::shared_ptr<std::atomic<int>> playing;
    Node* midiSourceNode = nullptr;
    int midiSourceOutput = 0;
    MidiInNode* midiSourceIn = nullptr;
    const bool restrikes;
    juce::uint64 lastBlock = ~(juce::uint64) 0;
    juce::uint64 noteCounter = 0;
    int newestVoice = 0;
    int voicesPlaying = 0;   // audio thread's own copy of activeVoices
};

/** Stands in for one member of a VoiceGroup in the RenderSequence. */
class VoiceMemberNode : public Node
{
public:
    VoiceMemberNode (std::shared_ptr<VoiceGroup> group, size_t memberIndex);
    void process (const BlockContext& ctx) override { group->processMember (index, ctx); }
    bool canBeOff() const noexcept override { return false; }
    void processBeforeInput (const BlockContext& ctx) override { group->processMember (index, ctx, true); }
    void finishDeferredInput (const BlockContext& ctx) override { group->finishMemberInput (index, ctx); }
    void reset() override { group->resetMember (index); }

private:
    std::shared_ptr<VoiceGroup> group;
    size_t index;
};

} // namespace gallium
