#include "NodeTypes.h"

#include <optional>

#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/AudioInputNode.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/ConstantNode.h"
#include "../Nodes/CommentNode.h"
#include "../Nodes/DelayNode.h"
#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/FeedbackNode.h"
#include "../Nodes/FilterNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/RangeNode.h"
#include "../Nodes/SamplerNode.h"
#include "../Nodes/ShaperNode.h"
#include "../Nodes/SubgraphNode.h"
#include "../Nodes/VisualizerNode.h"

namespace gallium
{

NodeType identifyNodeType (const Node& node)
{
    if (dynamic_cast<const OscillatorNode*> (&node) != nullptr)  return NodeType::oscillator;
    if (dynamic_cast<const ConstantNode*> (&node) != nullptr)    return NodeType::constant;
    if (dynamic_cast<const CommentNode*> (&node) != nullptr)     return NodeType::comment;
    if (dynamic_cast<const AudioOutputNode*> (&node) != nullptr) return NodeType::audioOutput;
    if (dynamic_cast<const AudioInputNode*> (&node) != nullptr)  return NodeType::audioInput;
    if (dynamic_cast<const MathNode*> (&node) != nullptr)        return NodeType::math;
    if (dynamic_cast<const FilterNode*> (&node) != nullptr)      return NodeType::filter;
    if (dynamic_cast<const ShaperNode*> (&node) != nullptr)      return NodeType::shaper;
    if (dynamic_cast<const RangeNode*> (&node) != nullptr)       return NodeType::range;
    if (dynamic_cast<const DelayNode*> (&node) != nullptr)       return NodeType::delay;
    if (dynamic_cast<const FeedbackNode*> (&node) != nullptr)    return NodeType::feedback;
    if (dynamic_cast<const SamplerNode*> (&node) != nullptr)     return NodeType::sampler;
    if (dynamic_cast<const VisualizerNode*> (&node) != nullptr)  return NodeType::visualizer;
    if (dynamic_cast<const RandomNode*> (&node) != nullptr)      return NodeType::random;
    if (dynamic_cast<const EnvelopeNode*> (&node) != nullptr)    return NodeType::envelope;
    if (dynamic_cast<const MidiInNode*> (&node) != nullptr)      return NodeType::midiIn;
    if (dynamic_cast<const ArpeggiatorNode*> (&node) != nullptr) return NodeType::arpeggiator;
    if (dynamic_cast<const AudioToMidiNode*> (&node) != nullptr) return NodeType::audioToMidi;
    if (dynamic_cast<const GraphInputNode*> (&node) != nullptr)  return NodeType::graphInput;
    if (dynamic_cast<const GraphOutputNode*> (&node) != nullptr) return NodeType::graphOutput;
    if (dynamic_cast<const SubgraphNode*> (&node) != nullptr)    return NodeType::subgraph;

    jassertfalse; // every concrete Node subtype should be handled above
    return NodeType::oscillator;
}

juce::String nodeTypeToString (NodeType type)
{
    switch (type)
    {
        case NodeType::oscillator:  return "Oscillator";
        case NodeType::constant:    return "Constant";
        case NodeType::audioOutput: return "Audio Out";
        case NodeType::audioInput:  return "Audio In";
        case NodeType::math:        return "Math";
        case NodeType::filter:      return "Filter";
        case NodeType::shaper:      return "Shaper";
        case NodeType::range:       return "Range";
        case NodeType::delay:       return "Delay";
        case NodeType::feedback:    return "Feedback";
        case NodeType::sampler:     return "Sampler";
        case NodeType::visualizer:  return "Visualizer";
        case NodeType::comment:     return "Comment";
        case NodeType::random:      return "Random";
        case NodeType::envelope:    return "Envelope";
        case NodeType::midiIn:      return "MIDI In";
        case NodeType::arpeggiator: return "Arpeggiator";
        case NodeType::audioToMidi: return "Audio to MIDI";
        case NodeType::graphInput:  return "Graph Input";
        case NodeType::graphOutput: return "Graph Output";
        case NodeType::subgraph:    return "Subgraph";
    }

    jassertfalse; // unhandled NodeType
    return "Unknown";
}

juce::String nodeTypeToIdentifier (NodeType type)
{
    switch (type)
    {
        case NodeType::oscillator:  return "Oscillator";
        case NodeType::constant:    return "Constant";
        case NodeType::audioOutput: return "AudioOutput";
        case NodeType::audioInput:  return "AudioInput";
        case NodeType::math:        return "Math";
        case NodeType::filter:      return "Filter";
        case NodeType::shaper:      return "Shaper";
        case NodeType::range:       return "Range";
        case NodeType::delay:       return "Delay";
        case NodeType::feedback:    return "Feedback";
        case NodeType::sampler:     return "Sampler";
        case NodeType::visualizer:  return "Visualizer";
        case NodeType::comment:     return "Comment";
        case NodeType::random:      return "Random";
        case NodeType::envelope:    return "Envelope";
        case NodeType::midiIn:      return "MidiIn";
        case NodeType::arpeggiator: return "Arpeggiator";
        case NodeType::audioToMidi: return "AudioToMidi";
        case NodeType::graphInput:  return "GraphInput";
        case NodeType::graphOutput: return "GraphOutput";
        case NodeType::subgraph:    return "Subgraph";
    }

    jassertfalse; // unhandled NodeType
    return "Unknown";
}

std::optional<NodeType> nodeTypeFromIdentifier (const juce::String& identifier)
{
    const auto id = identifier.trim();

    if (id.equalsIgnoreCase ("Oscillator"))                                       return NodeType::oscillator;
    if (id.equalsIgnoreCase ("Constant"))                                         return NodeType::constant;
    if (id.equalsIgnoreCase ("AudioOutput") || id.equalsIgnoreCase ("Audio Out"))  return NodeType::audioOutput;
    if (id.equalsIgnoreCase ("AudioInput") || id.equalsIgnoreCase ("Audio Input") || id.equalsIgnoreCase ("Audio In")) return NodeType::audioInput;
    if (id.equalsIgnoreCase ("Math"))                                             return NodeType::math;
    if (id.equalsIgnoreCase ("Filter"))                                           return NodeType::filter;
    if (id.equalsIgnoreCase ("Shaper"))                                           return NodeType::shaper;
    if (id.equalsIgnoreCase ("Range"))                                            return NodeType::range;
    if (id.equalsIgnoreCase ("Delay"))                                            return NodeType::delay;
    if (id.equalsIgnoreCase ("Feedback"))                                         return NodeType::feedback;
    if (id.equalsIgnoreCase ("Sampler"))                                          return NodeType::sampler;
    if (id.equalsIgnoreCase ("Comment"))                                          return NodeType::comment;
    if (id.equalsIgnoreCase ("Visualizer"))                                       return NodeType::visualizer;
    if (id.equalsIgnoreCase ("Random"))                                           return NodeType::random;
    if (id.equalsIgnoreCase ("Envelope") || id.equalsIgnoreCase ("ADSR"))         return NodeType::envelope;
    if (id.equalsIgnoreCase ("MidiIn") || id.equalsIgnoreCase ("MIDI In"))         return NodeType::midiIn;
    if (id.equalsIgnoreCase ("Arpeggiator") || id.equalsIgnoreCase ("Arp"))       return NodeType::arpeggiator;
    if (id.equalsIgnoreCase ("AudioToMidi") || id.equalsIgnoreCase ("Audio to MIDI")) return NodeType::audioToMidi;
    if (id.equalsIgnoreCase ("GraphInput") || id.equalsIgnoreCase ("Graph Input"))   return NodeType::graphInput;
    if (id.equalsIgnoreCase ("GraphOutput") || id.equalsIgnoreCase ("Graph Output")) return NodeType::graphOutput;
    if (id.equalsIgnoreCase ("Subgraph"))                                         return NodeType::subgraph;

    return std::nullopt;
}

std::shared_ptr<Node> createNode (NodeType type, const juce::String& id)
{
    switch (type)
    {
        case NodeType::oscillator:  return std::make_shared<OscillatorNode> (id);
        case NodeType::constant:    return std::make_shared<ConstantNode> (id);
        case NodeType::audioOutput: return std::make_shared<AudioOutputNode> (id);
        case NodeType::audioInput:  return std::make_shared<AudioInputNode> (id);
        case NodeType::math:        return std::make_shared<MathNode> (id);
        case NodeType::filter:      return std::make_shared<FilterNode> (id);
        case NodeType::shaper:      return std::make_shared<ShaperNode> (id);
        case NodeType::range:       return std::make_shared<RangeNode> (id);
        case NodeType::delay:       return std::make_shared<DelayNode> (id);
        case NodeType::feedback:    return std::make_shared<FeedbackNode> (id);
        case NodeType::sampler:     return std::make_shared<SamplerNode> (id);
        case NodeType::visualizer:  return std::make_shared<VisualizerNode> (id);
        case NodeType::comment:     return std::make_shared<CommentNode> (id);
        case NodeType::random:      return std::make_shared<RandomNode> (id);
        case NodeType::envelope:    return std::make_shared<EnvelopeNode> (id);
        case NodeType::midiIn:      return std::make_shared<MidiInNode> (id);
        case NodeType::arpeggiator: return std::make_shared<ArpeggiatorNode> (id);
        case NodeType::audioToMidi: return std::make_shared<AudioToMidiNode> (id);
        case NodeType::graphInput:  return std::make_shared<GraphInputNode> (id);
        case NodeType::graphOutput: return std::make_shared<GraphOutputNode> (id);
        case NodeType::subgraph:    return nullptr; // needs a graph definition -- see this function's own comment
    }

    jassertfalse; // unhandled NodeType
    return nullptr;
}

} // namespace gallium
