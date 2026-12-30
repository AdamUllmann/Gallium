#pragma once

#include <JuceHeader.h>

/*
    Global settings: how Gallium behaves on this computer, for every project
    and every instance of the plugin (and the standalone app).

    They're saved in Gallium.settings:
        Windows  %APPDATA%\Gallium\Gallium.settings
        macOS    ~/Library/Application Support/Gallium/Gallium.settings
        Linux    ~/.config/Gallium/Gallium.settings

    THE DEFAULTS ARE THE INITIAL VALUES IN `Settings` BELOW -- that struct
    is the one place they're defined. docs/manual/USAGE.md lists them too; keep
    the two in step.
*/

namespace gallium::settings
{

enum class ZoomCurve    { easeOut, linear, easeInOut };
enum class ScrollAction { automatic, zoom, pan };
enum class CableActivity { flow, light, off };
enum class StartWith    { starter, empty, patchFile };
enum class Folder       { patches, packs, sounds, wavetables, skins, backups };

struct Settings
{
    // Grouped as the Settings window's tabs are (SettingsPanel.cpp).

    // -- Appearance ----------------------------------------------------------
    juce::String skin { "builtin:Dark" };     // see SkinManager for the id format
    double interfaceScale = 1.0;              // one of interfaceScales: how big the whole window and everything in it is drawn
    CableActivity cableActivity = CableActivity::flow; // cables carrying a signal light up (and show it moving)
    double cableThickness = 1.0;              // 0.5 - 3.0: cable width, relative to the skin's shape.cableWidth (1.0)
    double canvasLogo = 0.0;                  // 0 - 0.1: how strongly the logo shows behind the canvas; 0 (the default) hides it
    bool showTooltips = true;

    // -- Navigation ------------------------------------------------------------
    ScrollAction scrollAction = ScrollAction::automatic; // automatic: a trackpad pans and a mouse wheel zooms; pan: scrolling always pans; Ctrl/Cmd + scroll zooms in both
    double zoomSpeed = 1.0;                   // 0.25 - 3.0: how far one scroll step zooms, relative to the original speed (1.0)
    double zoomSmoothness = 0.75;             // 0 - 1: 0 jumps straight to the new zoom; 1 settles over 0.6 s
    ZoomCurve zoomCurve = ZoomCurve::easeInOut; // how the zoom moves toward where you've scrolled to
    bool invertZoom = false;
    bool simplifyZoomedOut = true;            // zoomed out below 45%, nodes draw as blocks with their names (NodeGraphCanvas::isOverview())

    // -- Editing ---------------------------------------------------------------
    StartWith startWith = StartWith::starter; // what New, and Gallium newly added to a track, start with
    juce::String startPatchFile;              // the patch file, for StartWith::patchFile (a full path)
    int backupMinutes = 5;                    // one of backups::intervals: how often to back up a changed patch; 0 is never (Backups.h)
    bool snapToGrid = false;                  // dragged nodes land on a 16 px grid
    bool confirmDeletes = true;               // ask before deleting a node or a macro
    int keepSeconds = 30;                     // 30 - 3600: how much of what was heard Keep that goes back over. Set in its own panel (KeepPanel.h)
    bool showExplorer = true;                 // the graph explorer starts open

    // -- Files -----------------------------------------------------------------
    // Folders chosen instead of the defaults (full paths); empty for the
    // default. Read them through folder() below.
    juce::String patchesFolder, packsFolder, soundsFolder, wavetablesFolder, skinsFolder, backupsFolder;
    juce::StringArray earlierSoundsFolders, earlierWavetablesFolders; // patches still find what was left in these

    // -- About -----------------------------------------------------------------
    bool lookForUpdates = true;               // once a week, see whether there's a newer Gallium (UpdateChecker.h)
    juce::String latestVersion;               // the newest that was heard of
    juce::String skippedVersion;              // the one the user has said "Not now" to
    juce::int64 lastLooked = 0;               // when, in ms since 1970
};

/** Ranges for the numeric settings, shared by the settings panel and loading. */
inline constexpr double minZoomSpeed = 0.25, maxZoomSpeed = 3.0;
inline constexpr double interfaceScales[] { 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0 };

/** The closest of interfaceScales to `scale`. */
double nearestInterfaceScale (double scale);

/** The closest of backups::intervals (Backups.h) to `minutes`. */
int nearestBackupInterval (int minutes);

/** Where `which` is kept by default: Documents/Gallium/Patches, .../Packs, .../Sounds, .../Wavetables, .../Skins, .../Autosave. */
juce::File defaultFolder (Folder which);

/** Where `which` is kept: the folder chosen in Settings > Files, or the
    default. Created if it's missing. Every part of Gallium asks here. */
juce::File folder (const Settings& settings, Folder which);

/** The setting holding `which`'s chosen folder (empty for the default). */
juce::String& chosenFolder (Settings& settings, Folder which);
const juce::String& chosenFolder (const Settings& settings, Folder which);

/** The setting holding the folders `which` was kept in before, for the ones that patches find files in: nullptr for the others. */
juce::StringArray* earlierFolders (Settings& settings, Folder which);
inline constexpr double minCableThickness = 0.5, maxCableThickness = 3.0;
inline constexpr double maxCanvasLogo = 0.1;

/** How long a zoom takes to settle at 100% smoothness. 50% is about how
    zooming felt before this was adjustable. See NodeGraphEditor::advanceZoom(). */
inline constexpr double maxZoomGlideMs = 600.0;

juce::StringArray zoomCurveNames();      // in enum order, for display
juce::StringArray scrollActionNames();   // in enum order, for display
juce::StringArray cableActivityNames();  // in enum order, for display

//==============================================================================
/**
    Loads, holds and saves the settings. One instance is shared by every
    open Gallium editor in the process (hold it with SharedResourcePointer),
    and it broadcasts a change whenever any setting changes.
    Message thread only.
*/
class SettingsManager : public juce::ChangeBroadcaster
{
public:
    SettingsManager();
    ~SettingsManager() override;

    const Settings& get() const noexcept { return current; }

    /** Changes settings: `edit` receives a copy to modify; it's then saved and announced. */
    void update (const std::function<void (Settings&)>& edit);

    juce::File getFile() const;

private:
    void load();
    void save();
    void applyFolders();

    std::unique_ptr<juce::PropertiesFile> file;
    Settings current;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsManager)
};

/** The current settings (the defaults if no editor is open). Message thread only. */
const Settings& get();

} // namespace gallium::settings
