#pragma once

#include "NodeComponent.h"
#include "CountBox.h"
#include "NoteBox.h"
#include "../Nodes/MidiInNode.h"

#include <array>
#include <bitset>
#include <functional>
#include <set>

namespace gallium::editor
{

/**
    Two octaves of a MIDI In's keys, to play it with the mouse: the lower down
    on a key, the louder. Sliding across them plays each one, or, while keys stay
    down once they're clicked, another click lets go of one.

    They light up however they're played, and the ones it doesn't listen to are
    dark. Notes as a DAW names them, middle C being C3.
*/
class MidiKeys : public juce::Component, private juce::Timer
{
public:
    explicit MidiKeys (gallium::MidiInNode& node);
    ~MidiKeys() override;

    static constexpr int numWhiteKeys = 15, numKeys = 25; // two octaves, and the C above them

    /** Shows the keys an octave further down (-1) or up (1), if there are any. */
    void moveOctave (int by);

    /** Shows some of the keys it listens to, if it's showing none of them. */
    void showRange();

    /** Whether a key is down below (-1) or above (1) the ones shown. */
    bool isPlayedBeyond (int side) const;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void()> onChange; // other keys are shown, or are down

private:
    int firstKey() const { return midiIn.firstKeyShown; }
    juce::Rectangle<float> boundsOf (int key) const;
    int keyAt (juce::Point<float> at) const; // or -1
    void press (int finger, int key, juce::Point<float> at);
    void timerCallback() override; // repaints when what's down has changed
    bool isDown (int key) const { return midiIn.isKeyPressed (key) || midiIn.isPressedByHand (key); }

    gallium::MidiInNode& midiIn;
    std::bitset<128> shownDown;  // as last drawn
    std::array<int, 10> under;   // the key each finger (or the mouse, the first of them) is on, or -1
};

/**
    A MIDI In node: which channel it listens to, which notes (two boxes, or
    Learn), Transpose, its keys, and whether its value outputs (Pitch, Gate,
    Velocity...) are shown. They're hidden to keep it small until asked
    for, and stay shown while any of them is wired, so a cable is never
    left hanging from a hidden output.
*/
class MidiInNodeComponent : public NodeComponent
{
public:
    MidiInNodeComponent (gallium::MidiInNode& midiInNode);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleOutputCount() const override;

private:
    void rangeChanged();
    void updateKeys();
    void updateValuesToggle();
    void learnTick();

    gallium::MidiInNode& midiIn;

    juce::ComboBox channelBox;
    NoteBox lowBox { midiIn.lowNote }, highBox { midiIn.highNote };
    juce::TextButton learnButton { "Learn" };
    MidiKeys keys { midiIn };
    juce::TextButton octaveDown, octaveUp;
    juce::ToggleButton holdToggle { "Hold" };
    static constexpr int keysHeight = 44;
    juce::Slider transposeSlider;
    juce::ToggleButton valuesToggle { "Show values" };
    CountBox ccBox { [this] { return midiIn.ccNumber.load(); }, [this] (int number) { midiIn.ccNumber = number; }, 0, 127 };

    // Learn: 0 = off, 1 = waiting for the lowest key, 2 = for the highest.
    int learnStage = 0;
    int learnSeenCount = 0;
    int learnFirstNote = -1;
    bool lastValuesShown = false;
    std::set<size_t> wiredOutputs; // value outputs feeding something (see updateValuesToggle())
    juce::TimedCallback watch { [this] { learnTick(); updateValuesToggle(); } };
};

} // namespace gallium::editor
