#include "PluginEditor.h"

GalliumAudioProcessorEditor::GalliumAudioProcessorEditor (GalliumAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graphEditorPanel (p.project, [&p] { p.notifyGraphChanged(); }, p.macroParameterPool)
{
    addAndMakeVisible (graphEditorPanel);

    setResizable (true, true);
    setResizeLimits (640, 460, 2400, 1600);
    setSize (1140, 720); // wider than before: room for the graph explorer on the left

    skins->addChangeListener (this);
    settings->addChangeListener (this);
    graphEditorPanel.skinChanged();
    updateTooltipWindow();

    // So Ctrl+Z reaches keyPressed() after a click anywhere in the window,
    // not only on the canvas (which takes focus itself).
    setWantsKeyboardFocus (true);
    juce::Desktop::getInstance().addGlobalMouseListener (&clickWatcher);
    observeForUndo (false); // picks up anything changed while the window was closed
    startTimerHz (5);

    addChildComponent (unopenedNotice);
    showUnopenedNotice();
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
    juce::Desktop::getInstance().removeGlobalMouseListener (&clickWatcher);
    settings->removeChangeListener (this);
    skins->removeChangeListener (this);
}

void GalliumAudioProcessorEditor::updateTooltipWindow()
{
    if (! settings->get().showTooltips)
        tooltipWindow.reset();
    else if (tooltipWindow == nullptr)
        tooltipWindow = std::make_unique<juce::TooltipWindow> (this, 700);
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
    graphEditorPanel.setBounds (getLocalBounds().reduced (16));
    unopenedNotice.setBounds (getLocalBounds());
}

// -- Undo ---------------------------------------------------------------------------

void GalliumAudioProcessorEditor::ClickWatcher::mouseDown (const juce::MouseEvent& e)
{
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

    observeForUndo (false);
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
}

