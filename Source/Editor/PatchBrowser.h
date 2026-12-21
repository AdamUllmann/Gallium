#pragma once

#include <JuceHeader.h>

#include "../Graph/PatchLibrary.h"

namespace gallium::editor
{

/**
    The patch browser: the Patches button's card, over the canvas like
    Settings. Three lists down the left -- the built-in demos (Instruments,
    Effects) and Your patches (the patches folder, see PatchLibrary.h) --
    and the chosen list's patches on the right, each with a line about it.

    Clicking a patch loads it straight away and the browser stays open, so
    you can play each one in turn; the arrow keys step through them too.
    Loading is an ordinary edit, so Ctrl+Z brings back what you had.

    The search box (or just typing) filters all three lists at once by name
    and description; the results show which list each patch is from.
*/
class PatchBrowser : public juce::Component
{
public:
    PatchBrowser();
    ~PatchBrowser() override;

    /** Called when a patch is clicked: load it. */
    std::function<void (const gallium::patches::Patch&)> onLoad;

    void show();
    void hide();

    /** The patch that's loaded now, highlighted in its list ({} for none). */
    void setLoadedKey (const juce::String& key);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void stepThroughList (bool down);
    void mouseDown (const juce::MouseEvent&) override;

private:
    class List;
    class SearchField;

    juce::Rectangle<int> cardBounds() const;
    juce::Rectangle<int> sectionBounds (int index) const;
    void selectSection (int index);
    void refreshPatches();
    const std::vector<gallium::patches::Patch>& visible() const;
    void load (int row);

    static constexpr int numSections = 4;
    static constexpr int yoursSection = numSections - 1;
    const juce::String sectionNames[numSections] { "Instruments", "Effects", "Tutorials", "Your patches" };
    int section = 0;
    int hoveredSection = -1;

    std::vector<gallium::patches::Patch> sectionPatches[numSections];

    // While searching: the patches from every list that match, shown instead of the chosen list.
    bool isSearching() const;
    void updateSearch();
    std::vector<gallium::patches::Patch> searchResults;
    std::unique_ptr<SearchField> searchField;
    juce::String loadedKey;

    juce::Label titleLabel, hintLabel, emptyLabel;
    juce::TextButton openFolderButton { "Open folder" }, doneButton { "Done" };
    juce::Viewport viewport;
    std::unique_ptr<List> list;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PatchBrowser)
};

} // namespace gallium::editor
