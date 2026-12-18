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
enum class ScrollAction { zoom, pan };
enum class CableActivity { flow, light, off };

struct Settings
{
    // -- Appearance ----------------------------------------------------------
    juce::String skin { "builtin:Dark" };     // see SkinManager for the id format
    bool showTooltips = true;

    // -- Canvas ----------------------------------------------------------------
    ScrollAction scrollAction = ScrollAction::zoom; // pan: the wheel pans, Ctrl/Cmd + wheel zooms
    double zoomSpeed = 1.0;                   // 0.25 - 3.0: how far one scroll step zooms, relative to the original speed (1.0)
    double zoomSmoothness = 0.75;             // 0 - 1: 0 jumps straight to the new zoom; 1 settles over 0.6 s
    ZoomCurve zoomCurve = ZoomCurve::easeInOut; // how the zoom moves toward where you've scrolled to
    bool invertZoom = false;
    bool snapToGrid = false;                  // dragged nodes land on a 16 px grid
    CableActivity cableActivity = CableActivity::flow; // cables carrying a signal light up (and show it moving)
    double cableThickness = 1.0;              // 0.5 - 3.0: cable width, relative to the skin's shape.cableWidth (1.0)

    // -- Editing ---------------------------------------------------------------
    bool confirmDeletes = true;               // ask before deleting a node or a macro
    bool showExplorer = true;                 // the graph explorer starts open
};

/** Ranges for the numeric settings, shared by the settings panel and loading. */
inline constexpr double minZoomSpeed = 0.25, maxZoomSpeed = 3.0;
inline constexpr double minCableThickness = 0.5, maxCableThickness = 3.0;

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

    /** Back to the defaults, keeping the chosen skin. */
    void resetToDefaults();

    juce::File getFile() const;

private:
    void load();
    void save();

    std::unique_ptr<juce::PropertiesFile> file;
    Settings current;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsManager)
};

/** The current settings (the defaults if no editor is open). Message thread only. */
const Settings& get();

} // namespace gallium::settings
