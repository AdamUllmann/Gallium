#include "MidiState.h"

#include <cmath>

namespace gallium
{

void MidiState::reset()
{
    heldNotes.clearQuick();   // keeps the storage (clear() would free it)
    currentNote = -1;
    voiceNote = -1;
    currentVelocity = 0.0f;
    pitchBend14bit = 8192;
    channelPressure = 0;
    ccValues.fill (0);
    pressed.reset();
    releaseNext.reset();
}

void MidiState::release (int note)
{
    heldNotes.removeAllInstancesOf (note);

    if (! heldNotes.isEmpty())
    {
        currentNote = heldNotes.getLast();
    }
    else
    {
        currentNote = -1;
        currentVelocity = 0.0f;
    }
}

void MidiState::processBlock (const juce::MidiBuffer& buffer)
{
    // Notes are read once per piece, so a key pressed and let go on the same
    // sample would never be seen. Its note-off waits until the next piece
    // instead: the note is held for one piece, long enough to start an envelope.
    pressed.reset();
    if (releaseNext.any())
    {
        for (int n = 0; n < 128; ++n)
            if (releaseNext[(size_t) n])
                release (n);
        releaseNext.reset();
    }

    for (const auto metadata : buffer)
    {
        const auto msg = metadata.getMessage();

        if (msg.isNoteOn())
        {
            const int n = msg.getNoteNumber();
            if (juce::isPositiveAndBelow (n, 128))
            {
                pressed.set ((size_t) n);
                releaseNext.reset ((size_t) n);
                noteVelocities[(size_t) n] = msg.getVelocity();
            }
            heldNotes.removeAllInstancesOf (msg.getNoteNumber());
            heldNotes.add (msg.getNoteNumber());
            currentNote = msg.getNoteNumber();
            currentVelocity = msg.getFloatVelocity();
        }
        else if (msg.isNoteOff())
        {
            const int n = msg.getNoteNumber();
            if (juce::isPositiveAndBelow (n, 128) && pressed[(size_t) n])
                releaseNext.set ((size_t) n); // pressed this block: let go next block
            else
                release (n);
        }
        else if (msg.isPitchWheel())
        {
            pitchBend14bit = msg.getPitchWheelValue();
        }
        else if (msg.isChannelPressure())
        {
            channelPressure = msg.getChannelPressureValue();
        }
        else if (msg.isController())
        {
            const int cc = msg.getControllerNumber();
            if (juce::isPositiveAndBelow (cc, 128))
                ccValues[(size_t) cc] = msg.getControllerValue();
        }
    }
}

float MidiState::getCurrentNoteFrequencyHz() const noexcept
{
    const int note = getSoundingNote();
    if (note < 0)
        return 0.0f;

    return noteNumberToFrequencyHz (note, getPitchBendSemitones());
}

void MidiState::setVoice (const MidiState& source, int note, float velocity, bool gateOpen, bool pressedNow)
{
    heldNotes.clearQuick();
    pressed.reset();
    releaseNext.reset();
    if (pressedNow && gateOpen && juce::isPositiveAndBelow (note, 128))
        pressed.set ((size_t) note);
    voiceNote = note;
    currentNote = (note >= 0 && gateOpen) ? note : -1;
    if (currentNote >= 0)
        heldNotes.add (currentNote);
    currentVelocity = note >= 0 ? velocity : 0.0f;
    if (juce::isPositiveAndBelow (note, 128))
        noteVelocities[(size_t) note] = (juce::uint8) juce::jlimit (0, 127, juce::roundToInt (velocity * 127.0f));
    copyControllersFrom (source);
}

void MidiState::copyControllersFrom (const MidiState& source) noexcept
{
    pitchBend14bit = source.pitchBend14bit;
    pitchBendRangeSemitones = source.pitchBendRangeSemitones;
    channelPressure = source.channelPressure;
    ccValues = source.ccValues;
}

float MidiState::noteNumberToFrequencyHz (int noteNumber, float pitchBendSemitones) noexcept
{
    const float semitonesFromA440 = (float) (noteNumber - 69) + pitchBendSemitones;
    return 440.0f * std::pow (2.0f, semitonesFromA440 / 12.0f);
}

float MidiState::getPitchBendSemitones() const noexcept
{
    const float normalised = ((float) pitchBend14bit - 8192.0f) / 8192.0f; // -1..1
    return normalised * pitchBendRangeSemitones;
}

float MidiState::getCC (int ccNumber) const noexcept
{
    if (! juce::isPositiveAndBelow (ccNumber, 128))
        return 0.0f;
    return (float) ccValues[(size_t) ccNumber] / 127.0f;
}

} // namespace gallium
