#pragma once

#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "Editor/GraphEditorPanel.h"

/**
    Editor: just the graph editor panel -- which itself switches between
    the pannable/zoomable node canvas and a plain-text view of the same
    graph, with its own Node/Graph mode toggle up in its own top-right
    corner (see GraphEditorPanel::resized()) -- filling the whole window.
    No separate title bar or global node controls live here; anything
    tunable belongs on the node it affects (see
    Editor/OscillatorNodeComponent for the pattern).
*/
class GalliumAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit GalliumAudioProcessorEditor (GalliumAudioProcessor&);
    ~GalliumAudioProcessorEditor() override = default;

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
    GalliumAudioProcessor& processor;

    gallium::editor::GraphEditorPanel graphEditorPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalliumAudioProcessorEditor)
};
