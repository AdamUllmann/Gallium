#pragma once

#include <JuceHeader.h>
#include <array>
#include <bitset>

namespace gallium
{

/**
    Tracks live MIDI state for the graph: which note is currently held,
    velocity, pitch bend, mod wheel, and arbitrary CCs. This is what lets any
    node's input be driven "from midi", per the Dawdle spec.

    Design notes:
      - Monophonic, last-note-priority (a held-note stack: releasing the top
        note falls back to whichever note under it is still held) is the
        *default* every generically MIDI-driven InputPort still gets via
        getCurrentNote()/getCurrentNoteFrequencyHz(). Genuine polyphony (more
        than one note sounding from a single oscillator, a chord) is built
        on top of that same stack, not a separate tracking mechanism: see
        getHeldNotes() below, and OscillatorNode's own Poly mode, the one
        current consumer of it. What that comment used to call "real
        polyphony" -- a whole *graph* processed once per active voice, every
        node in it duplicated -- remains a bigger, separate design question,
        genuinely left for later; nothing about Poly mode below is that. It
        stays contained entirely inside whichever single node reads
        getHeldNotes() and manages its own per-note state, same as any other
        node-local computation already does.
      - Deliberately audio-thread-only: it is constructed and updated inside
        GraphEngine::process(), which only ever runs on the audio thread, and
        it is read by nodes later in that same call stack. There is no
        cross-thread access here, so nothing needs to be atomic.
      - Updated once per piece of a block. GraphEngine::process() splits each
        host block at every MIDI event, so a piece's events all fall on its
        first sample: MIDI is sample-accurate.
*/
class MidiState
{
public:
    void reset();
    void processBlock (const juce::MidiBuffer& buffer);

    bool  isNoteHeld() const noexcept          { return currentNote >= 0; }

    /** A note is held, or (one voice's view, see setVoice()) its key is up
        but the voice is still sounding its release. Same as isNoteHeld()
        for an ordinary MidiState. */
    bool  isSounding() const noexcept          { return currentNote >= 0 || voiceNote >= 0; }

    /** The held note, or a releasing voice's note -- what a sound should play. */
    int   getSoundingNote() const noexcept     { return currentNote >= 0 ? currentNote : voiceNote; }

    /**
        Makes this one voice's view of `source`: only `note`, held while
        `gateOpen`, with the source's pitch bend, pressure and controllers.
        With the gate closed the note still sounds (isSounding(),
        getSoundingNote()) -- the voice is releasing -- but isNoteHeld() is
        false, so an Envelope releases. note < 0: no note at all.
    */
    void setVoice (const MidiState& source, int note, float velocity, bool gateOpen, bool pressedNow = false);

    /** A note-on for `note` arrived this block -- including a key pressed
        again while it was still held, or pressed and let go within the one
        block (its note-off then waits for the next block, so it's still
        held here). What tells a repeated press of the same key from a key
        simply kept down. */
    bool  wasPressed (int note) const noexcept   { return juce::isPositiveAndBelow (note, 128) && pressed[(size_t) note]; }
    bool  anyPressed() const noexcept            { return pressed.any(); }

    /** A held note whose key is up: the sustain pedal keeps it (see
        MidiInNode). When there are more notes than voices, these give up
        theirs before a key that's still down. */
    bool  isKeptByPedal (int note) const noexcept { return juce::isPositiveAndBelow (note, 128) && keptByPedal[(size_t) note]; }
    bool  anyKeptByPedal() const noexcept        { return keptByPedal.any(); }
    bool  isPedalDown() const noexcept           { return pedalDown; }
    void  setPedal (bool down, const std::bitset<128>& notesKept) noexcept { pedalDown = down; keptByPedal = notesKept; }

    int   getCurrentNote() const noexcept       { return currentNote; }
    float getCurrentNoteFrequencyHz() const noexcept;
    float getVelocity() const noexcept          { return currentVelocity; }
    float getPitchBendSemitones() const noexcept;
    float getModWheel() const noexcept          { return getCC (1); }
    float getChannelPressure() const noexcept   { return (float) channelPressure / 127.0f; }

    /** Returns the last-seen value for controller `ccNumber` (0-127), normalised to 0..1. */
    float getCC (int ccNumber) const noexcept;

    /**
        Every currently-held note, oldest first (heldNotes.getLast() is the
        same note getCurrentNote() itself would report). Exists for a node
        that wants to do its own polyphonic voice allocation across every
        held note at once -- see OscillatorNode's Poly mode -- rather than
        the single, last-note-priority answer every other MIDI-driven
        InputPort still gets from getCurrentNote()/getCurrentNoteFrequencyHz()
        above; this doesn't change what those report, it's an additional,
        independent view onto the same underlying stack.
    */
    /** Room for every MIDI note, allocated up front and never shrunk, so
        pressing and releasing keys never allocates on the audio thread.
        (Reserving 128 allocates 200; a minimum size above that is what
        stops juce::Array shrinking it after a removal.) */
    using NoteList = juce::Array<int, juce::DummyCriticalSection, 256>;

    const NoteList& getHeldNotes() const noexcept { return heldNotes; }

    /**
        The same note-number-plus-pitch-bend -> Hz conversion
        getCurrentNoteFrequencyHz() itself uses internally, exposed for an
        arbitrary note number rather than only whichever one happens to be
        "the" current note -- what OscillatorNode's Poly mode uses to turn
        each of its own voices' own assigned note into a frequency, reusing
        exactly the same equal-temperament-from-A440 math rather than a
        second, separately-maintained copy of it.
    */
    static float noteNumberToFrequencyHz (int noteNumber, float pitchBendSemitones) noexcept;

private:
    NoteList heldNotes = makeNoteList(); // stack; back() would be most recent if juce::Array supported that idiom directly
    static NoteList makeNoteList() { NoteList l; l.ensureStorageAllocated (128); return l; }
    int   currentNote = -1;
    int   voiceNote = -1; // a voice's note, kept through its release (setVoice())
    float currentVelocity = 0.0f;
    int   pitchBend14bit = 8192; // centre
    float pitchBendRangeSemitones = 2.0f;
    int   channelPressure = 0;
    std::array<int, 128> ccValues {};
    std::bitset<128> pressed;     // note-ons this block
    std::bitset<128> releaseNext; // pressed and let go this block: released at the start of the next
    std::bitset<128> keptByPedal; // see isKeptByPedal()
    bool pedalDown = false;

    void release (int note);
};

} // namespace gallium
