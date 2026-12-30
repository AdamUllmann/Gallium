#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "Graph/RecentEdits.h"
#include "Editor/GraphEditorPanel.h"
#include "Editor/SkinManager.h"
#include "Editor/ConfirmationOverlay.h"
#include "Editor/UpdateNotice.h"

/**
    Editor: just the graph editor panel -- which itself switches between
    the pannable/zoomable node canvas and a plain-text view of the same
    graph, with its own Node/Graph mode toggle up in its own top-right
    corner (see GraphEditorPanel::resized()) -- filling the whole window.
    No separate title bar or global node controls live here; anything
    tunable belongs on the node it affects (see
    Editor/OscillatorNodeComponent for the pattern).
*/
class GalliumAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::ChangeListener,
                                    private juce::Timer
{
public:
    explicit GalliumAudioProcessorEditor (GalliumAudioProcessor&);
    ~GalliumAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Delegates to GraphEditorPanel::refreshFromGraph() -- see its own
        comment. Lets PluginProcessor::setStateInformation() bring an
        already-open editor's UI in sync with a just-restored graph,
        found via AudioProcessor::getActiveEditor() and this method,
        without the processor needing to know anything about
        GraphEditorPanel itself. */
    void refreshFromGraph()
    {
        graphEditorPanel.refreshFromGraph();
        showUnopenedNotice();
        graphEditorPanel.tellAboutMissingSounds();
    }

    /** Ctrl+Z undoes, Ctrl+Shift+Z redoes (Cmd on a Mac) -- see Graph/UndoHistory.h. */
    bool keyPressed (const juce::KeyPress&) override;
    void undo();
    void redo();

private:
    /** The skin changed (picked in Settings, or its file was edited): redraw
        everything with it. Or a setting changed: show or hide tooltips. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void updateTooltipWindow();

    // The interface size (Settings > Appearance): everything is drawn in
    // `scaled`, at that scale, and the window is that much bigger. Only
    // the window's own size is in real pixels.
    void applyInterfaceScale();
    static constexpr int minWidth = 640, minHeight = 460, maxWidth = 2400, maxHeight = 1600; // at 100%
    juce::Point<int> windowSizeFor (juce::Point<double> unscaledSize) const;

    // Undo recording: a few times a second after an edit, and once a second
    // otherwise (see RecentEdits), hand the project's current state to the
    // processor's UndoHistory -- except mid-gesture, so a whole drag is one
    // step.
    void timerCallback() override;
    void observeForUndo (bool settleNow);
    void stepHistory (bool forward);
    void updateUndoButtons(); // the toolbar's Undo/Redo: enabled, and what they'd do
    juce::String undoButtonsKey;
    static constexpr int undoLooksPerSecond = 5;
    int quietTicks = 0;

    // Backups (Settings > Editing > "Back up your work"; Editor/Backups.h):
    // every few minutes, and as the window closes, the project is written
    // to the Autosave folder if it changed since the last backup.
    void backUpIfDue (bool closing);
    juce::String lastBackedUp;
    juce::uint32 lastBackupCheck = 0;

    // Clicks anywhere in this window, watched through the desktop's global
    // mouse listener: they tell a macro knob turn (recorded) from host
    // automation (not) -- see UndoHistory::observe(). Presses, drags and
    // wheels anywhere, menus included, count as RecentEdits.
    struct ClickWatcher : juce::MouseListener
    {
        explicit ClickWatcher (GalliumAudioProcessorEditor& e) : editor (e) {}
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override      { gallium::RecentEdits::note(); }
        void mouseUp (const juce::MouseEvent&) override        { gallium::RecentEdits::note(); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        GalliumAudioProcessorEditor& editor;
    };
    ClickWatcher clickWatcher { *this };
    bool clickedSinceLastLook = false;

    GalliumAudioProcessor& processor;

    // Before graphEditorPanel: the skin and its look and feel must exist
    // before any component is created, and outlive them all.
    juce::SharedResourcePointer<gallium::skin::SkinManager> skins;
    juce::SharedResourcePointer<gallium::settings::SettingsManager> settings;

    // Holds everything else, drawn at the interface size. Menus are attached
    // to it to be drawn at that size too (see Editor/MenuPlacement.h).
    juce::Component scaled;
    double interfaceScale = 1.0;

    gallium::editor::GraphEditorPanel graphEditorPanel;
    gallium::editor::UpdateNotice updateNotice; // above it

    // Shows the tooltips set throughout the editor; only exists while the
    // "Show tooltips" setting is on.
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    // Says so when the host's project held a patch this Gallium couldn't
    // open (see GalliumAudioProcessor::getUnopenedStateReason()). Last, so
    // it covers everything else.
    gallium::editor::ConfirmationOverlay unopenedNotice;
    void showUnopenedNotice();
    void addPacksOpenedWithApp();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalliumAudioProcessorEditor)
};
