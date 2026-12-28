#include "Arrange.h"
#include "CanvasGeometry.h"
#include "../Nodes/SubgraphNode.h"
#include "NodeTypes.h"

#include <algorithm>
#include <cmath>

namespace gallium
{

namespace
{
    constexpr float gap = 40.0f;

    juce::Point<float> roughSize (const Node& node)
    {
        if (node.editorWidth > 0.0f && node.editorHeight > 0.0f)
            return { node.editorWidth, node.editorHeight };

        if (dynamic_cast<const SubgraphNode*> (&node) != nullptr)
            return { 210.0f, 150.0f + 50.0f * (float) node.inputs.size() };

        switch (identifyNodeType (node))
        {
            case NodeType::arpeggiator: return { 340.0f, 450.0f };
            case NodeType::audioToMidi: return { 220.0f, 430.0f };
            case NodeType::envelope:    return { 260.0f, 480.0f };
            case NodeType::sampler:     return { 220.0f, 490.0f };
            case NodeType::visualizer:  return { 260.0f, 330.0f };
            case NodeType::midiIn:      return { 220.0f, 372.0f };
            case NodeType::oscillator:  return { 190.0f, 370.0f };
            case NodeType::random:      return { 190.0f, 304.0f };
            case NodeType::shaper:      return { 190.0f, 300.0f };
            case NodeType::filter:      return { 190.0f, 272.0f };
            case NodeType::range:       return { 190.0f, 268.0f };
            case NodeType::delay:       return { 190.0f, 230.0f };
            case NodeType::feedback:
            case NodeType::graphInput:  return { 190.0f, 190.0f };
            case NodeType::comment:     return { 240.0f, 130.0f };
            case NodeType::graphOutput: return { 190.0f, 134.0f };
            case NodeType::math:
            case NodeType::constant:    return { 190.0f, 122.0f };
            case NodeType::audioInput:
            case NodeType::audioOutput: return { 190.0f, 86.0f };
            case NodeType::subgraph:    break;
        }
        return { 190.0f, 200.0f };
    }

    /** Moves `node` down until it's clear of `others`. */
    void moveClear (Node& node, const std::vector<const Node*>& others)
    {
        for (bool moved = true; moved;)
        {
            moved = false;
            const auto mine = roughBounds (node).expanded (gap * 0.25f);
            for (auto* other : others)
                if (other != &node && mine.intersects (roughBounds (*other)))
                {
                    node.editorPosition.y = roughBounds (*other).getBottom() + gap;
                    moved = true;
                    break;
                }
        }
    }
}

juce::Rectangle<float> roughBounds (const Node& node)
{
    const auto size = roughSize (node);
    return { node.editorPosition.x, node.editorPosition.y, size.x, size.y };
}

void arrangeAsBefore (NodeGraph& edited, const NodeGraph& before)
{
    std::vector<const Node*> placed;
    std::vector<Node*> fresh;

    for (auto& n : edited.getNodes())
    {
        const auto* old = before.findNode (n->id);
        if (old == nullptr || identifyNodeType (*old) != identifyNodeType (*n))
        {
            fresh.push_back (n.get());
            continue;
        }
        n->editorPosition = old->editorPosition;
        n->editorWidth = old->editorWidth;
        n->editorHeight = old->editorHeight;
        placed.push_back (n.get());
    }

    for (auto& box : edited.voiceBoxes)
        for (auto& old : before.voiceBoxes)
            if (old.id == box.id)
                box.bounds = old.bounds;

    if (placed.empty())
        return;

    const auto isPlaced = [&placed] (const Node* n) { return std::find (placed.begin(), placed.end(), n) != placed.end(); };

    // Each round places what's wired to something already placed: to the
    // right of what feeds it, or else to the left of what it feeds.
    while (! fresh.empty())
    {
        Node* next = nullptr;
        juce::Point<float> where;

        for (auto* n : fresh)
        {
            for (auto& in : n->inputs)
                if (auto* source = in->mode.load() == InputSourceMode::connection ? in->sourceNode.load() : nullptr; source != nullptr && isPlaced (source))
                {
                    next = n;
                    where = { roughBounds (*source).getRight() + gap * 1.5f, source->editorPosition.y };
                    break;
                }
            if (next != nullptr)
                break;

            for (auto& other : edited.getNodes())
            {
                if (! isPlaced (other.get()))
                    continue;
                for (auto& in : other->inputs)
                    if (in->mode.load() == InputSourceMode::connection && in->sourceNode.load() == n)
                    {
                        next = n;
                        where = { other->editorPosition.x - roughSize (*n).x - gap * 1.5f, other->editorPosition.y };
                    }
            }
            if (next != nullptr)
                break;
        }

        if (next == nullptr) // wired to nothing that's there: under everything
        {
            next = fresh.front();
            auto all = roughBounds (*placed.front());
            for (auto* n : placed)
                all = all.getUnion (roughBounds (*n));
            where = { all.getX(), all.getBottom() + gap * 1.5f };
        }

        next->editorPosition = where;
        moveClear (*next, placed);
        placed.push_back (next);
        fresh.erase (std::find (fresh.begin(), fresh.end(), next));
    }
}

void fitVoiceBoxes (NodeGraph& graph, const juce::var& text)
{
    auto* boxes = text.getProperty ("voiceboxes", juce::var()).getArray();
    if (boxes == nullptr)
        return;

    std::vector<juce::Rectangle<float>> taken;

    for (auto& boxVar : *boxes)
    {
        const auto id = boxVar.getProperty ("id", juce::var()).toString();
        const auto box = std::find_if (graph.voiceBoxes.begin(), graph.voiceBoxes.end(), [&id] (auto& b) { return b.id == id; });
        auto* ids = boxVar.getProperty ("nodes", juce::var()).getArray();
        if (box == graph.voiceBoxes.end() || ids == nullptr)
            continue;

        std::vector<Node*> wanted;
        for (auto& nodeId : *ids)
            if (auto* n = graph.findNode (nodeId.toString()); n != nullptr && NodeGraph::canPlayPerNote (*n))
                wanted.push_back (n);

        auto inside = graph.nodesInVoiceBox (*box);
        const bool already = inside.size() == wanted.size()
                             && std::all_of (wanted.begin(), wanted.end(), [&inside] (Node* n) { return std::find (inside.begin(), inside.end(), n) != inside.end(); });

        if (! already && ! wanted.empty())
        {
            const auto frame = [&wanted]
            {
                auto area = roughBounds (*wanted.front());
                for (auto* n : wanted)
                    area = area.getUnion (roughBounds (*n));
                return area.expanded (gap, gap).withTop (area.getY() - gap * 1.5f); // its title bar is at the top
            };

            // Below any box before this one, so that no node is in two.
            for (auto& other : taken)
                if (const auto area = frame(); area.intersects (other))
                    for (auto* n : wanted)
                        n->editorPosition.y += other.getBottom() + gap - area.getY();

            box->bounds = frame();

            // What isn't meant to be in it goes underneath.
            std::vector<const Node*> outside;
            for (auto& n : graph.getNodes())
                if (! box->bounds.intersects (roughBounds (*n)))
                    outside.push_back (n.get());
            for (auto& n : graph.getNodes())
            {
                if (std::find (wanted.begin(), wanted.end(), n.get()) != wanted.end() || ! box->bounds.intersects (roughBounds (*n)))
                    continue;
                n->editorPosition.y = box->bounds.getBottom() + gap;
                moveClear (*n, outside);
                outside.push_back (n.get());
            }
        }
        taken.push_back (box->bounds);
    }
}

void keepOnCanvas (NodeGraph& graph)
{
    const juce::Rectangle<float> canvas (0.0f, 0.0f, canvasWorldExtent, canvasWorldExtent);
    const auto& nodes = graph.getNodes();
    for (auto& n : nodes)
        if (! std::isfinite (n->editorPosition.x) || ! std::isfinite (n->editorPosition.y))
            n->editorPosition = { canvasWorldCenter, canvasWorldCenter };

    if (std::all_of (nodes.begin(), nodes.end(), [&canvas] (const auto& n) { return canvas.contains (roughBounds (*n)); }))
        return;

    auto all = roughBounds (*nodes.front());
    for (auto& n : nodes)
        all = all.getUnion (roughBounds (*n));

    const juce::Point<float> offset (std::round (canvasWorldCenter - all.getCentreX()), std::round (canvasWorldCenter - all.getCentreY()));
    for (auto& n : nodes)
        n->editorPosition += offset;
    for (auto& box : graph.voiceBoxes)
        box.bounds += offset;
}

} // namespace gallium
