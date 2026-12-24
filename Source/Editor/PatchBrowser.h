#pragma once

#include <JuceHeader.h>

#include "../Graph/PackLibrary.h"
#include "../Graph/PatchLibrary.h"

namespace gallium::editor
{

/**
    The patch browser: the Patches button's card, over the canvas like
    Settings. The lists down the left -- what's built into Gallium
    (Instruments, Effects, Tutorials), Your patches (the patches folder, see
    PatchLibrary.h) and each pack you've added (PackLibrary.h) -- and the
    chosen list's patches on the right, each with a line about it.

    Clicking a patch loads it straight away and the browser stays open, so
    you can play each one in turn; the arrow keys step through them too.
    Loading is an ordinary edit, so Ctrl+Z brings back what you had.

    The search box (or just typing) filters every list at once by name
    and description; the results show which list each patch is from.

    Packs are added with the button here, or by dropping one anywhere on
    Gallium (GraphEditorPanel, which also does the adding and removing).
*/
class PatchBrowser : public juce::Component,
                     private juce::Timer
{
public:
    PatchBrowser();
    ~PatchBrowser() override;

    /** Called when a patch is clicked: load it. */
    std::function<void (const gallium::patches::Patch&)> onLoad;

    /** The buttons and menu for packs. */
    std::function<void()> onAddPack;
    /** Called now and then while this is open: somebody may be putting a pack in the folder. */
    std::function<void()> onLookForPacks;
    std::function<void (const gallium::packs::Pack&)> onSavePackFile, onRemovePack;

    void show();
    void hide();

    /** Shows the list of the pack called `name`, and `message` above it ("Added Night Shift"). */
    void showPack (const juce::String& name, const juce::String& message);

    /** Reads the patches and packs again, and says `message` ("Removed Night Shift"). */
    void refresh (const juce::String& message);

    /** The patch that's loaded now, highlighted in its list ({} for none). */
    void setLoadedKey (const juce::String& key);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void stepThroughList (bool down);
    void mouseDown (const juce::MouseEvent&) override;
    void visibilityChanged() override;

private:
    class Sidebar;
    class List;
    class SearchField;

    struct Section
    {
        juce::String name;
        std::vector<gallium::patches::Patch> patches;
        std::optional<gallium::packs::Pack> pack; // for a pack: who made it, and where it is
    };

    juce::Rectangle<int> cardBounds() const;
    void selectSection (int index);
    void refreshPatches();
    void timerCallback() override; // while it's open: has either folder changed?
    juce::String listedFolders;    // what was in them when they were last read
    void setHint (const juce::String& text);
    const std::vector<gallium::patches::Patch>& visible() const;
    void load (int index);
    void showPackMenu();

    // The built-in lists, then your patches, then a section for each pack.
    static constexpr int yoursSection = 3;
    std::vector<Section> sections;
   #if defined (JucePlugin_IsSynth) && JucePlugin_IsSynth
    int section = 0;
   #else
    int section = 1; // Gallium FX: the effects
   #endif

    // While searching: the patches from every list that match, shown instead of the chosen list.
    bool isSearching() const;
    void updateSearch();
    juce::String searchingFor; // what searchResults are for: a moment behind the search box, which says it has changed only later
    std::vector<gallium::patches::Patch> searchResults;
    std::unique_ptr<SearchField> searchField;
    juce::String loadedKey;

    juce::Label titleLabel, hintLabel, emptyLabel;
    juce::TextButton addPackButton { "Add a pack..." }, openFolderButton { "Open folder" }, packButton { "This pack..." }, doneButton { "Done" };
    juce::Viewport sidebarViewport, viewport;
    std::unique_ptr<Sidebar> sidebar;
    std::unique_ptr<List> list;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PatchBrowser)
};

} // namespace gallium::editor
