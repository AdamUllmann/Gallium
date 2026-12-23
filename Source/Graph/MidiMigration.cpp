#include "MidiMigration.h"

#include <limits>

#include "NodeTypes.h"
#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/SamplerNode.h"

namespace gallium
{

namespace
{
    int midiSocketIndex (const Node& node)
    {
        for (int i = 0; i < (int) node.inputs.size(); ++i)
            if (node.inputs[(size_t) i]->acceptsMidi)
                return i;
        return -1;
    }

    juce::String uniqueId (const NodeGraph& graph, const juce::String& base)
    {
        if (graph.findNode (base) == nullptr)
            return base;
        for (int i = 2;; ++i)
            if (graph.findNode (base + "-" + juce::String (i)) == nullptr)
                return base + "-" + juce::String (i);
    }
}

juce::String upgradeLegacyMidi (NodeGraph& graph)
{
    std::vector<Node*> listeners;

    for (auto& n : graph.getNodes())
    {
        if (auto* osc = dynamic_cast<OscillatorNode*> (n.get()))
        {
            if (osc->frequencyInput.mode.load() == InputSourceMode::midi
                && osc->frequencyInput.midiType.load() == MidiSourceType::noteFrequencyHz)
            {
                osc->frequencyInput.mode = InputSourceMode::constant; // its slider value comes back for when it's unwired
                listeners.push_back (osc);
            }
        }
        else if (auto* sampler = dynamic_cast<SamplerNode*> (n.get()))
        {
            if (sampler->followMidiPitch.exchange (false))
                listeners.push_back (sampler);
        }
        else if (auto* env = dynamic_cast<EnvelopeNode*> (n.get()))
        {
            if (env->followMidi.exchange (false))
                listeners.push_back (env);
        }
    }

    if (listeners.empty())
        return {};

    // One that already hears everything, unchanged, will do; otherwise add one.
    MidiInNode* midiIn = nullptr;
    for (auto& n : graph.getNodes())
        if (auto* m = dynamic_cast<MidiInNode*> (n.get()))
            if (m->channel.load() == 0 && m->lowNote.load() == 0 && m->highNote.load() == 127 && m->transpose.load() == 0)
            {
                midiIn = m;
                break;
            }

    juce::String added;
    if (midiIn == nullptr)
    {
        added = uniqueId (graph, "midi-in");
        auto node = createNode (NodeType::midiIn, added);
        midiIn = dynamic_cast<MidiInNode*> (node.get());
        midiIn->sustainPedal = false; // the patch was made before the pedal did anything
        graph.addNode (node);
    }

    for (auto* listener : listeners)
    {
        const int socket = midiSocketIndex (*listener);
        if (socket >= 0 && listener->inputs[(size_t) socket]->mode.load() != InputSourceMode::connection)
            graph.connect (midiIn->id, 0, listener->id, socket);
    }

    if (added.isNotEmpty())
        placeMidiInBesideListeners (graph, added);
    return added;
}

void placeMidiInBesideListeners (NodeGraph& graph, const juce::String& midiInId)
{
    auto* midiIn = graph.findNode (midiInId);
    if (midiIn == nullptr)
        return;

    float minX = 0.0f, sumY = 0.0f;
    int count = 0;
    for (auto& n : graph.getNodes())
        for (auto& in : n->inputs)
            if (in->acceptsMidi && in->sourceNode.load() == midiIn)
            {
                minX = count == 0 ? n->editorPosition.x : juce::jmin (minX, n->editorPosition.x);
                sumY += n->editorPosition.y;
                ++count;
                break;
            }

    if (count == 0)
        return;

    // To the left of what it feeds. If that would make it the leftmost
    // node, move everything else right to make room instead: a patch
    // opens with its old left edge at the left of the view, so anything
    // further left would start out of sight.
    float graphMinX = std::numeric_limits<float>::max();
    for (auto& n : graph.getNodes())
        if (n.get() != midiIn)
            graphMinX = juce::jmin (graphMinX, n->editorPosition.x);

    float x = minX - 250.0f;
    if (x < graphMinX)
    {
        const float shift = graphMinX - x;
        for (auto& n : graph.getNodes())
            if (n.get() != midiIn)
                n->editorPosition.x += shift;
        x = graphMinX;
    }
    midiIn->editorPosition = { x, sumY / (float) count };
}

} // namespace gallium
