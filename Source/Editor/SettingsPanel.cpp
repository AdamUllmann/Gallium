#include "SettingsPanel.h"
#include "Logo.h"
#include "Skin.h"
#include "AppInfo.h"
#include "Backups.h"
#include "MenuPlacement.h"
#include "UpdateChecker.h"
#include "../Graph/PackLibrary.h"
#include "../Graph/PatchLibrary.h"
#include "../Graph/Sounds.h"

namespace gallium::editor
{

namespace
{
    constexpr int labelWidth = 160;
    constexpr int rowGap = 8;
    constexpr int tabListWidth = 150;
    constexpr int tabHeight = 30;

    // The tab the panel opens on: the one last shown, in any Gallium window,
    // for as long as the host keeps Gallium loaded.
    int lastTab = 0;

    juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
    double fromPercent (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue() / 100.0; }

    void stylePercentSlider (juce::Slider& slider)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
        slider.textFromValueFunction = [] (double v) { return percent (v); };
        slider.valueFromTextFunction = [] (const juce::String& t) { return fromPercent (t); };
    }

    /** A path as people know it: ~/... on macOS and Linux. */
    juce::String displayPath (const juce::File& file)
    {
        auto path = file.getFullPathName();
       #if ! JUCE_WINDOWS
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
        if (path.startsWith (home + "/"))
            path = "~" + path.substring (home.length());
       #endif
        return path;
    }
}

//==============================================================================
/**
    One tab's contents. layout() places its controls top to bottom and says
    how tall it is; the panel scrolls it when the window is too short.
*/
class SettingsPanel::Page : public juce::Component
{
public:
    Page (SettingsPanel& ownerPanel, juce::String tabName) : owner (ownerPanel), name (std::move (tabName)) {}

    const juce::String name;

    /** Re-reads every control from the current settings. */
    virtual void refresh() = 0;

    /** Places the controls (when `apply`) and returns the height they need. */
    virtual int layout (bool apply) = 0;

    /** Whether this tab has a Reset button, and what it puts back. */
    virtual bool hasReset() const { return false; }
    virtual juce::String resetTooltip() const { return "Put this tab's settings back to their defaults"; }
    virtual void reset (settings::Settings&, const settings::Settings& /*defaults*/) {}

    int getIdealHeight() { return layout (false); }
    void resized() override { layout (true); }

protected:
    settings::SettingsManager& settingsManager() { return *owner.settings; }
    ConfirmationOverlay& confirmation() { return owner.confirm; }
    skin::SkinManager& skinManager() { return *owner.skins; }
    const settings::Settings& current() { return owner.settings->get(); }

    /** Changes a setting, unless the change came from refresh() itself. */
    void set (const std::function<void (settings::Settings&)>& edit)
    {
        if (! refreshing)
            owner.settings->update (edit);
    }

    /** Lays controls out in rows, top to bottom. */
    struct Rows
    {
        Page& page;
        bool apply;
        int y = 0;

        juce::Rectangle<int> row (int height)
        {
            juce::Rectangle<int> r (0, y, page.getWidth(), height);
            y += height + rowGap;
            return r;
        }

        void labelled (juce::Label& label, juce::Component& control, int controlWidth, int height = 24)
        {
            auto r = row (height);
            if (apply)
            {
                label.setBounds (r.removeFromLeft (labelWidth));
                control.setBounds (controlWidth > 0 ? r.removeFromLeft (juce::jmin (controlWidth, r.getWidth())) : r);
            }
        }

        void toggle (juce::ToggleButton& t)
        {
            const auto r = row (22);
            if (apply)
                t.setBounds (r);
        }

        void gap (int height) { y += height; }
    };

    void addLabel (juce::Label& l)
    {
        l.setFont (juce::Font (juce::FontOptions (13.5f)));
        addAndMakeVisible (l);
    }

    SettingsPanel& owner;
    bool refreshing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Page)
};

namespace
{
//==============================================================================
class AppearancePage : public SettingsPanel::Page
{
public:
    AppearancePage (SettingsPanel& p, std::function<void()>& onNewSkin, std::function<void()>& onInstallSkin)
        : Page (p, "Appearance")
    {
        for (auto* l : { &skinLabel, &sizeLabel, &cableLabel, &thicknessLabel, &logoLabel })
            addLabel (*l);

        for (auto scale : settings::interfaceScales)
            sizeBox.addItem (percent (scale), sizeBox.getNumItems() + 1);
        sizeBox.setTooltip ("How big Gallium's window and everything in it is drawn");
        sizeBox.onChange = [this]
        {
            const int index = sizeBox.getSelectedId() - 1;
            if (juce::isPositiveAndBelow (index, (int) std::size (settings::interfaceScales)))
                set ([v = settings::interfaceScales[index]] (auto& s) { s.interfaceScale = v; });
        };
        addAndMakeVisible (sizeBox);

        skinBox.onChange = [this]
        {
            const int index = skinBox.getSelectedId() - 1;
            if (! refreshing && juce::isPositiveAndBelow (index, skinIds.size()))
                skinManager().select (skinIds[index]);
        };
        addAndMakeVisible (skinBox);

        duplicateButton.setTooltip ("Save the current skin as a new skin file you can edit");
        duplicateButton.onClick = [&onNewSkin] { if (onNewSkin) onNewSkin(); };
        editButton.setTooltip ("Open this skin's file in your text editor. Gallium updates whenever you save it");
        editButton.onClick = [this] { skinManager().getActiveFile().startAsProcess(); };
        installButton.setTooltip ("Add a skin file someone sent you");
        installButton.onClick = [&onInstallSkin] { if (onInstallSkin) onInstallSkin(); };
        folderButton.setTooltip ("Open the folder your skins are kept in");
        folderButton.onClick = [this] { skinManager().getSkinsFolder().startAsProcess(); };
        for (auto* b : { &duplicateButton, &editButton, &installButton, &folderButton })
            addAndMakeVisible (*b);

        cableBox.addItemList (settings::cableActivityNames(), 1);
        cableBox.setTooltip ("What a cable does while a signal is flowing through it");
        cableBox.onChange = [this]
        {
            set ([v = cableBox.getSelectedId() - 1] (auto& s) { s.cableActivity = (settings::CableActivity) v; });
        };
        addAndMakeVisible (cableBox);

        thicknessSlider.setRange (settings::minCableThickness, settings::maxCableThickness, 0.05);
        thicknessSlider.setSkewFactorFromMidPoint (1.0);
        thicknessSlider.onValueChange = [this] { set ([v = thicknessSlider.getValue()] (auto& s) { s.cableThickness = v; }); };
        thicknessSlider.setTooltip ("How thick cables are drawn. 100% is the skin's own width");
        stylePercentSlider (thicknessSlider);
        addAndMakeVisible (thicknessSlider);

        logoSlider.setRange (0.0, settings::maxCanvasLogo, 0.005);
        logoSlider.onValueChange = [this] { set ([v = logoSlider.getValue()] (auto& s) { s.canvasLogo = v; }); };
        logoSlider.setTooltip ("How strongly Gallium's logo shows, faintly, behind the canvas. All the way left hides it");
        stylePercentSlider (logoSlider);
        logoSlider.textFromValueFunction = [] (double v)
        {
            return v <= 0.0 ? juce::String ("Off") : juce::String (v * 100.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "%";
        };
        logoSlider.valueFromTextFunction = [] (const juce::String& t) { return t.containsIgnoreCase ("off") ? 0.0 : fromPercent (t); };
        addAndMakeVisible (logoSlider);

        tooltipsToggle.onClick = [this] { set ([v = tooltipsToggle.getToggleState()] (auto& s) { s.showTooltips = v; }); };
        addAndMakeVisible (tooltipsToggle);
    }

    void refresh() override
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto& s = current();

        skinBox.clear (juce::dontSendNotification);
        skinIds.clear();
        // Built-in skins, with all but the main ones in a "More skins" sub-menu, then the user's.
        const auto entries = skinManager().getSkins();
        juce::PopupMenu more;
        skinBox.addSectionHeading ("Built-in skins");
        for (const auto& e : entries)
        {
            if (! e.builtIn)
                continue;
            skinIds.add (e.id);
            if (e.more)
                more.addItem (skinIds.size(), e.name);
            else
                skinBox.addItem (e.name, skinIds.size());
        }
        if (more.getNumItems() > 0)
            skinBox.getRootMenu()->addSubMenu ("More skins", more);

        bool userHeadingAdded = false;
        for (const auto& e : entries)
        {
            if (e.builtIn)
                continue;
            if (! userHeadingAdded)
            {
                skinBox.addSectionHeading ("Your skins");
                userHeadingAdded = true;
            }
            skinIds.add (e.id);
            skinBox.addItem (e.name, skinIds.size());
        }
        skinBox.setSelectedId (skinIds.indexOf (skinManager().getActiveId()) + 1, juce::dontSendNotification);
        editButton.setEnabled (! skinManager().isActiveBuiltIn());

        for (int i = 0; i < (int) std::size (settings::interfaceScales); ++i)
            if (settings::interfaceScales[i] == s.interfaceScale)
                sizeBox.setSelectedId (i + 1, juce::dontSendNotification);
        cableBox.setSelectedId ((int) s.cableActivity + 1, juce::dontSendNotification);
        thicknessSlider.setValue (s.cableThickness, juce::dontSendNotification);
        logoSlider.setValue (s.canvasLogo, juce::dontSendNotification);
        logoSlider.updateText();
        tooltipsToggle.setToggleState (s.showTooltips, juce::dontSendNotification);
    }

    int layout (bool apply) override
    {
        Rows rows { *this, apply };
        rows.labelled (skinLabel, skinBox, 220);
        {
            auto r = rows.row (24);
            if (apply)
            {
                r.removeFromLeft (labelWidth);
                const int w = (r.getWidth() - 3 * 6) / 4;
                for (auto* b : { &duplicateButton, &editButton, &installButton, &folderButton })
                {
                    b->setBounds (r.removeFromLeft (w));
                    r.removeFromLeft (6);
                }
            }
        }
        rows.gap (6);
        rows.labelled (sizeLabel, sizeBox, 120);
        rows.gap (6);
        rows.labelled (cableLabel, cableBox, 260);
        rows.labelled (thicknessLabel, thicknessSlider, 0);
        rows.gap (6);
        rows.labelled (logoLabel, logoSlider, 0);
        rows.gap (6);
        rows.toggle (tooltipsToggle);
        return rows.y;
    }

    bool hasReset() const override { return true; }
    juce::String resetTooltip() const override { return "Put this tab's settings back to their defaults. Your skin stays as it is"; }
    void reset (settings::Settings& s, const settings::Settings& d) override
    {
        s.interfaceScale = d.interfaceScale;
        s.cableActivity = d.cableActivity;
        s.cableThickness = d.cableThickness;
        s.canvasLogo = d.canvasLogo;
        s.showTooltips = d.showTooltips;
    }

private:
    juce::Label skinLabel { {}, "Skin" }, sizeLabel { {}, "Interface size" }, cableLabel { {}, "Cables with a signal" }, thicknessLabel { {}, "Cable thickness" },
               logoLabel { {}, "Logo behind canvas" };
    juce::ComboBox skinBox, sizeBox, cableBox;
    juce::StringArray skinIds; // skinBox item id - 1 -> skin id
    juce::TextButton duplicateButton { "Duplicate..." }, editButton { "Edit file" },
                     installButton { "Install..." }, folderButton { "Open folder" };
    juce::Slider thicknessSlider, logoSlider;
    juce::ToggleButton tooltipsToggle { "Show tooltips" };
};

//==============================================================================
class NavigationPage : public SettingsPanel::Page
{
public:
    explicit NavigationPage (SettingsPanel& p) : Page (p, "Navigation")
    {
        for (auto* l : { &scrollLabel, &speedLabel, &smoothLabel, &curveLabel })
            addLabel (*l);

        scrollBox.addItemList (settings::scrollActionNames(), 1);
        scrollBox.onChange = [this]
        {
            set ([v = scrollBox.getSelectedId() - 1] (auto& s) { s.scrollAction = (settings::ScrollAction) v; });
        };
        scrollBox.setTooltip ("What scrolling does on the canvas. Pinching a trackpad always zooms.");
        addAndMakeVisible (scrollBox);

        speedSlider.setRange (settings::minZoomSpeed, settings::maxZoomSpeed, 0.05);
        speedSlider.setSkewFactorFromMidPoint (1.0);
        speedSlider.onValueChange = [this] { set ([v = speedSlider.getValue()] (auto& s) { s.zoomSpeed = v; }); };
        speedSlider.setTooltip ("How far each scroll step zooms. 100% is the original speed");

        smoothSlider.setRange (0.0, 1.0, 0.01);
        smoothSlider.onValueChange = [this] { set ([v = smoothSlider.getValue()] (auto& s) { s.zoomSmoothness = v; }); };
        smoothSlider.setTooltip ("0% jumps straight to the new zoom; 100% glides there over 0.6 seconds");

        for (auto* slider : { &speedSlider, &smoothSlider })
        {
            stylePercentSlider (*slider);
            addAndMakeVisible (*slider);
        }

        curveBox.addItemList (settings::zoomCurveNames(), 1);
        curveBox.setTooltip ("How the zoom moves toward where you've scrolled (when smoothness is above 0%)");
        curveBox.onChange = [this]
        {
            set ([v = curveBox.getSelectedId() - 1] (auto& s) { s.zoomCurve = (settings::ZoomCurve) v; });
        };
        addAndMakeVisible (curveBox);

        invertToggle.onClick = [this] { set ([v = invertToggle.getToggleState()] (auto& s) { s.invertZoom = v; }); };
        addAndMakeVisible (invertToggle);

        simplifyToggle.setTooltip ("Zoomed out below 45%, draw each node as a block with its name, so a big patch reads as a map. "
                                   "Off: nodes keep all their controls at every zoom.");
        simplifyToggle.onClick = [this] { set ([v = simplifyToggle.getToggleState()] (auto& s) { s.simplifyZoomedOut = v; }); };
        addAndMakeVisible (simplifyToggle);
    }

    void refresh() override
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto& s = current();
        scrollBox.setSelectedId ((int) s.scrollAction + 1, juce::dontSendNotification);
        speedSlider.setValue (s.zoomSpeed, juce::dontSendNotification);
        smoothSlider.setValue (s.zoomSmoothness, juce::dontSendNotification);
        curveBox.setSelectedId ((int) s.zoomCurve + 1, juce::dontSendNotification);
        curveBox.setEnabled (s.zoomSmoothness > 0.0);
        invertToggle.setToggleState (s.invertZoom, juce::dontSendNotification);
        simplifyToggle.setToggleState (s.simplifyZoomedOut, juce::dontSendNotification);
    }

    int layout (bool apply) override
    {
        Rows rows { *this, apply };
        rows.labelled (scrollLabel, scrollBox, 260);
        rows.labelled (speedLabel, speedSlider, 0);
        rows.labelled (smoothLabel, smoothSlider, 0);
        rows.labelled (curveLabel, curveBox, 220);
        rows.gap (6);
        rows.toggle (invertToggle);
        rows.toggle (simplifyToggle);
        return rows.y;
    }

    bool hasReset() const override { return true; }
    void reset (settings::Settings& s, const settings::Settings& d) override
    {
        s.scrollAction = d.scrollAction;
        s.zoomSpeed = d.zoomSpeed;
        s.zoomSmoothness = d.zoomSmoothness;
        s.zoomCurve = d.zoomCurve;
        s.invertZoom = d.invertZoom;
        s.simplifyZoomedOut = d.simplifyZoomedOut;
    }

private:
    juce::Label scrollLabel { {}, "Scroll wheel" }, speedLabel { {}, "Zoom speed" },
                smoothLabel { {}, "Zoom smoothness" }, curveLabel { {}, "Zoom curve" };
    juce::ComboBox scrollBox, curveBox;
    juce::Slider speedSlider, smoothSlider;
    juce::ToggleButton invertToggle { "Invert zoom direction" };
    juce::ToggleButton simplifyToggle { "Simplify nodes when zoomed out" };
};

//==============================================================================
class EditingPage : public SettingsPanel::Page
{
public:
    explicit EditingPage (SettingsPanel& p) : Page (p, "Editing")
    {
        addLabel (startLabel);
        startBox.setTooltip ("What New starts with, and Gallium when you add it to a track");
        startBox.onChange = [this] { startChosen(); };
        addAndMakeVisible (startBox);

        addLabel (backupLabel);
        for (auto minutes : backups::intervals)
            backupBox.addItem (minutes == 0 ? juce::String ("Never")
                               : minutes == 1 ? juce::String ("Every minute")
                               : "Every " + juce::String (minutes) + " minutes", minutes + 1);
        backupBox.setTooltip ("How often a changed patch is backed up to Documents/Gallium/Autosave (Settings > Files)");
        backupBox.onChange = [this] { set ([v = backupBox.getSelectedId() - 1] (auto& s) { s.backupMinutes = v; }); };
        addAndMakeVisible (backupBox);

        snapToggle.onClick = [this] { set ([v = snapToggle.getToggleState()] (auto& s) { s.snapToGrid = v; }); };
        confirmToggle.onClick = [this] { set ([v = confirmToggle.getToggleState()] (auto& s) { s.confirmDeletes = v; }); };
        explorerToggle.onClick = [this] { set ([v = explorerToggle.getToggleState()] (auto& s) { s.showExplorer = v; }); };

        for (auto* t : { &snapToggle, &confirmToggle, &explorerToggle })
            addAndMakeVisible (*t);
    }

    void refresh() override
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto& s = current();

        // The starter synth, an empty patch, the patch file chosen (if
        // any), and one to choose another.
        startBox.clear (juce::dontSendNotification);
       #if defined (JucePlugin_IsSynth) && JucePlugin_IsSynth
        startBox.addItem ("The starter synth", starterId);
        startBox.addItem ("An empty patch", emptyId);
       #else
        startBox.addItem ("Audio In to Audio Out", starterId); // Gallium FX: the starter and the empty patch are the same
       #endif
        const juce::File file (juce::File::isAbsolutePath (s.startPatchFile) ? s.startPatchFile : juce::String());
        if (file != juce::File())
            startBox.addItem (file.getFileNameWithoutExtension() + (file.existsAsFile() ? "" : " (missing)"), fileId);
        startBox.addSeparator();
        startBox.addItem ("Choose a patch...", chooseId);
        startBox.setSelectedId (s.startWith == settings::StartWith::empty && startBox.indexOfItemId (emptyId) >= 0 ? emptyId
                                : s.startWith == settings::StartWith::patchFile && file != juce::File() ? fileId
                                : starterId, juce::dontSendNotification);
        startBox.setTooltip (file != juce::File() && s.startWith == settings::StartWith::patchFile
                                 ? file.getFullPathName()
                                 : juce::String ("What New starts with, and Gallium when you add it to a track"));

        backupBox.setSelectedId (s.backupMinutes + 1, juce::dontSendNotification);
        snapToggle.setToggleState (s.snapToGrid, juce::dontSendNotification);
        confirmToggle.setToggleState (s.confirmDeletes, juce::dontSendNotification);
        explorerToggle.setToggleState (s.showExplorer, juce::dontSendNotification);
    }

    int layout (bool apply) override
    {
        Rows rows { *this, apply };
        rows.labelled (startLabel, startBox, 260);
        rows.labelled (backupLabel, backupBox, 200);
        rows.gap (6);
        rows.toggle (snapToggle);
        rows.toggle (confirmToggle);
        rows.toggle (explorerToggle);
        return rows.y;
    }

    bool hasReset() const override { return true; }
    void reset (settings::Settings& s, const settings::Settings& d) override
    {
        s.startWith = d.startWith;
        s.startPatchFile = d.startPatchFile;
        s.backupMinutes = d.backupMinutes;
        s.snapToGrid = d.snapToGrid;
        s.confirmDeletes = d.confirmDeletes;
        s.showExplorer = d.showExplorer;
    }

private:
    enum { starterId = 1, emptyId, fileId, chooseId };

    void startChosen()
    {
        if (refreshing)
            return;

        switch (startBox.getSelectedId())
        {
            case starterId: set ([] (auto& s) { s.startWith = settings::StartWith::starter; }); break;
            case emptyId:   set ([] (auto& s) { s.startWith = settings::StartWith::empty; }); break;
            case fileId:    set ([] (auto& s) { s.startWith = settings::StartWith::patchFile; }); break;
            case chooseId:  choosePatchFile(); break;
            default: break;
        }
    }

    void choosePatchFile()
    {
        refresh(); // "Choose a patch..." isn't a choice in itself: show what's set until one is picked

        chooser = std::make_unique<juce::FileChooser> ("Start new patches with...", patches::userFolder(), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<EditingPage> (this)] (const juce::FileChooser& fc)
            {
                if (safe == nullptr || ! fc.getResult().existsAsFile())
                    return;

                safe->set ([path = fc.getResult().getFullPathName()] (auto& s)
                {
                    s.startWith = settings::StartWith::patchFile;
                    s.startPatchFile = path;
                });
            });
    }

    juce::Label startLabel { {}, "New patches start with" }, backupLabel { {}, "Back up your work" };
    juce::ComboBox startBox, backupBox;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ToggleButton snapToggle { "Snap nodes to the grid when dragging" },
                       confirmToggle { "Ask before deleting nodes and macros" },
                       explorerToggle { "Show the graph explorer when Gallium opens" };
};

//==============================================================================
/**
    Where Gallium keeps your files, each with a button to open it -- and,
    for the folders, to choose another. Changing a folder offers to move
    what's in the old one across, so nothing seems to vanish.
*/
class FilesPage : public SettingsPanel::Page
{
public:
    explicit FilesPage (SettingsPanel& p) : Page (p, "Files")
    {
        addFolder (patchesRow, "Your patches", settings::Folder::patches, "patches",
                   "Open the folder Save and the patch browser use");
        addFolder (packsRow, "Your packs", settings::Folder::packs, "packs",
                   "Open the folder the packs you've added are kept in");
        addFolder (soundsRow, "Your sounds", settings::Folder::sounds, "sounds",
                   "Open the folder that holds the audio files your patches play");
        addFolder (wavetablesRow, "Your wavetables", settings::Folder::wavetables, "wavetables",
                   "Open the folder your wavetables are kept in. Any you put here are listed when you choose one for an Oscillator");
        addFolder (skinsRow, "Your skins", settings::Folder::skins, "skins",
                   "Open the folder your skins are kept in");
        addFolder (backupsRow, "Backups", settings::Folder::backups, "backups",
                   "Open the folder your patches are backed up to (Editing > Back up your work)");

        settingsRow.title.setText ("Settings", juce::dontSendNotification);
        styleRow (settingsRow);
        settingsRow.openButton.setButtonText ("Show file");
        settingsRow.openButton.setTooltip ("Show the file these settings are saved in");
        settingsRow.openButton.onClick = [this] { settingsManager().getFile().revealToUser(); };
    }

    void refresh() override
    {
        for (auto* r : rows())
        {
            const auto file = r == &settingsRow ? settingsManager().getFile() : settings::folder (current(), r->which);
            const bool chosen = r != &settingsRow && settings::chosenFolder (current(), r->which).isNotEmpty();
            const bool missing = r != &settingsRow && ! file.isDirectory();
            r->path.setText (displayPath (file) + (missing ? "  (can't be reached)" : ""), juce::dontSendNotification);
            r->path.setTooltip (file.getFullPathName() + (chosen ? "" : " (the default)"));
        }
    }

    int layout (bool apply) override
    {
        Rows rows_ { *this, apply };
        for (auto* r : rows())
        {
            auto area = rows_.row (40);
            if (apply)
            {
                auto buttons = area.removeFromRight (196);
                if (r == &settingsRow)
                {
                    r->openButton.setBounds (buttons.removeFromRight (100).withSizeKeepingCentre (100, 24));
                }
                else
                {
                    r->changeButton.setBounds (buttons.removeFromRight (90).withSizeKeepingCentre (90, 24));
                    buttons.removeFromRight (6);
                    r->openButton.setBounds (buttons.removeFromRight (100).withSizeKeepingCentre (100, 24));
                }
                area.removeFromRight (10);
                r->title.setBounds (area.removeFromTop (20));
                r->path.setBounds (area);
            }
        }
        return rows_.y;
    }

private:
    struct Row
    {
        juce::Label title, path;
        juce::TextButton openButton { "Open folder" }, changeButton { "Change..." };
        settings::Folder which = settings::Folder::patches;
        juce::String noun;   // "patches"
        std::unique_ptr<juce::FileChooser> chooser;
    };

    std::array<Row*, 7> rows() { return { &patchesRow, &packsRow, &soundsRow, &wavetablesRow, &skinsRow, &backupsRow, &settingsRow }; }

    void styleRow (Row& r)
    {
        addLabel (r.title);
        r.path.setFont (juce::Font (juce::FontOptions (12.0f)));
        r.path.getProperties().set ("skinColour", "textDim");
        r.path.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (r.path);
        addAndMakeVisible (r.openButton);
    }

    void addFolder (Row& r, const juce::String& title, settings::Folder which, const juce::String& noun,
                    const juce::String& openTooltip)
    {
        r.which = which;
        r.noun = noun;
        r.title.setText (title, juce::dontSendNotification);
        styleRow (r);

        r.openButton.setTooltip (openTooltip);
        r.openButton.onClick = [this, &r] { settings::folder (current(), r.which).startAsProcess(); };

        r.changeButton.setTooltip ("Keep your " + noun + " in another folder");
        r.changeButton.onClick = [this, &r] { showChangeMenu (r); };
        addAndMakeVisible (r.changeButton);
    }

    void showChangeMenu (Row& r)
    {
        const bool chosen = settings::chosenFolder (current(), r.which).isNotEmpty();
        juce::PopupMenu menu;
        menu.addItem (1, "Choose a folder...");
        menu.addItem (2, "Use the default, " + displayPath (settings::defaultFolder (r.which)), chosen);
        menu.showMenuAsync (menuAt (r.changeButton, r.changeButton.getScreenBounds().getBottomLeft()),
            [safe = juce::Component::SafePointer<FilesPage> (this), &r] (int result)
            {
                if (safe == nullptr)
                    return;
                if (result == 1)
                    safe->chooseFolder (r);
                else if (result == 2)
                    safe->switchFolder (r, juce::File());
            });
    }

    void chooseFolder (Row& r)
    {
        r.chooser = std::make_unique<juce::FileChooser> ("Keep your " + r.noun + " in...", settings::folder (current(), r.which));
        r.chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe = juce::Component::SafePointer<FilesPage> (this), &r] (const juce::FileChooser& fc)
            {
                if (safe != nullptr && fc.getResult().isDirectory())
                    safe->switchFolder (r, fc.getResult());
            });
    }

    /** Uses `chosen` (or the default, for a default File) from now on, then
        offers to move what's in the old folder there. */
    void switchFolder (Row& r, const juce::File& chosen)
    {
        const auto oldFolder = settings::folder (current(), r.which);
        const auto newFolder = chosen != juce::File() ? chosen : settings::defaultFolder (r.which);
        if (newFolder == oldFolder)
            return;

        set ([&r, &oldFolder, &newFolder, path = chosen != juce::File() ? chosen.getFullPathName() : juce::String()] (auto& s)
        {
            settings::chosenFolder (s, r.which) = path;
            if (auto* earlier = settings::earlierFolders (s, r.which))
            {
                earlier->removeString (newFolder.getFullPathName());
                earlier->addIfNotAlreadyThere (oldFolder.getFullPathName());
            }
        });
        refreshSkinIfMoved (r);

        // A pack is a folder, sounds and wavetables can be in folders, and everything else is a file.
        const bool packs = r.which == settings::Folder::packs, sounds = r.which == settings::Folder::sounds || r.which == settings::Folder::wavetables;
        juce::Array<juce::File> files;
        for (const auto& f : oldFolder.findChildFiles (packs ? juce::File::findDirectories : sounds ? juce::File::findFilesAndDirectories : juce::File::findFiles, false))
            if (! f.isHidden() && ! newFolder.isAChildOf (f) && f != newFolder)
                files.add (f);
        if (files.isEmpty())
            return;

        const juce::String one = packs ? "pack" : "file";
        confirmation().show (
            "Move your " + r.noun + " too?",
            "Gallium now keeps your " + r.noun + " in " + displayPath (newFolder) + ". There "
                + (files.size() == 1 ? "is 1 " + one : "are " + juce::String (files.size()) + " " + one + "s")
                + " in the old folder, " + displayPath (oldFolder) + ". Move them across? "
                "If you leave them, they stay where they are, and Gallium won't list them"
                + (sounds ? ", but patches that play them still will." : "."),
            "Move them",
            [safe = juce::Component::SafePointer<FilesPage> (this), &r, files, newFolder, oldFolder, sounds] (bool move)
            {
                if (safe == nullptr || ! move)
                    return;
                safe->moveFiles (r, files, newFolder);
                if (sounds)
                    gallium::sounds::moved (oldFolder, newFolder);
            },
            "Leave them");
    }

    void moveFiles (Row& r, const juce::Array<juce::File>& files, const juce::File& newFolder)
    {
        newFolder.createDirectory();
        juce::StringArray notMoved;
        for (const auto& f : files)
        {
            const auto target = newFolder.getChildFile (f.getFileName());
            if (f.isDirectory() ? ! gallium::packs::moveFolder (f, target) : target.exists() || ! f.moveFileTo (target))
                notMoved.add (f.getFileName());
        }
        refreshSkinIfMoved (r);
        refresh();

        if (! notMoved.isEmpty())
            confirmation().showMessage (
                r.which == settings::Folder::packs ? "Some packs weren't moved" : "Some files weren't moved",
                "These are still in the old folder, because " + displayPath (newFolder)
                    + " already has " + (r.which == settings::Folder::packs ? "packs" : "files")
                    + " with the same names (or they couldn't be moved):\n\n"
                    + notMoved.joinIntoString ("\n"),
                "OK", [] {});
    }

    /** A skin of the user's is read from the skins folder: read it again from the new one. */
    void refreshSkinIfMoved (Row& r)
    {
        if (r.which == settings::Folder::skins && ! skinManager().isActiveBuiltIn())
            skinManager().select (skinManager().getActiveId());
    }

    Row patchesRow, packsRow, soundsRow, wavetablesRow, skinsRow, backupsRow, settingsRow;
};

//==============================================================================
/** Which Gallium this is, where to find out more, and how to report a bug. */
class AboutPage : public SettingsPanel::Page
{
public:
    explicit AboutPage (SettingsPanel& p) : Page (p, "About")
    {
        addAndMakeVisible (logoView);

        nameLabel.setText ("Gallium " + app::version(), juce::dontSendNotification);
        nameLabel.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        addAndMakeVisible (nameLabel);

        for (auto* l : { &runningLabel, &byLabel, &noticesLabel })
        {
            l->setFont (juce::Font (juce::FontOptions (12.5f)));
            l->getProperties().set ("skinColour", "textDim");
            addAndMakeVisible (*l);
        }
        byLabel.setText ("Made by Ullmann Audio", juce::dontSendNotification);
        noticesLabel.setText ("Built with JUCE. The licenses of the software Gallium includes are in the "
                              "Licenses folder that came with it.", juce::dontSendNotification);
        noticesLabel.setJustificationType (juce::Justification::topLeft);

        copyButton.setTooltip ("Copy which Gallium this is and what it's running in, for a bug report");
        // The safe pointer is made out here: MSVC can't take `this` for an
        // init-capture inside a lambda that's itself inside a lambda.
        copyButton.onClick = [this, safeThis = juce::Component::SafePointer<AboutPage> (this)]
        {
            juce::SystemClipboard::copyTextToClipboard (app::versionInfo());
            copyButton.setButtonText ("Copied");
            juce::Timer::callAfterDelay (1500, [safe = safeThis]
            {
                if (safe != nullptr)
                    safe->copyButton.setButtonText (copyText);
            });
        };
        addAndMakeVisible (copyButton);

        link (manualLink, "Manual", app::manual());
        link (changesLink, "What's new", app::changelog());
        link (updateLink, {}, app::latestRelease());
        link (bugLink, "Report a bug", app::newIssue());
        link (koFiLink, "Support Gallium on Ko-fi", juce::URL (app::koFi));
        link (licenceLink, "License", app::licence());

        updatesToggle.setTooltip ("Once a week, Gallium asks GitHub which version is the latest. It sends nothing about you or your music");
        updatesToggle.onClick = [this] { set ([v = updatesToggle.getToggleState()] (auto& s) { s.lookForUpdates = v; }); };
        addAndMakeVisible (updatesToggle);
    }

    void refresh() override
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto newer = updates::newerVersion (current());
        updateLink.setButtonText (newer.isNotEmpty() ? "Gallium " + newer + " is out" : "Check for a newer version");
        updatesToggle.setToggleState (current().lookForUpdates, juce::dontSendNotification);
        runningLabel.setText (app::runningAs() + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + app::system(),
                              juce::dontSendNotification);

        const auto colour = skin::get().colours.accent;
        for (auto* l : links())
            l->setColour (juce::HyperlinkButton::textColourId, colour);
    }

    int layout (bool apply) override
    {
        Rows rows { *this, apply };
        auto place = [&] (juce::Component& c, int height, int width = 0)
        {
            const auto r = rows.row (height);
            if (apply)
                c.setBounds (width > 0 ? r.withWidth (width) : r);
        };

        place (logoView, 64, 64);
        rows.gap (4);
        place (nameLabel, 26);
        rows.y -= rowGap - 2;
        place (runningLabel, 18);
        rows.y -= rowGap - 2;
        place (byLabel, 18);
        rows.gap (4);
        // As far in as the words are: a label keeps clear of its edges, these don't.
        auto placeIn = [&] (juce::Component& c, int height, int width)
        {
            place (c, height, width);
            if (apply)
                c.setTopLeftPosition (c.getX() + 4, c.getY());
        };
        placeIn (copyButton, 26, 160);
        rows.gap (8);
        for (auto* l : links())
            if (l != &licenceLink)
                placeIn (*l, 20, 260);
        rows.gap (4);
        rows.toggle (updatesToggle);
        rows.gap (8);
        placeIn (licenceLink, 20, 260);
        rows.y -= rowGap - 2;
        place (noticesLabel, 34);
        return rows.y;
    }

private:
    static inline const juce::String copyText { "Copy version info" };

    void link (juce::HyperlinkButton& l, const juce::String& text, const juce::URL& url)
    {
        l.setButtonText (text);
        l.setURL (url);
        l.setTooltip (url.toString (false));
        l.setFont (juce::Font (juce::FontOptions (13.5f)), false, juce::Justification::centredLeft);
        addAndMakeVisible (l);
    }

    std::array<juce::HyperlinkButton*, 6> links()
    {
        return { &manualLink, &changesLink, &updateLink, &bugLink, &koFiLink, &licenceLink };
    }

    struct LogoView : juce::Component
    {
        LogoView() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { logo::drawColour (g, getLocalBounds().toFloat()); }
    };

    LogoView logoView;
    juce::Label nameLabel, runningLabel, byLabel, noticesLabel;
    juce::TextButton copyButton { copyText };
    juce::HyperlinkButton manualLink, changesLink, updateLink, bugLink, koFiLink, licenceLink;
    juce::ToggleButton updatesToggle { "Tell me when there's a new version" };
};
} // namespace

//==============================================================================
SettingsPanel::SettingsPanel()
{
    setWantsKeyboardFocus (true);

    titleLabel.setText ("Settings", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    addAndMakeVisible (titleLabel);

    savedLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    savedLabel.getProperties().set ("skinColour", "textDim");
    savedLabel.setText ("Saved for every project", juce::dontSendNotification);
    addAndMakeVisible (savedLabel);

    resetButton.onClick = [this]
    {
        auto* page = pages[(size_t) currentTab].get();
        settings->update ([page] (settings::Settings& s) { page->reset (s, settings::Settings()); });
    };
    addAndMakeVisible (resetButton);

    doneButton.getProperties().set ("skinRole", "primary");
    doneButton.onClick = [this] { hide(); };
    addAndMakeVisible (doneButton);

    pages.push_back (std::make_unique<AppearancePage> (*this, onNewSkin, onInstallSkin));
    pages.push_back (std::make_unique<NavigationPage> (*this));
    pages.push_back (std::make_unique<EditingPage> (*this));
    pages.push_back (std::make_unique<FilesPage> (*this));
    pages.push_back (std::make_unique<AboutPage> (*this));

    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    addChildComponent (confirm); // over everything else
    showTab (juce::jlimit (0, (int) pages.size() - 1, lastTab));

    settings->addChangeListener (this);
    skins->addChangeListener (this);
}

SettingsPanel::~SettingsPanel()
{
    viewport.setViewedComponent (nullptr, false);
    skins->removeChangeListener (this);
    settings->removeChangeListener (this);
}

void SettingsPanel::show()
{
    showTab (juce::jlimit (0, (int) pages.size() - 1, lastTab));
    refresh();
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
}

void SettingsPanel::showAbout()
{
    lastTab = (int) pages.size() - 1; // About is the last tab
    show();
}

void SettingsPanel::hide()
{
    setVisible (false);
}

void SettingsPanel::refresh()
{
    for (auto& page : pages)
        page->refresh();
}

void SettingsPanel::showTab (int index)
{
    currentTab = lastTab = index;
    auto* page = pages[(size_t) index].get();
    page->refresh();
    viewport.setViewedComponent (page, false);
    viewport.setViewPosition (0, 0);

    resetButton.setVisible (page->hasReset());
    resetButton.setButtonText ("Reset " + page->name);
    resetButton.setTooltip (page->resetTooltip());

    layoutPage();
    repaint();
}

void SettingsPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (isVisible())
        refresh();
}

juce::Rectangle<int> SettingsPanel::cardBounds() const
{
    // The same size whichever tab is showing: as tall as the tallest one needs.
    int tallest = 0;
    for (auto& page : pages)
        tallest = juce::jmax (tallest, page->getIdealHeight());
    tallest = juce::jmax (tallest, (int) pages.size() * tabHeight);

    const int width = juce::jmin (680, getWidth() - 48);
    const int wanted = tallest + 48 + 64; // contents + title + footer
    const int height = juce::jmin (wanted, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
}

juce::Rectangle<int> SettingsPanel::tabBounds (int index) const
{
    auto area = cardBounds().reduced (22, 16);
    area.removeFromTop (36);
    return { area.getX(), area.getY() + index * tabHeight, tabListWidth - 16, tabHeight - 2 };
}

int SettingsPanel::tabAt (juce::Point<int> position) const
{
    for (int i = 0; i < (int) pages.size(); ++i)
        if (tabBounds (i).contains (position))
            return i;
    return -1;
}

void SettingsPanel::layoutPage()
{
    auto* page = pages[(size_t) currentTab].get();
    const int width = viewport.getWidth() - viewport.getScrollBarThickness() - 4;
    if (width > 0)
    {
        page->setSize (width, 1); // the width decides the layout; then the height it needs
        page->setSize (width, page->getIdealHeight());
    }
}

void SettingsPanel::resized()
{
    auto area = cardBounds().reduced (22, 16);

    titleLabel.setBounds (area.removeFromTop (32));
    area.removeFromTop (4);

    auto footer = area.removeFromBottom (28);
    doneButton.setBounds (footer.removeFromRight (90));
    footer.removeFromRight (8);
    resetButton.setBounds (footer.removeFromRight (160));
    footer.removeFromRight (12);
    savedLabel.setBounds (footer);
    area.removeFromBottom (16);

    area.removeFromLeft (tabListWidth);
    viewport.setBounds (area);
    layoutPage();
    confirm.setBounds (getLocalBounds());
}

void SettingsPanel::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    g.fillAll (s.colours.overlay);

    const auto card = cardBounds().toFloat();
    const float corner = juce::jmax (s.shape.controlCorner, s.shape.nodeCorner);
    skin::drawShadow (g, card, corner, 28.0f, 1.5f);
    g.setColour (s.colours.dialog);
    g.fillRoundedRectangle (card, corner);
    g.setColour (s.colours.menuBorder);
    g.drawRoundedRectangle (card.reduced (0.5f), corner, 1.0f);

    // The tabs, down the left -- drawn like the patch browser's lists.
    const float rowCorner = juce::jmin (s.shape.controlCorner, 8.0f);
    for (int i = 0; i < (int) pages.size(); ++i)
    {
        const auto r = tabBounds (i);
        if (i == currentTab || i == hoveredTab)
        {
            g.setColour (i == currentTab ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
            g.fillRoundedRectangle (r.toFloat(), rowCorner);
        }

        g.setFont (juce::Font (juce::FontOptions (13.5f, i == currentTab ? juce::Font::bold : juce::Font::plain)));
        g.setColour (i == currentTab ? s.colours.text : s.colours.textSecondary);
        g.drawText (pages[(size_t) i]->name, r.reduced (10, 0), juce::Justification::centredLeft);
    }
}

bool SettingsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && ! confirm.isVisible())
    {
        hide();
        return true;
    }
    return false;
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (const int tab = tabAt (e.getPosition()); tab >= 0)
    {
        if (tab != currentTab)
            showTab (tab);
        return;
    }

    // A click on the dimmed area around the card closes it.
    if (! cardBounds().contains (e.getPosition()))
        hide();
}

void SettingsPanel::mouseMove (const juce::MouseEvent& e)
{
    const int over = tabAt (e.getPosition());
    if (over != hoveredTab)
    {
        hoveredTab = over;
        setMouseCursor (over >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SettingsPanel::mouseExit (const juce::MouseEvent&)
{
    if (hoveredTab >= 0)
    {
        hoveredTab = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

} // namespace gallium::editor
