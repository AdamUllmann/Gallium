#include "MidiState.h"

#include <cmath>

namespace gallium
{

void MidiState::reset()
{
    heldNotes.clear();
    currentNote = -1;
    currentVelocity = 0.0f;
    pitchBend14bit = 8192;
    channelPressure = 0;
    ccValues.fill (0);
}

void MidiState::processBlock (const juce::MidiBuffer& buffer)
{
    for (const auto metadata : buffer)
    {
        const auto msg = metadata.getMessage();

        if (msg.isNoteOn())
        {
            heldNotes.removeAllInstancesOf (msg.getNoteNumber());
            heldNotes.add (msg.getNoteNumber());
            currentNote = msg.getNoteNumber();
            currentVelocity = msg.getFloatVelocity();
        }
        else if (msg.isNoteOff())
        {
            heldNotes.removeAllInstancesOf (msg.getNoteNumber());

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
    if (currentNote < 0)
        return 0.0f;

    return noteNumberToFrequencyHz (currentNote, getPitchBendSemitones());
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
