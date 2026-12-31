#pragma once

#include <bitset>

#include "NodeComponent.h"
#include "CountBox.h"
#include "../Nodes/MidiInNode.h"

#include <set>

namespace gallium::editor
{

/**
    A strip of piano keys showing which notes a MIDI In listens to: keys
    outside its range are shaded, and the two handles at its ends drag to
    change it (double-click for the whole keyboard). Notes as a DAW names
    them, middle C being C3.
*/
class MidiRangeStrip : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit MidiRangeStrip (gallium::MidiInNode& node);
    ~MidiRangeStrip() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    std::function<void()> onChange;

private:
    float xForNote (float note) const;  // the left edge of a note's slot; note 128 is the right edge
    int noteAt (float x) const;
    int handleNear (float x) const;     // 0 = low, 1 = high, -1 = neither
    void timerCallback() override;      // repaints when the keys held change

    gallium::MidiInNode& midiIn;
    int dragging = -1;
    std::bitset<128> shownKeys;         // the keys lit up as pressed, last drawn
};

/**
    A MIDI In node: which channel it listens to, which notes (the key strip,
    or Learn), Transpose, and whether its value outputs (Pitch, Gate,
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
    void updateRangeLabel();
    void updateValuesToggle();
    void learnTick();

    gallium::MidiInNode& midiIn;

    juce::ComboBox channelBox;
    juce::Label rangeLabel;
    MidiRangeStrip rangeStrip;
    juce::TextButton learnButton { "Learn" };
    juce::Slider transposeSlider;
    juce::ToggleButton valuesToggle { "Show values" };
    juce::Label ccCaption;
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
