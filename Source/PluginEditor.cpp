#include "PluginEditor.h"

GalliumAudioProcessorEditor::GalliumAudioProcessorEditor (GalliumAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graphEditorPanel (p.project, [&p] { p.notifyGraphChanged(); }, p.macroParameterPool)
{
    addAndMakeVisible (graphEditorPanel);

    setResizable (true, true);
    setResizeLimits (640, 460, 2400, 1600);
    setSize (1140, 720); // wider than before: room for the graph explorer on the left
}

void GalliumAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1b1b1f));
}

void GalliumAudioProcessorEditor::resized()
{
    graphEditorPanel.setBounds (getLocalBounds().reduced (16));
}
