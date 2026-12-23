#pragma once

#include <JuceHeader.h>
#include <functional>

namespace gallium::editor
{

/** A small grip of dots in a node's bottom-right corner; dragging it resizes the node (NodeComponent::setEditorSize()). */
class NodeResizeGrip : public juce::Component
{
public:
    std::function<void (int newWidth, int newHeight)> onResize;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

private:
    juce::Point<int> dragStart;
    int startWidth = 0;
    int startHeight = 0;
};

} // namespace gallium::editor
