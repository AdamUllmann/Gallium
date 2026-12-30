#include "Latency.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/SubgraphNode.h"

#include <unordered_map>

namespace gallium
{

namespace
{
    /** How late what comes out of `node` is, from the nodes before it. */
    double latencyAt (const Node* node, std::unordered_map<const Node*, double>& known)
    {
        if (const auto it = known.find (node); it != known.end())
            return it->second;
        known[node] = 0.0; // going round a loop makes it no later

        double before = 0.0;
        for (const auto& in : node->inputs)
            if (in->mode.load (std::memory_order_relaxed) == InputSourceMode::connection && ! in->recorded)
                if (const auto* source = in->sourceNode.load (std::memory_order_relaxed))
                    before = juce::jmax (before, latencyAt (source, known));

        const auto* sub = dynamic_cast<const SubgraphNode*> (node);
        const double own = sub != nullptr && ! sub->bypassed.load (std::memory_order_relaxed) ? latencyOf (sub->getInnerGraph()) : 0.0;
        return known[node] = before + own;
    }
}

double latencyOf (const NodeGraph& graph)
{
    if (graph.latency > 0.0)
        return graph.latency;

    std::unordered_map<const Node*, double> known;
    double latest = 0.0;
    for (const auto& node : graph.getNodes())
        if (dynamic_cast<const AudioOutputNode*> (node.get()) != nullptr || dynamic_cast<const GraphOutputNode*> (node.get()) != nullptr)
            latest = juce::jmax (latest, latencyAt (node.get(), known));
    return juce::jmin (latest, maxLatency);
}

} // namespace gallium
