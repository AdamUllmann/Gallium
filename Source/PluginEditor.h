#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "Editor/GraphEditorPanel.h"
#include "Editor/SkinManager.h"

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
                                    private juce::ChangeListener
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
    void refreshFromGraph() { graphEditorPanel.refreshFromGraph(); }

private:
    /** The skin changed (picked in Settings, or its file was edited): redraw
        everything with it. Or a setting changed: show or hide tooltips. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void updateTooltipWindow();

    GalliumAudioProcessor& processor;

    // Before graphEditorPanel: the skin and its look and feel must exist
    // before any component is created, and outlive them all.
    juce::SharedResourcePointer<gallium::skin::SkinManager> skins;
    juce::SharedResourcePointer<gallium::settings::SettingsManager> settings;

    gallium::editor::GraphEditorPanel graphEditorPanel;

    // Shows the tooltips set throughout the editor; only exists while the
    // "Show tooltips" setting is on.
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalliumAudioProcessorEditor)
};
