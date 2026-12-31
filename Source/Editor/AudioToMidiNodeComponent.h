#pragma once

#include "MacroLinkableSlider.h"
#include "NodeComponent.h"
#include "SegmentedModeToggle.h"
#include "UnitBox.h"
#include "../Nodes/AudioToMidiNode.h"

#include <functional>

namespace gallium::editor
{

/**
    The last two seconds of what an Audio to MIDI hears, with its Threshold
    as a line to drag and a mark along the top for each note it played.

    Measured in dB it shows how loud the sound was, from -60 to 0 dB; by value,
    the signal itself, on a scale that grows to fit it (see getScale()).
*/
class ThresholdPicture : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit ThresholdPicture (gallium::AudioToMidiNode& node);
    ~ThresholdPicture() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    /** By value: what the top of the picture stands for (and, below 0, the bottom). */
    float getScale() const noexcept { return scale; }

    /** By value: makes sure `value` is on the scale, for one that's typed. */
    void makeRoomFor (float value);

    std::function<void (float)> onThresholdDragged;
    std::function<void()> onScaleChanged;

private:
    void timerCallback() override;
    void setScale (float newScale);
    bool canDrag() const;
    juce::Rectangle<float> area() const;
    float yFor (float value) const; // a level in dB, or a value
    float valueAt (float y) const;

    gallium::AudioToMidiNode& node;
    juce::uint32 lastCount = 0;
    float lastThreshold = 1.0e9f, scale = 1.0f;
    gallium::AudioToMidiNode::Measure lastMeasure = gallium::AudioToMidiNode::Measure::level;
};

/**
    An Audio to MIDI node: what it hears, and when that makes a note; which
    note, set by hand or followed from the sound, and the key it's kept in.
*/
class AudioToMidiNodeComponent : public NodeComponent
{
public:
    AudioToMidiNodeComponent (gallium::AudioToMidiNode& listenerNode, MacroLinkController& linkController);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;
    int getVisibleOutputCount() const override;
    int getOutputsOnTop() const override { return 1; } // the values are only there when they're asked for

private:
    void showMeasure();
    void showNoteChoice();
    void showScale();
    void update();
    void updateValuesToggle();

    gallium::AudioToMidiNode& listener;

    ThresholdPicture picture;
    MacroLinkableSlider thresholdSlider, noteSlider, velocitySlider;
    UnitBox measureUnit { { { "dB", "dB", "how loud it is" }, { "val", "Value", "the signal itself" } } };
    SegmentedModeToggle noteToggle { "Fixed note", "Follow pitch" };
    juce::Label heardLabel;
    juce::ComboBox keyBox, scaleBox;
    juce::ToggleButton valuesToggle { "Show values" };
    static constexpr int pictureHeight = 72;

    float otherThreshold = 0.0f;    // the one last used the other way of measuring
    bool valueWired = false;        // an output other than MIDI feeds something, so they're all shown
    juce::TimedCallback watch { [this] { update(); } };
};

} // namespace gallium::editor
