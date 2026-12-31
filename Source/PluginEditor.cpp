#include "PluginEditor.h"
#include "Editor/Backups.h"
#include "Graph/PackLibrary.h"

#include <utility>

GalliumAudioProcessorEditor::GalliumAudioProcessorEditor (GalliumAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graphEditorPanel (p.project, [&p] { p.notifyGraphChanged(); }, p.macroParameterPool)
{
    scaled.getProperties().set ("interfaceScaleRoot", true);
    addAndMakeVisible (scaled);
    scaled.addAndMakeVisible (graphEditorPanel);
    scaled.addChildComponent (updateNotice);
    updateNotice.showIfNewer();
    updateNotice.onHidden = [this] { resized(); };
    processor.lookForUpdates();

    setResizable (true, true);
    interfaceScale = settings->get().interfaceScale;
    setResizeLimits (juce::roundToInt (minWidth * interfaceScale), juce::roundToInt (minHeight * interfaceScale),
                     juce::roundToInt (maxWidth * interfaceScale), juce::roundToInt (maxHeight * interfaceScale));
    const auto size = windowSizeFor ({ 1140.0, 720.0 }); // room for the graph explorer on the left
    setSize (size.x, size.y);

    skins->addChangeListener (this);
    settings->addChangeListener (this);
    graphEditorPanel.skinChanged();
    updateTooltipWindow();

    // So Ctrl+Z reaches keyPressed() after a click anywhere in the window,
    // not only on the canvas (which takes focus itself).
    setWantsKeyboardFocus (true);
    juce::Desktop::getInstance().addGlobalMouseListener (&clickWatcher);
    observeForUndo (false); // picks up anything changed while the window was closed
    lastBackedUp = processor.project.toUndoSnapshotText(); // back up changes made from here on
    lastBackupCheck = juce::Time::getMillisecondCounter();
    {
       #if defined (JucePlugin_IsSynth) && JucePlugin_IsSynth
        constexpr int firstView = (int) gallium::editor::ModeToggle::View::graph;
       #else
        constexpr int firstView = (int) gallium::editor::ModeToggle::View::board; // Gallium FX: the effects, front and centre
       #endif
        const int view = processor.editorView >= 0 ? processor.editorView : firstView;
        graphEditorPanel.showView ((gallium::editor::ModeToggle::View) juce::jlimit (0, 1, view)); // never straight into Text: what was typed there went with the window
        graphEditorPanel.onViewChanged = [this] (gallium::editor::ModeToggle::View v) { processor.editorView = (int) v; };
    }
    graphEditorPanel.getLastKey = [this] { return processor.getLastNotePlayed(); };
    graphEditorPanel.getTrouble = [this, seen = processor.getRunaways(), lastOne = juce::uint32 (0)]() mutable -> juce::String
    {
        if (const auto why = processor.getWhySilent(); why.isNotEmpty())
            return why;
        const auto now = juce::Time::getMillisecondCounter();
        if (const int times = processor.getRunaways(); times != seen)
        {
            seen = times;
            lastOne = now;
        }
        return lastOne != 0 && now - lastOne < 6000 ? "That got far too loud, so it was silenced. Turn down what's feeding back." : "";
    };
    graphEditorPanel.makeRecordings = [this] { processor.getRecordings().makeNow(); };
    gallium::HeardLately::setLength (settings->get().keepSeconds);
    processor.getHeard().startListening();
    graphEditorPanel.getKeepPanel().connect (processor.getHeard(), processor.getTakePlayer());
    graphEditorPanel.onUndo = [this] { undo(); };
    graphEditorPanel.onRedo = [this] { redo(); };
    graphEditorPanel.getOutputMeter().source = [this]
    {
        return gallium::editor::OutputMeter::Reading { processor.takeOutputPeak (0), processor.takeOutputPeak (1), processor.getCpuLoad() };
    };

    startTimerHz (undoLooksPerSecond);

    scaled.addChildComponent (unopenedNotice);
    showUnopenedNotice();
    graphEditorPanel.tellAboutMissingSounds();
    addPacksOpenedWithApp();
}

void GalliumAudioProcessorEditor::addPacksOpenedWithApp()
{
    // The app was started with a pack: "Open with > Gallium", or a
    // double-click once that's how these files open. Only the first time:
    // the app's own menu can make another editor.
    static bool done = false;
    if (processor.wrapperType != juce::AudioProcessor::wrapperType_Standalone || std::exchange (done, true))
        return;

    juce::Array<juce::File> files;
    for (const auto& argument : juce::JUCEApplicationBase::getCommandLineParameterArray())
        if (const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (argument); file.exists() && gallium::packs::mightHoldPacks (file))
            files.add (file);

    if (! files.isEmpty())
        juce::MessageManager::callAsync ([panel = juce::Component::SafePointer<gallium::editor::GraphEditorPanel> (&graphEditorPanel), files]
        {
            if (panel != nullptr)
                panel->addPacks (files);
        });
}

void GalliumAudioProcessorEditor::showUnopenedNotice()
{
    const auto reason = processor.getUnopenedStateReason();
    if (reason.isEmpty())
        return;

    unopenedNotice.showMessage (
        "This project's Gallium patch can't be opened here",
        reason + "\n\nIt's kept unchanged in your project, and saving the project keeps it, so nothing is lost. "
                 "Until you open the project in a Gallium that can read it, this instance stays silent. "
                 "Starting or loading a patch of your own here replaces it.",
        "OK", [] {});
}

GalliumAudioProcessorEditor::~GalliumAudioProcessorEditor()
{
    stopTimer();
    processor.releaseKeysPressedByHand();
    backUpIfDue (true); // what's changed since the last backup, as the window closes
    juce::Desktop::getInstance().removeGlobalMouseListener (&clickWatcher);
    settings->removeChangeListener (this);
    skins->removeChangeListener (this);
}

void GalliumAudioProcessorEditor::updateTooltipWindow()
{
    if (! settings->get().showTooltips)
        tooltipWindow.reset();
    else if (tooltipWindow == nullptr)
        tooltipWindow = std::make_unique<juce::TooltipWindow> (&scaled, 700); // at the interface size
}

namespace
{
    /** Labels and text editors keep the Font they were given, and a Font
        remembers the typeface it first resolved to -- so after the skin's
        font changes, give each one a fresh copy of its font. Fonts that
        name a specific family (the text view's) are left alone. */
    void refreshFonts (juce::Component& component)
    {
        auto fresh = [] (const juce::Font& f) -> std::optional<juce::Font>
        {
            if (f.getTypefaceName() != juce::Font::getDefaultSansSerifFontName())
                return std::nullopt;

            return juce::Font (juce::FontOptions (f.getHeight(), f.getStyleFlags()))
                       .withHorizontalScale (f.getHorizontalScale())
                       .withExtraKerningFactor (f.getExtraKerningFactor());
        };

        if (auto* label = dynamic_cast<juce::Label*> (&component))
        {
            if (const auto f = fresh (label->getFont()))
            {
                // Label ignores a font equal to its current one, cached typeface and all.
                label->setFont (f->withHeight (f->getHeight() + 1.0f));
                label->setFont (*f);
            }
        }
        else if (auto* editor = dynamic_cast<juce::TextEditor*> (&component))
        {
            // Also re-applies the text colour, which the skin may have changed.
            editor->applyFontToAllText (fresh (editor->getFont()).value_or (editor->getFont()));
        }

        for (auto* child : component.getChildren())
            refreshFonts (*child);
    }
}

void GalliumAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &settings.get())
    {
        updateTooltipWindow();
        applyInterfaceScale();
        updateNotice.hideIfOld();
        gallium::HeardLately::setLength (settings->get().keepSeconds);
        repaint(); // settings that change how things are drawn (the logo behind the canvas)
        return;
    }

    juce::Typeface::clearTypefaceCache();
    refreshFonts (*this);
    graphEditorPanel.skinChanged();
    sendLookAndFeelChange();
    repaint();
}

void GalliumAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (gallium::skin::get().colours.window);
}

void GalliumAudioProcessorEditor::resized()
{
    scaled.setTransform (juce::AffineTransform::scale ((float) interfaceScale));
    scaled.setBounds (0, 0, (int) std::ceil (getWidth() / interfaceScale), (int) std::ceil (getHeight() / interfaceScale));
    auto area = scaled.getLocalBounds();
    if (updateNotice.isVisible())
        updateNotice.setBounds (area.removeFromTop (gallium::editor::UpdateNotice::height));
    graphEditorPanel.setBounds (area); // it keeps its own margin, which its dialogs dim too
    unopenedNotice.setBounds (scaled.getLocalBounds());
}

// -- Interface size -----------------------------------------------------------

juce::Point<int> GalliumAudioProcessorEditor::windowSizeFor (juce::Point<double> unscaledSize) const
{
    // As big as asked, but within the screen the window is on (or the main
    // one, before it's shown): a big size on a small screen fits instead.
    auto width = unscaledSize.x * interfaceScale, height = unscaledSize.y * interfaceScale;

    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = isShowing() ? displays.getDisplayForRect (getScreenBounds()) : displays.getPrimaryDisplay();
    if (display != nullptr)
    {
        const auto area = display->userArea.toDouble() * 0.95;
        width = juce::jmin (width, area.getWidth());
        height = juce::jmin (height, area.getHeight());
    }

    return { juce::jmax (juce::roundToInt (minWidth * interfaceScale), juce::roundToInt (width)),
             juce::jmax (juce::roundToInt (minHeight * interfaceScale), juce::roundToInt (height)) };
}

void GalliumAudioProcessorEditor::applyInterfaceScale()
{
    const auto wanted = settings->get().interfaceScale;
    if (wanted == interfaceScale)
        return;

    // The same layout, bigger or smaller: the window scales with it.
    const juce::Point<double> unscaled (getWidth() / interfaceScale, getHeight() / interfaceScale);
    interfaceScale = wanted;
    setResizeLimits (juce::roundToInt (minWidth * interfaceScale), juce::roundToInt (minHeight * interfaceScale),
                     juce::roundToInt (maxWidth * interfaceScale), juce::roundToInt (maxHeight * interfaceScale));
    const auto size = windowSizeFor (unscaled);
    setSize (size.x, size.y);
    resized(); // even if the host kept the window's size
}

// -- Undo ---------------------------------------------------------------------------

void GalliumAudioProcessorEditor::ClickWatcher::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails&)
{
    // Over a slider it turns it; anywhere else it zooms, pans or scrolls.
    if (dynamic_cast<juce::Slider*> (e.originalComponent) != nullptr)
        gallium::RecentEdits::note();
}

void GalliumAudioProcessorEditor::ClickWatcher::mouseDown (const juce::MouseEvent& e)
{
    gallium::RecentEdits::note();

    // Only this window's clicks -- other Gallium instances share the desktop.
    if (e.eventComponent == &editor || editor.isParentOf (e.eventComponent))
        editor.clickedSinceLastLook = true;
}

void GalliumAudioProcessorEditor::observeForUndo (bool settleNow)
{
    processor.undoHistory.observe (processor.project.toUndoSnapshotText(), clickedSinceLastLook, settleNow);
    clickedSinceLastLook = false;
}

void GalliumAudioProcessorEditor::timerCallback()
{
    // Mid-drag: wait, so the whole gesture is one step.
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        return;

    if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        gallium::RecentEdits::note(); // typing a value: it changes as the box closes

    if (! gallium::RecentEdits::any() && ++quietTicks < undoLooksPerSecond)
        return;
    quietTicks = 0;

    observeForUndo (false);
    backUpIfDue (false);
    updateUndoButtons();
}

void GalliumAudioProcessorEditor::updateUndoButtons()
{
    // Describing a step parses two snapshots, so only when the history moved.
    const auto& history = processor.undoHistory;
    const auto key = juce::String (history.getCurrent().hashCode64()) + "/" + juce::String ((int) history.canUndo()) + juce::String ((int) history.canRedo());
    if (key == undoButtonsKey)
        return;

    undoButtonsKey = key;
    graphEditorPanel.setUndoState (history.describeUndo(), history.canUndo(), history.describeRedo(), history.canRedo());
}

// -- Backups --------------------------------------------------------------------

void GalliumAudioProcessorEditor::backUpIfDue (bool closing)
{
    const int minutes = settings->get().backupMinutes;
    if (minutes <= 0)
        return;

    const auto now = juce::Time::getMillisecondCounter();
    if (! closing && now - lastBackupCheck < (juce::uint32) minutes * 60000u)
        return;
    lastBackupCheck = now;

    // A project's patch this Gallium couldn't open isn't the user's work here.
    if (processor.getUnopenedStateReason().isNotEmpty())
        return;

    const auto snapshot = processor.project.toUndoSnapshotText();
    if (snapshot == lastBackedUp)
        return; // nothing changed since the last backup (or since the window opened)

    if (gallium::editor::backups::write (processor.project.getRootName(), gallium::Project::withSounds (snapshot)) != juce::File())
        lastBackedUp = snapshot;
}

bool GalliumAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    // Linux reports Ctrl+Z as 'z' and Ctrl+Shift+Z as 'Z'.
    const int code = key.getKeyCode();
    if (key.getModifiers().isCommandDown() && ! key.getModifiers().isAltDown() && (code == 'Z' || code == 'z'))
    {
        if (key.getModifiers().isShiftDown())
            redo();
        else
            undo();
        return true;
    }

    return false;
}

void GalliumAudioProcessorEditor::undo() { stepHistory (false); }
void GalliumAudioProcessorEditor::redo() { stepHistory (true); }

void GalliumAudioProcessorEditor::stepHistory (bool forward)
{
    // A confirmation, Settings or the text view is in front: leave it be.
    if (graphEditorPanel.isShowingOverlayOrText() || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        return;

    // The edit just made, not yet settled, is the one to undo.
    observeForUndo (true);

    auto& history = processor.undoHistory;
    if (forward ? ! history.canRedo() : ! history.canUndo())
    {
        graphEditorPanel.refreshAfterUndo (forward ? "Nothing to redo" : "Nothing to undo");
        return;
    }

    const auto what = forward ? history.describeRedo() : history.describeUndo();
    const auto from = history.getCurrent();
    const auto target = forward ? history.redo() : history.undo();

    processor.restoreUndoSnapshot (from, target);
    history.restored (processor.project.toUndoSnapshotText());
    graphEditorPanel.refreshAfterUndo ((forward ? "Redo: " : "Undo: ") + what);
    updateUndoButtons();
}

