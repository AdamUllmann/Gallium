#include "PluginEditor.h"

GalliumAudioProcessorEditor::GalliumAudioProcessorEditor (GalliumAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graphEditorPanel (p.graph, [&p] { p.notifyGraphChanged(); }, p.macroParameterPool)
{
    addAndMakeVisible (graphEditorPanel);

    setResizable (true, true);
    setResizeLimits (560, 460, 2000, 1400);
    setSize (900, 680);
}

void GalliumAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1b1b1f));
}

void GalliumAudioProcessorEditor::resized()
{
    graphEditorPanel.setBounds (getLocalBounds().reduced (16));
}
