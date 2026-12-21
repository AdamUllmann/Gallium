#include "EffectChain.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/SubgraphNode.h"

#include <algorithm>
#include <set>

namespace gallium::chain
{

namespace
{
    bool isConnection (const InputPort& port)
    {
        return port.mode.load() == InputSourceMode::connection && port.sourceNode.load() != nullptr;
    }

    /** Wires `to` from wherever `from` is wired from. Leaves `to` alone if `from` isn't wired. */
    void takeFeed (NodeGraph& graph, const InputPort& from, Node& toNode, int toIndex)
    {
        if (isConnection (from))
            graph.connect (from.sourceNode.load()->id, from.sourceOutputIndex.load(), toNode.id, toIndex);
        else
            graph.disconnect (toNode.id, toIndex);
    }

}

int Chain::indexOf (const Node* node) const
{
    for (size_t i = 0; i < pedals.size(); ++i)
        if (pedals[i] == node)
            return (int) i;
    return -1;
}

bool isEffectShaped (const SubgraphNode& node)
{
    return node.getNumSignalInputs() >= 2
        && node.outputs.size() >= 2
        && ! node.inputs[0]->acceptsMidi
        && ! node.inputs[1]->acceptsMidi;
}

Chain find (const NodeGraph& graph)
{
    Chain c;

    for (auto& n : graph.getNodes())
        if (auto* out = dynamic_cast<AudioOutputNode*> (n.get()))
        {
            c.output = out;
            break;
        }

    if (c.output == nullptr)
        return c;

    Node* current = c.output;
    std::set<const Node*> seen { current };

    for (;;)
    {
        const auto& left = *current->inputs[0];
        const auto& right = *current->inputs[1];

        auto* src = dynamic_cast<SubgraphNode*> (left.sourceNode.load());
        const bool isPedal = isConnection (left) && isConnection (right)
                          && src != nullptr && right.sourceNode.load() == src
                          && left.sourceOutputIndex.load() == 0 && right.sourceOutputIndex.load() == 1
                          && isEffectShaped (*src)
                          && seen.count (src) == 0;

        if (! isPedal)
        {
            c.sourceLeft = isConnection (left) ? left.sourceNode.load() : nullptr;
            c.sourceRight = isConnection (right) ? right.sourceNode.load() : nullptr;
            break;
        }

        seen.insert (src);
        c.pedals.insert (c.pedals.begin(), src);
        current = src;
    }

    return c;
}

bool insert (NodeGraph& graph, SubgraphNode& node, int index)
{
    auto c = find (graph);
    if (c.output == nullptr || c.indexOf (&node) >= 0 || ! isEffectShaped (node))
        return false;

    if (index < 0 || index > (int) c.pedals.size())
        index = (int) c.pedals.size();

    Node& after = index < (int) c.pedals.size() ? static_cast<Node&> (*c.pedals[(size_t) index]) : static_cast<Node&> (*c.output);

    // What fed this place now feeds the new pedal. A mono source (only
    // Left wired) feeds both of its inputs.
    const auto& left = *after.inputs[0];
    const auto& right = *after.inputs[1];
    takeFeed (graph, left, node, 0);
    takeFeed (graph, isConnection (right) || ! isConnection (left) ? right : left, node, 1);

    graph.connect (node.id, 0, after.id, 0);
    graph.connect (node.id, 1, after.id, 1);

    // Room on the canvas: the new pedal goes where `after` was, and
    // everything from there on moves right -- except nodes that could be
    // in a voice box, where moving one could take it out of the box and
    // change how it plays. (The pedals, Audio Out and the like play once
    // wherever they are.)
    const float fromX = after.editorPosition.x - 1.0f;
    node.editorPosition = after.editorPosition;
    for (auto& n : graph.getNodes())
        if (n.get() != &node && n->editorPosition.x >= fromX && ! NodeGraph::canPlayPerNote (*n))
            n->editorPosition.x += spacing;

    return true;
}

bool detach (NodeGraph& graph, SubgraphNode& node)
{
    auto c = find (graph);
    const int index = c.indexOf (&node);
    if (index < 0)
        return false;

    Node& after = index + 1 < (int) c.pedals.size() ? static_cast<Node&> (*c.pedals[(size_t) index + 1])
                                                    : static_cast<Node&> (*c.output);

    takeFeed (graph, *node.inputs[0], after, 0);
    takeFeed (graph, *node.inputs[1], after, 1);
    graph.disconnect (node.id, 0);
    graph.disconnect (node.id, 1);
    return true;
}

bool move (NodeGraph& graph, SubgraphNode& node, int newIndex)
{
    auto before = find (graph);
    const int from = before.indexOf (&node);
    if (from < 0)
        return false;

    newIndex = juce::jlimit (0, (int) before.pedals.size() - 1, newIndex);
    if (newIndex == from)
        return true;

    // Each place in the row keeps its spot on the canvas; the pedals swap.
    std::vector<juce::Point<float>> places;
    for (auto* p : before.pedals)
        places.push_back (p->editorPosition);
    const auto outputPlace = before.output->editorPosition;

    detach (graph, node);
    insert (graph, node, newIndex);

    auto after = find (graph);
    for (size_t i = 0; i < after.pedals.size() && i < places.size(); ++i)
        after.pedals[i]->editorPosition = places[i];
    after.output->editorPosition = outputPlace;
    return true;
}

} // namespace gallium::chain
