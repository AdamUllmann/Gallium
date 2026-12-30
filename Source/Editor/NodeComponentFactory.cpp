#include "NodeComponentFactory.h"
#include "ArpeggiatorNodeComponent.h"
#include "AudioToMidiNodeComponent.h"
#include "OscillatorNodeComponent.h"
#include "DelayNodeComponent.h"
#include "RandomNodeComponent.h"
#include "FeedbackNodeComponent.h"
#include "MathNodeComponent.h"
#include "ConstantNodeComponent.h"
#include "CommentNodeComponent.h"
#include "FilterNodeComponent.h"
#include "ShaperNodeComponent.h"
#include "RangeNodeComponent.h"
#include "VisualizerNodeComponent.h"
#include "SamplerNodeComponent.h"
#include "SubgraphNodeComponent.h"
#include "GraphIONodeComponents.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/DelayNode.h"
#include "../Nodes/RandomNode.h"
#include "../Nodes/FeedbackNode.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/ConstantNode.h"
#include "../Nodes/FilterNode.h"
#include "../Nodes/RangeNode.h"
#include "../Nodes/EnvelopeNode.h"
#include "EnvelopeNodeComponent.h"
#include "MidiInNodeComponent.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/VisualizerNode.h"
#include "../Nodes/SamplerNode.h"

namespace gallium::editor
{

std::unique_ptr<NodeComponent> createNodeComponent (gallium::Node& node, MacroLinkController& linkController, const NodeComponentContext& context)
{
    if (auto* sub = dynamic_cast<gallium::SubgraphNode*> (&node))
        return std::make_unique<SubgraphNodeComponent> (*sub, linkController, context);

    if (auto* gin = dynamic_cast<gallium::GraphInputNode*> (&node))
        return std::make_unique<GraphInputNodeComponent> (*gin);

    if (auto* gout = dynamic_cast<gallium::GraphOutputNode*> (&node))
        return std::make_unique<GraphOutputNodeComponent> (*gout);

    if (auto* osc = dynamic_cast<gallium::OscillatorNode*> (&node))
        return std::make_unique<OscillatorNodeComponent> (*osc, linkController, context);

    if (auto* delay = dynamic_cast<gallium::DelayNode*> (&node))
        return std::make_unique<DelayNodeComponent> (*delay, linkController);

    if (auto* rnd = dynamic_cast<gallium::RandomNode*> (&node))
        return std::make_unique<RandomNodeComponent> (*rnd, linkController);

    if (auto* fb = dynamic_cast<gallium::FeedbackNode*> (&node))
        return std::make_unique<FeedbackNodeComponent> (*fb, linkController);

    if (auto* math = dynamic_cast<gallium::MathNode*> (&node))
        return std::make_unique<MathNodeComponent> (*math, linkController);

    if (auto* note = dynamic_cast<gallium::CommentNode*> (&node))
        return std::make_unique<CommentNodeComponent> (*note);

    if (auto* constant = dynamic_cast<gallium::ConstantNode*> (&node))
        return std::make_unique<ConstantNodeComponent> (*constant, linkController);

    if (auto* filter = dynamic_cast<gallium::FilterNode*> (&node))
        return std::make_unique<FilterNodeComponent> (*filter, linkController);

    if (auto* shaper = dynamic_cast<gallium::ShaperNode*> (&node))
        return std::make_unique<ShaperNodeComponent> (*shaper, linkController);

    if (auto* arp = dynamic_cast<gallium::ArpeggiatorNode*> (&node))
        return std::make_unique<ArpeggiatorNodeComponent> (*arp, linkController);

    if (auto* listener = dynamic_cast<gallium::AudioToMidiNode*> (&node))
        return std::make_unique<AudioToMidiNodeComponent> (*listener, linkController);

    if (auto* midiIn = dynamic_cast<gallium::MidiInNode*> (&node))
        return std::make_unique<MidiInNodeComponent> (*midiIn);

    if (auto* env = dynamic_cast<gallium::EnvelopeNode*> (&node))
        return std::make_unique<EnvelopeNodeComponent> (*env, linkController);

    if (auto* range = dynamic_cast<gallium::RangeNode*> (&node))
        return std::make_unique<RangeNodeComponent> (*range, linkController);

    if (auto* viz = dynamic_cast<gallium::VisualizerNode*> (&node))
        return std::make_unique<VisualizerNodeComponent> (*viz);

    if (auto* sampler = dynamic_cast<gallium::SamplerNode*> (&node))
        return std::make_unique<SamplerNodeComponent> (*sampler, linkController, context);

    // Generic fallback (title + ports, no special controls): AudioOutputNode,
    // AudioInputNode (nothing to configure -- see its own class comment).
    return std::make_unique<NodeComponent> (node);
}

} // namespace gallium::editor
