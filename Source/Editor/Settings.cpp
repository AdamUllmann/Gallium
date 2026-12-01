#include "Settings.h"

namespace gallium::settings
{

namespace
{
    const Settings* activeSettings = nullptr;

    // Names as saved in the settings file, in enum order.
    const juce::StringArray zoomCurveKeys    { "easeOut", "linear", "easeInOut", "exponential" };
    const juce::StringArray scrollActionKeys { "zoom", "pan" };

    template <typename Enum>
    Enum readChoice (juce::PropertiesFile& f, const char* key, const juce::StringArray& names, Enum fallback)
    {
        const auto index = names.indexOf (f.getValue (key, names[(int) fallback]));
        return index >= 0 ? (Enum) index : fallback;
    }
}

double applyZoomCurve (ZoomCurve curve, double t) noexcept
{
    t = juce::jlimit (0.0, 1.0, t);

    switch (curve)
    {
        case ZoomCurve::linear:      return t;
        case ZoomCurve::easeInOut:   return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow (-2.0 * t + 2.0, 3.0) * 0.5;
        case ZoomCurve::exponential: return t >= 1.0 ? 1.0 : 1.0 - std::pow (2.0, -10.0 * t);
        case ZoomCurve::easeOut:
        default:                     return 1.0 - std::pow (1.0 - t, 3.0);
    }
}

juce::StringArray zoomCurveNames()    { return { "Ease out", "Linear", "Ease in and out", "Exponential" }; }
juce::StringArray scrollActionNames() { return { "Zooms", "Pans (Ctrl/Cmd + scroll zooms)" }; }

//==============================================================================
SettingsManager::SettingsManager()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Gallium";
    options.filenameSuffix = ".settings";
   #if JUCE_LINUX || JUCE_BSD
    options.folderName = ".config/Gallium";   // JUCE would otherwise use a visible ~/Gallium
   #else
    options.folderName = "Gallium";
   #endif
    options.osxLibrarySubFolder = "Application Support";
    options.ignoreCaseOfKeyNames = true;
    file = std::make_unique<juce::PropertiesFile> (options);

    load();
    activeSettings = &current;
}

SettingsManager::~SettingsManager()
{
    file->saveIfNeeded();
    activeSettings = nullptr;
}

juce::File SettingsManager::getFile() const
{
    return file->getFile();
}

void SettingsManager::load()
{
    const Settings d; // defaults
    auto& f = *file;

    current.skin           = f.getValue ("skin", d.skin);
    current.showTooltips   = f.getBoolValue ("showTooltips", d.showTooltips);
    current.scrollAction   = readChoice (f, "scrollAction", scrollActionKeys, d.scrollAction);
    current.zoomSpeed      = juce::jlimit (minZoomSpeed, maxZoomSpeed, f.getDoubleValue ("zoomSpeed", d.zoomSpeed));
    current.zoomSmoothness = juce::jlimit (0.0, 1.0, f.getDoubleValue ("zoomSmoothness", d.zoomSmoothness));
    current.zoomCurve      = readChoice (f, "zoomCurve", zoomCurveKeys, d.zoomCurve);
    current.invertZoom     = f.getBoolValue ("invertZoom", d.invertZoom);
    current.snapToGrid     = f.getBoolValue ("snapToGrid", d.snapToGrid);
    current.confirmDeletes = f.getBoolValue ("confirmDeletes", d.confirmDeletes);
    current.showExplorer   = f.getBoolValue ("showExplorer", d.showExplorer);
}

void SettingsManager::save()
{
    auto& f = *file;
    f.setValue ("skin", current.skin);
    f.setValue ("showTooltips", current.showTooltips);
    f.setValue ("scrollAction", scrollActionKeys[(int) current.scrollAction]);
    f.setValue ("zoomSpeed", current.zoomSpeed);
    f.setValue ("zoomSmoothness", current.zoomSmoothness);
    f.setValue ("zoomCurve", zoomCurveKeys[(int) current.zoomCurve]);
    f.setValue ("invertZoom", current.invertZoom);
    f.setValue ("snapToGrid", current.snapToGrid);
    f.setValue ("confirmDeletes", current.confirmDeletes);
    f.setValue ("showExplorer", current.showExplorer);
    // Written to disk a moment later by PropertiesFile itself (and on
    // exit), so dragging a slider doesn't rewrite the file on every move.
}

void SettingsManager::update (const std::function<void (Settings&)>& edit)
{
    auto next = current;
    edit (next);
    next.zoomSpeed = juce::jlimit (minZoomSpeed, maxZoomSpeed, next.zoomSpeed);
    next.zoomSmoothness = juce::jlimit (0.0, 1.0, next.zoomSmoothness);
    current = next;
    save();
    sendChangeMessage();
}

void SettingsManager::resetToDefaults()
{
    update ([] (Settings& s)
    {
        const auto skin = s.skin;
        s = Settings();
        s.skin = skin;
    });
}

const Settings& get()
{
    static const Settings defaults;
    return activeSettings != nullptr ? *activeSettings : defaults;
}

} // namespace gallium::settings
