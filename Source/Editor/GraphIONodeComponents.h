#pragma once

#include "NodeComponent.h"
#include "../Nodes/GraphIONodes.h"

namespace gallium::editor
{

/**
    Graph Input / Graph Output on the canvas: the socket's name (what the
    Subgraph node in the parent graph will call it), its position in the
    socket order, and -- for an input -- the value it outputs when nothing
    feeds it. Every edit here is picked up by GraphEditorPanel's periodic
    edit check, which renames or rebuilds the parent's Subgraph node
    sockets to match (see Project::detectEdits()).
*/
class GraphInputNodeComponent : public NodeComponent
{
public:
    explicit GraphInputNodeComponent (gallium::GraphInputNode& node);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::GraphInputNode& input;
    juce::Label nameCaption, kindCaption, defaultCaption, orderCaption;
    juce::TextEditor nameEditor;
    juce::ComboBox kindBox;
    juce::Slider defaultSlider, orderSlider;
};

class GraphOutputNodeComponent : public NodeComponent
{
public:
    explicit GraphOutputNodeComponent (gallium::GraphOutputNode& node);

protected:
    int getExtraContentHeight() const override;
    void layoutExtraContent (juce::Rectangle<int> area) override;

private:
    gallium::GraphOutputNode& output;
    juce::Label nameCaption, orderCaption;
    juce::TextEditor nameEditor;
    juce::Slider orderSlider;
};

} // namespace gallium::editor
