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
    is the one place they're defined. docs/USAGE.md lists them too; keep
    the two in step.
*/

namespace gallium::settings
{

enum class ZoomCurve    { easeOut, linear, easeInOut, exponential };
enum class ScrollAction { zoom, pan };

struct Settings
{
    // -- Appearance ----------------------------------------------------------
    juce::String skin { "builtin:Dark" };     // see SkinManager for the id format
    bool showTooltips = true;

    // -- Canvas ----------------------------------------------------------------
    ScrollAction scrollAction = ScrollAction::zoom; // pan: the wheel pans, Ctrl/Cmd + wheel zooms
    double zoomSpeed = 1.0;                   // 0.25 - 3.0: how far one scroll step zooms, relative to the original speed (1.0)
    double zoomSmoothness = 0.6;              // 0 - 1: 0 jumps straight to the new zoom; 1 glides there over 0.6 s
    ZoomCurve zoomCurve = ZoomCurve::easeOut; // the shape of that glide
    bool invertZoom = false;
    bool snapToGrid = false;                  // dragged nodes land on a 16 px grid

    // -- Editing ---------------------------------------------------------------
    bool confirmDeletes = true;               // ask before deleting a node or a macro
    bool showExplorer = true;                 // the graph explorer starts open
};

/** Ranges for the numeric settings, shared by the settings panel and loading. */
inline constexpr double minZoomSpeed = 0.25, maxZoomSpeed = 3.0;

/** Longest zoom glide, at 100% smoothness. 50% is about how zooming felt before this was adjustable. */
inline constexpr double maxZoomGlideMs = 600.0;

/** The zoom glide's progress for time t (0 - 1) on a curve. */
double applyZoomCurve (ZoomCurve curve, double t) noexcept;

juce::StringArray zoomCurveNames();      // in enum order, for display
juce::StringArray scrollActionNames();   // in enum order, for display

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
