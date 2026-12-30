#include "Settings.h"
#include "Backups.h"
#include "../Graph/PackLibrary.h"
#include "../Graph/Sounds.h"
#include "../Graph/PatchLibrary.h"

namespace gallium::settings
{

namespace
{
    const Settings* activeSettings = nullptr;

    // Names as saved in the settings file, in enum order.
    const juce::StringArray zoomCurveKeys    { "easeOut", "linear", "easeInOut" }; // an unknown name (like the old "exponential") loads as the default
    const juce::StringArray scrollWheelKeys  { "auto", "zoom", "pan" }; // saved as "scrollWheel"; "scrollAction" is the older setting
    const juce::StringArray cableActivityKeys { "flow", "light", "off" };
    const juce::StringArray startWithKeys    { "starter", "empty", "file" };

    template <typename Enum>
    Enum readChoice (juce::PropertiesFile& f, const char* key, const juce::StringArray& names, Enum fallback)
    {
        const auto index = names.indexOf (f.getValue (key, names[(int) fallback]));
        return index >= 0 ? (Enum) index : fallback;
    }
}

double nearestInterfaceScale (double scale)
{
    double best = 1.0;
    for (auto s : interfaceScales)
        if (std::abs (s - scale) < std::abs (best - scale))
            best = s;
    return best;
}

int nearestBackupInterval (int minutes)
{
    int best = Settings().backupMinutes;
    for (auto m : editor::backups::intervals)
        if (std::abs (m - minutes) < std::abs (best - minutes))
            best = m;
    return best;
}

juce::File defaultFolder (Folder which)
{
    if (which == Folder::patches)
        return patches::defaultUserFolder();
    if (which == Folder::packs)
        return packs::defaultFolder();
    if (which == Folder::sounds)
        return sounds::defaultFolder (sounds::Kind::sound);
    if (which == Folder::wavetables)
        return sounds::defaultFolder (sounds::Kind::wavetable);

    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
               .getChildFile ("Gallium").getChildFile (which == Folder::skins ? "Skins" : "Autosave");
}

juce::String& chosenFolder (Settings& s, Folder which)
{
    switch (which)
    {
        case Folder::packs:   return s.packsFolder;
        case Folder::sounds:  return s.soundsFolder;
        case Folder::wavetables: return s.wavetablesFolder;
        case Folder::skins:   return s.skinsFolder;
        case Folder::backups: return s.backupsFolder;
        case Folder::patches: break;
    }
    return s.patchesFolder;
}

const juce::String& chosenFolder (const Settings& s, Folder which)
{
    switch (which)
    {
        case Folder::packs:   return s.packsFolder;
        case Folder::sounds:  return s.soundsFolder;
        case Folder::wavetables: return s.wavetablesFolder;
        case Folder::skins:   return s.skinsFolder;
        case Folder::backups: return s.backupsFolder;
        case Folder::patches: break;
    }
    return s.patchesFolder;
}

juce::StringArray* earlierFolders (Settings& s, Folder which)
{
    return which == Folder::sounds ? &s.earlierSoundsFolders : which == Folder::wavetables ? &s.earlierWavetablesFolders : nullptr;
}

juce::File folder (const Settings& s, Folder which)
{
    const auto& chosen = chosenFolder (s, which);
    auto f = juce::File::isAbsolutePath (chosen) ? juce::File (chosen) : defaultFolder (which);
    f.createDirectory();
    return f;
}

juce::StringArray zoomCurveNames()    { return { "Ease out", "Linear", "Ease in and out" }; }
juce::StringArray scrollActionNames() { return { "Trackpad pans, mouse wheel zooms", "Always zooms", "Always pans (Ctrl/Cmd + scroll zooms)" }; }
juce::StringArray cableActivityNames() { return { "Light up and show it moving", "Light up", "Stay the same" }; }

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
    current.interfaceScale = nearestInterfaceScale (f.getDoubleValue ("interfaceScale", d.interfaceScale));
    current.showTooltips   = f.getBoolValue ("showTooltips", d.showTooltips);
    // "scrollWheel" replaced "scrollAction" (zoom or pan) when the trackpad
    // choice came in. Zoom was the old default, and a mouse wheel still
    // zooms with the new one, so an old "zoom" becomes it; "pan" stays.
    if (f.containsKey ("scrollWheel"))
        current.scrollAction = readChoice (f, "scrollWheel", scrollWheelKeys, d.scrollAction);
    else
        current.scrollAction = f.getValue ("scrollAction") == "pan" ? ScrollAction::pan : d.scrollAction;
    current.zoomSpeed      = juce::jlimit (minZoomSpeed, maxZoomSpeed, f.getDoubleValue ("zoomSpeed", d.zoomSpeed));
    current.zoomSmoothness = juce::jlimit (0.0, 1.0, f.getDoubleValue ("zoomSmoothness", d.zoomSmoothness));
    current.zoomCurve      = readChoice (f, "zoomCurve", zoomCurveKeys, d.zoomCurve);
    current.invertZoom     = f.getBoolValue ("invertZoom", d.invertZoom);
    current.simplifyZoomedOut = f.getBoolValue ("simplifyZoomedOut", d.simplifyZoomedOut);
    current.snapToGrid     = f.getBoolValue ("snapToGrid", d.snapToGrid);
    current.startWith      = readChoice (f, "newPatch", startWithKeys, d.startWith);
    current.startPatchFile = f.getValue ("newPatchFile", d.startPatchFile);
    current.backupMinutes  = nearestBackupInterval (f.getIntValue ("backupMinutes", d.backupMinutes));
    current.cableActivity  = readChoice (f, "cableActivity", cableActivityKeys, d.cableActivity);
    current.cableThickness = juce::jlimit (minCableThickness, maxCableThickness, f.getDoubleValue ("cableThickness", d.cableThickness));
    current.canvasLogo     = juce::jlimit (0.0, maxCanvasLogo, f.getDoubleValue ("canvasLogo", d.canvasLogo));
    current.confirmDeletes = f.getBoolValue ("confirmDeletes", d.confirmDeletes);
    current.showExplorer   = f.getBoolValue ("showExplorer", d.showExplorer);
    current.keepSeconds    = juce::jlimit (30, 3600, f.getIntValue ("keepSeconds", d.keepSeconds));
    current.patchesFolder  = f.getValue ("patchesFolder", d.patchesFolder);
    current.packsFolder    = f.getValue ("packsFolder", d.packsFolder);
    current.soundsFolder   = f.getValue ("soundsFolder", d.soundsFolder);
    current.earlierSoundsFolders = juce::StringArray::fromTokens (f.getValue ("earlierSoundsFolders"), "|", "");
    current.wavetablesFolder = f.getValue ("wavetablesFolder", d.wavetablesFolder);
    current.earlierWavetablesFolders = juce::StringArray::fromTokens (f.getValue ("earlierWavetablesFolders"), "|", "");
    current.skinsFolder    = f.getValue ("skinsFolder", d.skinsFolder);
    current.backupsFolder  = f.getValue ("backupsFolder", d.backupsFolder);
    current.lookForUpdates = f.getBoolValue ("lookForUpdates", d.lookForUpdates);
    current.latestVersion  = f.getValue ("latestVersion", d.latestVersion);
    current.skippedVersion = f.getValue ("skippedVersion", d.skippedVersion);
    current.lastLooked     = f.getValue ("lastLooked").getLargeIntValue();
    applyFolders();
}

void SettingsManager::applyFolders()
{
    // The patches, packs and sounds are below the editor and don't read settings: tell them.
    const auto fileOrDefault = [] (const juce::String& path) { return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File(); };
    patches::setUserFolder (fileOrDefault (current.patchesFolder));
    packs::setFolder (fileOrDefault (current.packsFolder));
    const auto setFolder = [&] (sounds::Kind kind, const juce::String& path, const juce::StringArray& before)
    {
        std::vector<juce::File> earlier;
        for (const auto& p : before)
            if (const auto dir = fileOrDefault (p); dir != juce::File())
                earlier.push_back (dir);
        sounds::setFolder (kind, fileOrDefault (path), std::move (earlier));
    };
    setFolder (sounds::Kind::sound, current.soundsFolder, current.earlierSoundsFolders);
    setFolder (sounds::Kind::wavetable, current.wavetablesFolder, current.earlierWavetablesFolders);
}

void SettingsManager::save()
{
    auto& f = *file;
    f.setValue ("skin", current.skin);
    f.setValue ("interfaceScale", current.interfaceScale);
    f.setValue ("showTooltips", current.showTooltips);
    f.setValue ("scrollWheel", scrollWheelKeys[(int) current.scrollAction]);
    f.setValue ("scrollAction", current.scrollAction == ScrollAction::pan ? "pan" : "zoom"); // for older versions
    f.setValue ("zoomSpeed", current.zoomSpeed);
    f.setValue ("zoomSmoothness", current.zoomSmoothness);
    f.setValue ("zoomCurve", zoomCurveKeys[(int) current.zoomCurve]);
    f.setValue ("invertZoom", current.invertZoom);
    f.setValue ("simplifyZoomedOut", current.simplifyZoomedOut);
    f.setValue ("snapToGrid", current.snapToGrid);
    f.setValue ("newPatch", startWithKeys[(int) current.startWith]);
    f.setValue ("newPatchFile", current.startPatchFile);
    f.setValue ("backupMinutes", current.backupMinutes);
    f.setValue ("cableActivity", cableActivityKeys[(int) current.cableActivity]);
    f.setValue ("cableThickness", current.cableThickness);
    f.setValue ("canvasLogo", current.canvasLogo);
    f.setValue ("confirmDeletes", current.confirmDeletes);
    f.setValue ("showExplorer", current.showExplorer);
    f.setValue ("keepSeconds", current.keepSeconds);
    f.setValue ("patchesFolder", current.patchesFolder);
    f.setValue ("packsFolder", current.packsFolder);
    f.setValue ("soundsFolder", current.soundsFolder);
    f.setValue ("earlierSoundsFolders", current.earlierSoundsFolders.joinIntoString ("|"));
    f.setValue ("wavetablesFolder", current.wavetablesFolder);
    f.setValue ("earlierWavetablesFolders", current.earlierWavetablesFolders.joinIntoString ("|"));
    f.setValue ("skinsFolder", current.skinsFolder);
    f.setValue ("backupsFolder", current.backupsFolder);
    f.setValue ("lookForUpdates", current.lookForUpdates);
    f.setValue ("latestVersion", current.latestVersion);
    f.setValue ("skippedVersion", current.skippedVersion);
    f.setValue ("lastLooked", current.lastLooked);
    // Written to disk a moment later by PropertiesFile itself (and on
    // exit), so dragging a slider doesn't rewrite the file on every move.
}

void SettingsManager::update (const std::function<void (Settings&)>& edit)
{
    auto next = current;
    edit (next);
    next.interfaceScale = nearestInterfaceScale (next.interfaceScale);
    next.backupMinutes = nearestBackupInterval (next.backupMinutes);
    next.zoomSpeed = juce::jlimit (minZoomSpeed, maxZoomSpeed, next.zoomSpeed);
    next.zoomSmoothness = juce::jlimit (0.0, 1.0, next.zoomSmoothness);
    next.cableThickness = juce::jlimit (minCableThickness, maxCableThickness, next.cableThickness);
    current = next;
    applyFolders();
    save();
    sendChangeMessage();
}

const Settings& get()
{
    static const Settings defaults;
    return activeSettings != nullptr ? *activeSettings : defaults;
}

} // namespace gallium::settings
