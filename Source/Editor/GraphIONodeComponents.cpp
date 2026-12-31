#include "GraphIONodeComponents.h"
#include "NodeGraphCanvas.h"

namespace gallium::editor
{

namespace
{
    void setUpNameEditor (juce::TextEditor& editor, const juce::String& text, juce::Component& parent)
    {
        editor.setText (text, juce::dontSendNotification);
        editor.setFont (juce::Font (juce::FontOptions (13.0f)));
        editor.setSelectAllWhenFocused (true);
        editor.setTooltip ("The socket's name on the Subgraph node");
        parent.addAndMakeVisible (editor);
    }

    constexpr const char* orderTooltip = "Where this socket sits on the Subgraph node: lower numbers first. Click to type, or drag up and down";
    constexpr int lineHeight = 24, controlWidth = 98;
}

GraphInputNodeComponent::GraphInputNodeComponent (gallium::GraphInputNode& nodeToShow)
    : NodeComponent (nodeToShow), input (nodeToShow)
{
    setUpNameEditor (nameEditor, input.portName, *this);
    nameEditor.onTextChange = [this] { input.portName = nameEditor.getText(); };

    defaultBox.setTooltip ("Output when nothing feeds this input, and the starting value of the socket on a newly placed Subgraph node. Click to type, or drag up and down");
    addAndMakeVisible (defaultBox);
    orderBox.setTooltip (orderTooltip);
    addAndMakeVisible (orderBox);

    kindBox.addItem ("A signal", 1);
    kindBox.addItem ("MIDI", 2);
    kindBox.setSelectedId (input.isMidi() ? 2 : 1, juce::dontSendNotification);
    kindBox.setTooltip ("MIDI gives the Subgraph node a MIDI socket, and passes the notes on to the MIDI sockets in here");
    kindBox.onChange = [this]
    {
        const bool midi = kindBox.getSelectedId() == 2;
        if (midi == input.isMidi())
            return;
        input.setMidi (midi);

        // Unplug whatever this output fed that can't take the new kind.
        if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
        {
            auto& graph = canvas->getGraph();
            for (auto& n : graph.getNodes())
                for (int i = 0; i < (int) n->inputs.size(); ++i)
                {
                    auto& in = *n->inputs[(size_t) i];
                    if (in.mode.load() == gallium::InputSourceMode::connection && in.sourceNode.load() == &input
                        && ! gallium::NodeGraph::canConnect (input.output, in))
                        graph.disconnect (n->id, i);
                }
            canvas->graphChangedByNode();
        }
        updateSize();
    };
    addAndMakeVisible (kindBox);

    updateSize();
}

int GraphInputNodeComponent::getExtraContentHeight() const
{
    return (input.isMidi() ? 3 : 4) * lineHeight + 6; // no Default for MIDI
}

void GraphInputNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    defaultBox.setVisible (! input.isMidi());
    nameLine (area.removeFromTop (lineHeight), "Name", nameEditor, controlWidth);
    nameLine (area.removeFromTop (lineHeight), "Carries", kindBox, controlWidth);
    if (! input.isMidi())
        nameLine (area.removeFromTop (lineHeight), "Default", defaultBox, controlWidth);
    nameLine (area.removeFromTop (lineHeight), "Order", orderBox, controlWidth);
}

GraphOutputNodeComponent::GraphOutputNodeComponent (gallium::GraphOutputNode& nodeToShow)
    : NodeComponent (nodeToShow), output (nodeToShow)
{
    setUpNameEditor (nameEditor, output.portName, *this);
    nameEditor.onTextChange = [this] { output.portName = nameEditor.getText(); };
    orderBox.setTooltip (orderTooltip);
    addAndMakeVisible (orderBox);

    updateSize();
}

int GraphOutputNodeComponent::getExtraContentHeight() const
{
    return 2 * lineHeight + 6;
}

void GraphOutputNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    nameLine (area.removeFromTop (lineHeight), "Name", nameEditor, controlWidth);
    nameLine (area.removeFromTop (lineHeight), "Order", orderBox, controlWidth);
}

} // namespace gallium::editor
