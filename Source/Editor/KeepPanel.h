#pragma once

#include "DragOutButton.h"
#include "Settings.h"
#include "../HeardLately.h"

#include <JuceHeader.h>

#include <functional>
#include <memory>

namespace gallium::editor
{

/**
    Keep that: the last while of what Gallium has played, opened by the
    toolbar's button on a card just under it.

    What was heard is drawn as a waveform cut up by the notes that were
    played. Clicking a note picks it (the last one is picked to begin with),
    dragging picks any stretch, and that can be played, dragged out as a WAV
    file, or made into a Sampler.

    It shows what there was when it was opened: pressing the button again
    brings it up to date. How far back it goes is set in its title, for every
    Gallium on this computer (Settings::keepSeconds).

    Not modal: the rest of the window goes on working around it.
*/
class KeepPanel : public juce::Component,
                  private juce::ScrollBar::Listener,
                  private juce::Timer
{
public:
    using Take = gallium::HeardLately::Take;

    KeepPanel();
    ~KeepPanel() override;

    /** What it shows, and what plays it. */
    void connect (gallium::HeardLately& heardLately, gallium::TakePlayer& takePlayer);

    /** Shows what's been heard up to now. */
    void open();
    void close();

    /** Make a Sampler: of this sound, played as it is by `key`. */
    std::function<void (std::shared_ptr<const Take::Audio> sound, int key)> onMakeSampler;

    /** What to call a file of it: the patch's name. */
    std::function<juce::String()> getName;

    /** How much room it needs; and round it, for its shadow. */
    static constexpr int cardHeight = 236, shadow = 28;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool hitTest (int x, int y) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** The most a Sampler can take of it, in seconds. */
    static constexpr double longestSample = 60.0;

private:
    class View;

    juce::Rectangle<int> card() const;
    void showTake();          // a new take, or none
    void selectionChanged();
    void viewChanged();       // zoomed or scrolled
    void playOrStop();
    void makeSampler();
    void showHint (bool lengthChanged);
    void scrollBarMoved (juce::ScrollBar*, double newStart) override;
    void timerCallback() override;

    gallium::HeardLately* heard = nullptr;
    gallium::TakePlayer* player = nullptr;
    juce::SharedResourcePointer<gallium::settings::SettingsManager> settings;

    std::shared_ptr<const Take> take;

    juce::Label titleLabel, hintLabel, pickedLabel;
    juce::ComboBox lengthBox;
    juce::TextButton zoomOutButton, zoomInButton, closeButton;
    std::unique_ptr<View> view;
    juce::ScrollBar scrollBar { false };
    juce::TextButton playButton { "Play" };
    DragOutButton dragOutButton { "Drag out as WAV" };
    juce::TextButton samplerButton { "Make a Sampler" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeepPanel)
};

} // namespace gallium::editor
