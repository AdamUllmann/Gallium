#pragma once

#include "../Graph/WavetableLibrary.h"
#include "../Nodes/OscillatorNode.h"

#include <JuceHeader.h>
#include <functional>
#include <map>
#include <memory>

namespace gallium::editor
{

/**
    The wavetables to choose from: a box that points at an Oscillator's wavetable,
    laid out like the patch browser. Down the left, the built-in ones, yours (the
    WAV files in your Wavetables folder), and those that came with a pack's
    patches; on the right, those, by category, each with its picture. The search
    box (or just typing) looks through all of them at once.

    A click plays one straight away and the box stays open, so you can hold a
    note and go through them; Up and Down do the same. Any audio file can be
    loaded too: a wavetable from another synth as it is, and any other sound, or
    what a Sampler in the patch plays, made into one (Graph/WavetableMaker.h).
*/
class WavetableBrowser : public juce::Component,
                         private juce::Timer
{
public:
    struct Host
    {
        std::weak_ptr<gallium::Node> oscillator;
        std::function<void()> onLoaded; // it has another table now
        /** Asks for a file and loads it. Not done here: on some systems this box closes when the dialog opens. */
        std::function<void()> chooseFile;
        /** The Samplers to make one from: what each is called, and its sound. */
        std::function<std::vector<std::pair<juce::String, std::shared_ptr<const gallium::sounds::Audio>>>()> getSamplers;
    };

    explicit WavetableBrowser (Host host);
    ~WavetableBrowser() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Says what came of loading something, at the bottom. */
    void tell (const juce::String& message, bool worked);

    /** Plays the table in an audio file, or the one it makes from it. What happened, to tell the user; `ok` is whether it worked. */
    static juce::String loadFile (gallium::OscillatorNode& osc, const juce::File& file, bool& ok);

    /** Plays the one before or after what `osc` has, of all there are. */
    static void step (gallium::OscillatorNode& osc, bool forwards);

    /** What to call an Oscillator's table: "Growl". */
    static juce::String displayName (const gallium::OscillatorNode& osc);

private:
    class Sidebar;
    class List;
    class SearchField;

    gallium::OscillatorNode* getOscillator() const;
    void timerCallback() override; // draws the pictures, one at a time
    void selectSection (int index);
    void updateSearch();
    bool isSearching() const;
    void load (const gallium::wavetables::Entry& entry);
    void showLoadMenu();

    Host host;
    std::vector<gallium::wavetables::Section> sections;
    int section = 0;
    std::map<juce::String, juce::Image> pictures; // by what a patch would call each
    std::map<juce::String, int> sizes;
    std::map<juce::String, juce::String> descriptions; // from the files' own tags, read with the pictures

    std::unique_ptr<SearchField> searchField;
    juce::Viewport sidebarViewport, viewport;
    std::unique_ptr<Sidebar> sidebar;
    std::unique_ptr<List> list;
    juce::Label status, empty;
    juce::TextButton loadButton { "Load..." }, folderButton { "Open folder" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WavetableBrowser)
};

} // namespace gallium::editor
