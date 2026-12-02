#pragma once

#include "../Graph/Node.h"
#include "../Graph/MidiState.h"

#include <bitset>

#include <array>

namespace gallium
{

/**
    Brings MIDI into the patch: the notes, velocity, pitch bend and
    controllers the host sends, filtered and passed on through its MIDI
    output to every MIDI socket it's wired to (an Oscillator's, a
    Sampler's, an Envelope's, a Subgraph's). A node with an unwired MIDI
    socket doesn't respond to MIDI at all, so the cables always show what
    plays what.

    **Filtering**, so several MIDI In nodes can split or layer one
    keyboard, or listen to different DAW channels:
      - channel: 0 = all, else only that channel (1 - 16).
      - lowNote - highNote: only notes in that range (inclusive, the key
        actually played, before transposing).
      - transpose: semitones added to every note that passes (-48 - +48);
        a note pushed outside 0 - 127 is dropped.
    Settings can change while notes are held without leaving any stuck:
    every note that got through is remembered as the note it was sent on
    as (`sounding`), and its note-off goes out as that same note, whatever
    the filters say by then. An all-notes-off or all-sound-off from the
    host releases everything that got through.

    **Values**: its other outputs are ordinary signals, for anything that
    isn't a MIDI socket (a Math, a Range, a filter's cutoff). Like the
    text view's "midi:..." inputs, they follow the most recent note held
    (last-note priority), rather than one per voice; for one value per
    note, use a node's MIDI socket with Poly. Pitch, Note and Velocity
    keep the last note's values after it's released, so an envelope's
    release isn't cut short by a value dropping to 0; Gate is the one
    that says whether a note is held.

    The editor's Learn button reads lastIncomingNote/incomingNoteCount to
    set the range from the keyboard.
*/
class MidiInNode : public Node
{
public:
    explicit MidiInNode (juce::String nodeId);

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (const BlockContext& ctx) override;

    OutputPort& midiOutput;
    OutputPort& pitchOutput;
    OutputPort& gateOutput;
    OutputPort& velocityOutput;
    OutputPort& noteOutput;
    OutputPort& bendOutput;
    OutputPort& modWheelOutput;
    OutputPort& pressureOutput;
    OutputPort& ccOutput;

    static constexpr int minTranspose = -48, maxTranspose = 48;

    std::atomic<int> channel { 0 };     // 0 = all, 1 - 16
    std::atomic<int> lowNote { 0 };
    std::atomic<int> highNote { 127 };
    std::atomic<int> transpose { 0 };
    std::atomic<int> ccNumber { 74 };   // which controller the CC output follows

    // Whether the editor shows the value outputs (message thread only; saved with the patch).
    bool showValues = false;

    // For Learn: the last note-on that arrived (on its channel, before the
    // note range or transpose), and how many have, so the editor can tell
    // when a new one comes in.
    std::atomic<int> lastIncomingNote { -1 };
    std::atomic<int> incomingNoteCount { 0 };

    /** Whether a key is down right now on its channel (before the note
        range or transpose), for the editor's keyboard. Message thread safe. */
    bool isKeyPressed (int key) const noexcept
    {
        return juce::isPositiveAndBelow (key, 128)
            && (pressedWords[(size_t) key / 32].load (std::memory_order_relaxed) >> (key % 32)) & 1u;
    }

    /** The CC output's name for a controller number, e.g. "CC 74". */
    static juce::String ccOutputName (int cc) { return "CC " + juce::String (cc); }

private:
    MidiState state;
    juce::MidiBuffer filtered;

    // For each key played (by channel), the note it was sent on as, or -1
    // if it didn't get through -- see the class comment.
    std::array<std::array<int, 128>, 16> sounding {};

    // Keys down, by channel (audio thread), and all channels' together
    // as four 32-bit words for the editor (isKeyPressed()).
    std::array<std::bitset<128>, 16> pressed {};
    std::array<std::atomic<juce::uint32>, 4> pressedWords {};

    int lastNote = 60;
    float lastVelocity = 0.0f;
};

} // namespace gallium
