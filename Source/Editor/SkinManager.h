#pragma once

#include "Skin.h"
#include "GalliumLookAndFeel.h"
#include "Settings.h"

namespace gallium::skin
{

/**
    Owns the active skin and the look and feel that draws it.

    One SkinManager is shared by every open Gallium editor in the process
    (hold it with juce::SharedResourcePointer). While it exists it is the
    default look and feel, so every component -- including pop-up menus and
    the standalone app's window -- draws with the active skin.

    Skins come from two places:
      - built in: the JSON files in Resources/Skins, compiled into the plugin;
      - the user's skins folder (Documents/Gallium/Skins): any *.json file
        with "format": "gallium-skin".

    The chosen skin is remembered across sessions (a user setting, not part
    of a project). A user skin's file is watched while it's active, and
    reloaded whenever it changes on disk -- edit it in any text editor and
    the plugin updates as you save.

    Listen for changes (ChangeBroadcaster) to refresh the UI; the editor does.
    Message thread only.
*/
class SkinManager : public juce::ChangeBroadcaster,
                    private juce::Timer
{
public:
    SkinManager();
    ~SkinManager() override;

    struct Entry
    {
        juce::String id;     // "builtin:<name>" or "user:<file name>"
        juce::String name;
        bool builtIn = false;
        juce::File file;     // user skins only
        bool more = false;   // a built-in skin listed under "More skins" rather than with the main ones
    };

    /** Built-in skins first (Dark first), then the user's, sorted by name. Rescans the folder. */
    juce::Array<Entry> getSkins() const;

    const juce::String& getActiveId() const noexcept { return activeId; }
    const Skin& getActive() const noexcept { return active; }
    bool isActiveBuiltIn() const { return activeId.startsWith ("builtin:"); }
    juce::File getActiveFile() const;

    /** Switches skin. With remember, the choice is saved for next time. Returns false if it couldn't be read. */
    bool select (const juce::String& id, bool remember = true);

    /** Problems found reading the active skin (unknown keys, bad values, missing fonts). */
    const juce::StringArray& getWarnings() const noexcept { return warnings; }

    /** Documents/Gallium/Skins, created if missing. */
    juce::File getSkinsFolder() const;

    /** Writes the active skin, with every key, to a new file in the skins
        folder under `name`, and switches to it. */
    juce::Result createFromActive (const juce::String& name);

    /** Copies a skin file (and any font files it names) into the skins folder and switches to it. */
    juce::Result install (const juce::File& skinFile);

    editor::GalliumLookAndFeel& getLookAndFeel() noexcept { return lookAndFeel; }

private:
    void timerCallback() override;

    /** Reads the skin with this id, following "base" links, into `out`. */
    bool read (const juce::String& id, Skin& out, juce::StringArray& problems, juce::Array<juce::File>& filesRead, int depth) const;
    juce::String idForName (const juce::String& name) const;
    void activate (const juce::String& id, Skin skin, juce::StringArray problems, juce::Array<juce::File> files);

    juce::SharedResourcePointer<settings::SettingsManager> settings; // where the chosen skin is remembered
    editor::GalliumLookAndFeel lookAndFeel;

    Skin active;
    juce::String activeId;
    juce::StringArray warnings;

    // The files the active skin was read from (itself and any user-skin bases), and when they last changed.
    struct Watched { juce::File file; juce::Time modified; };
    juce::Array<Watched> watched;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SkinManager)
};

} // namespace gallium::skin
