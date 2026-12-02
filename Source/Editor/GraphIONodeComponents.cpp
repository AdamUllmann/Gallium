#include "GraphIONodeComponents.h"
#include "NodeGraphCanvas.h"

namespace gallium::editor
{

namespace
{
    void setUpCaption (juce::Label& label, const juce::String& text, juce::Component& parent)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (12.0f));
        label.getProperties().set ("skinColour", "textDim");
        parent.addAndMakeVisible (label);
    }

    void setUpNameEditor (juce::TextEditor& editor, const juce::String& text, juce::Component& parent)
    {
        editor.setText (text, juce::dontSendNotification);
        editor.setFont (juce::Font (13.0f));
        editor.setSelectAllWhenFocused (true);
        parent.addAndMakeVisible (editor);
    }

    void setUpOrderSlider (juce::Slider& slider, int order, juce::Component& parent)
    {
        slider.setSliderStyle (juce::Slider::IncDecButtons);
        slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 20);
        slider.setRange (0.0, 99.0, 1.0);
        slider.setValue ((double) order, juce::dontSendNotification);
        slider.setTooltip ("Where this socket sits on the Subgraph node -- lower numbers first");
        parent.addAndMakeVisible (slider);
    }

    constexpr int controlRowHeight = 22;
    constexpr int captionWidth = 54;
}

GraphInputNodeComponent::GraphInputNodeComponent (gallium::GraphInputNode& nodeToShow)
    : NodeComponent (nodeToShow), input (nodeToShow)
{
    setUpCaption (nameCaption, "Name", *this);
    setUpCaption (defaultCaption, "Default", *this);
    setUpCaption (orderCaption, "Order", *this);

    setUpNameEditor (nameEditor, input.portName, *this);
    nameEditor.setTooltip ("The socket's name on the Subgraph node");
    nameEditor.onTextChange = [this] { input.portName = nameEditor.getText(); };

    defaultSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    defaultSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
    defaultSlider.setRange (-1000.0, 1000.0, 0.001); // a wide range -- type an exact value into the box for anything fine-grained
    defaultSlider.setValue ((double) input.defaultValue.load(), juce::dontSendNotification);
    defaultSlider.setTooltip ("Output when nothing feeds this input, and the starting value of the socket on a newly placed Subgraph node");
    defaultSlider.onValueChange = [this] { input.defaultValue = (float) defaultSlider.getValue(); };
    addAndMakeVisible (defaultSlider);

    setUpOrderSlider (orderSlider, input.order, *this);
    orderSlider.onValueChange = [this] { input.order = (int) orderSlider.getValue(); };

    setUpCaption (kindCaption, "Carries", *this);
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
    return 6 + (input.isMidi() ? 3 : 4) * (controlRowHeight + 4) + 4; // no Default for MIDI
}

void GraphInputNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 4);

    auto row = area.removeFromTop (controlRowHeight);
    nameCaption.setBounds (row.removeFromLeft (captionWidth));
    nameEditor.setBounds (row);
    area.removeFromTop (4);

    row = area.removeFromTop (controlRowHeight);
    kindCaption.setBounds (row.removeFromLeft (captionWidth));
    kindBox.setBounds (row);
    area.removeFromTop (4);

    const bool showDefault = ! input.isMidi();
    defaultCaption.setVisible (showDefault);
    defaultSlider.setVisible (showDefault);
    if (showDefault)
    {
        row = area.removeFromTop (controlRowHeight);
        defaultCaption.setBounds (row.removeFromLeft (captionWidth));
        defaultSlider.setBounds (row);
        area.removeFromTop (4);
    }

    row = area.removeFromTop (controlRowHeight);
    orderCaption.setBounds (row.removeFromLeft (captionWidth));
    orderSlider.setBounds (row.removeFromLeft (96));
}

GraphOutputNodeComponent::GraphOutputNodeComponent (gallium::GraphOutputNode& nodeToShow)
    : NodeComponent (nodeToShow), output (nodeToShow)
{
    setUpCaption (nameCaption, "Name", *this);
    setUpCaption (orderCaption, "Order", *this);

    setUpNameEditor (nameEditor, output.portName, *this);
    nameEditor.setTooltip ("The socket's name on the Subgraph node");
    nameEditor.onTextChange = [this] { output.portName = nameEditor.getText(); };

    setUpOrderSlider (orderSlider, output.order, *this);
    orderSlider.onValueChange = [this] { output.order = (int) orderSlider.getValue(); };

    updateSize();
}

int GraphOutputNodeComponent::getExtraContentHeight() const
{
    return 6 + 2 * (controlRowHeight + 4) + 4;
}

void GraphOutputNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    area.reduce (8, 4);

    auto row = area.removeFromTop (controlRowHeight);
    nameCaption.setBounds (row.removeFromLeft (captionWidth));
    nameEditor.setBounds (row);
    area.removeFromTop (4);

    row = area.removeFromTop (controlRowHeight);
    orderCaption.setBounds (row.removeFromLeft (captionWidth));
    orderSlider.setBounds (row.removeFromLeft (96));
}

} // namespace gallium::editor
