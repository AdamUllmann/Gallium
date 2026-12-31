#include "NoteBox.h"
#include "Skin.h"
#include "../Nodes/AudioToMidiNode.h"

namespace gallium::editor
{

juce::String noteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
}

int noteFromText (const juce::String& text)
{
    const auto t = text.trim();
    if (t.isEmpty())
        return -1;
    if (t.containsOnly ("0123456789."))
        return juce::jlimit (0, 127, juce::roundToInt (t.getDoubleValue()));

    const int nameLength = t.length() > 1 && (t[1] == '#' || t[1] == 'b') ? 2 : 1;
    const int key = AudioToMidiNode::keyFromText (t.substring (0, nameLength));
    const auto octave = t.substring (nameLength).trim();
    if (key < 0 || ! octave.containsOnly ("-0123456789"))
        return -1;
    return juce::jlimit (0, 127, key + 12 * ((octave.isEmpty() ? 3 : octave.getIntValue()) + 2));
}

NoteBox::NoteBox (std::atomic<int>& noteToEdit) : note (noteToEdit)
{
    setFont (juce::Font (juce::FontOptions (13.0f)));
    setJustificationType (juce::Justification::centred);
    setKeyboardType (juce::TextInputTarget::textKeyboard);
    showNumber();
}

void NoteBox::setNumber (double newValue)
{
    if (newValue >= 0.0) // -1: what was typed isn't a note
        note = juce::jlimit (0, 127, juce::roundToInt (newValue));
    showNumber();
    if (onChange)
        onChange();
}

void NoteBox::showNumber()
{
    if (! isBeingEdited())
        setText (textFor (getNumber()), juce::dontSendNotification);

    // Every time, not once: the skin can change while it's showing.
    const auto& c = gallium::skin::get().colours;
    setColour (juce::Label::backgroundColourId, c.field);
    setColour (juce::Label::outlineColourId, c.fieldBorder);
    setColour (juce::Label::textColourId, c.text);
}

} // namespace gallium::editor
