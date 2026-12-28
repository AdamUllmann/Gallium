#pragma once

#include <JuceHeader.h>

#include <functional>
#include <memory>

namespace gallium::editor
{

/**
    A button that takes a sound out of Gallium as a WAV file: drag it onto the
    DAW's playlist or into a folder, or click it to choose where to save.

    What's dragged has to stay where it is (a DAW refers to the file, and
    doesn't copy it), so it goes in Documents/Gallium/Recordings.
*/
class DragOutButton : public juce::TextButton
{
public:
    explicit DragOutButton (const juce::String& label = {}) : juce::TextButton (label) {}

    /** Writes the sound to `file`. False if it couldn't. */
    std::function<bool (const juce::File& file)> writeTo;

    /** What to call it: "FM Growl F1". */
    std::function<juce::String()> getName;

    /** Documents/Gallium/Recordings. */
    static juce::File folder();

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void clicked() override;

private:
    juce::File newFile() const;          // one that isn't there yet, for getName()
    bool write (const juce::File& file); // and says so if it can't

    bool dragged = false;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DragOutButton)
};

} // namespace gallium::editor
