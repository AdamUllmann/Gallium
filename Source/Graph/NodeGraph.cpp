#include "NodeGraph.h"

#include <algorithm>
#include <unordered_map>

namespace gallium
{

Node& NodeGraph::addNode (std::shared_ptr<Node> node)
{
    nodes.push_back (std::move (node));
    return *nodes.back();
}

void NodeGraph::removeNode (const juce::String& nodeId)
{
    // Clear any connections that pointed at the node being removed, so no
    // other node is left holding a dangling sourceNode pointer.
    for (auto& n : nodes)
    {
        for (auto& in : n->inputs)
        {
            if (auto* src = in->sourceNode.load())
            {
                if (src->id == nodeId)
                {
                    in->sourceNode = nullptr;
                    in->sourceOutputIndex = -1;
                    in->mode = InputSourceMode::constant;
                }
            }
        }
    }

    nodes.erase (
        std::remove_if (nodes.begin(), nodes.end(),
                         [&] (const std::shared_ptr<Node>& n) { return n->id == nodeId; }),
        nodes.end());
}

Node* NodeGraph::findNode (const juce::String& nodeId) const
{
    for (auto& n : nodes)
        if (n->id == nodeId)
            return n.get();
    return nullptr;
}

void NodeGraph::clear()
{
    nodes.clear();
    macros.clear();
}

juce::String NodeGraph::generateUniqueId (const juce::String& prefix) const
{
    int suffix = 1;
    juce::String candidate;

    do
    {
        candidate = prefix + "-" + juce::String (suffix++);
    } while (findNode (candidate) != nullptr);

    return candidate;
}

bool NodeGraph::connect (const juce::String& srcId, int outIdx, const juce::String& dstId, int inIdx)
{
    auto* src = findNode (srcId);
    auto* dst = findNode (dstId);

    if (src == nullptr || dst == nullptr)
        return false;
    if (! juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
        return false;
    if (! juce::isPositiveAndBelow (inIdx, (int) dst->inputs.size()))
        return false;

    auto& in = *dst->inputs[(size_t) inIdx];
    in.sourceNode = src;
    in.sourceOutputIndex = outIdx;
    in.mode = InputSourceMode::connection;
    return true;
}

void NodeGraph::disconnect (const juce::String& dstId, int inIdx)
{
    auto* dst = findNode (dstId);
    if (dst == nullptr || ! juce::isPositiveAndBelow (inIdx, (int) dst->inputs.size()))
        return;

    auto& in = *dst->inputs[(size_t) inIdx];
    in.sourceNode = nullptr;
    in.sourceOutputIndex = -1;
    in.mode = InputSourceMode::constant;
}

std::shared_ptr<RenderSequence> NodeGraph::compile() const
{
    auto seq = std::make_shared<RenderSequence>();

    std::unordered_map<Node*, std::shared_ptr<Node>> byPtr;
    for (auto& n : nodes)
        byPtr[n.get()] = n;

    auto byId = [] (Node* a, Node* b) { return a->id < b->id; };

    // Two attempts. The first treats every connection as a normal ordering
    // dependency -- this is what runs for the overwhelming majority of
    // graphs, and it's what keeps a Delay node used in a plain, non-looping
    // chain fully sample-accurate: nothing is relaxed unless a cycle
    // actually forces it. Only if that fails because of a genuine cycle do
    // we retry, this time not counting a connection as an ordering
    // dependency when it feeds a node whose breaksCyclesAsDelay() is true
    // (see Node.h for exactly what that means at runtime). A cycle that
    // still can't be resolved even with that relaxation -- anything not
    // routed through a node like that -- is a real error, not a delay loop,
    // and is reported as such.
    for (const bool allowDelayBreak : { false, true })
    {
        std::unordered_map<Node*, int> inDegree;
        std::unordered_map<Node*, std::vector<Node*>> dependents;

        for (auto& n : nodes)
            inDegree[n.get()] = 0;

        for (auto& n : nodes)
        {
            if (allowDelayBreak && n->breaksCyclesAsDelay())
                continue; // this node's own inputs don't create ordering dependencies this attempt

            for (auto& in : n->inputs)
            {
                if (in->mode.load (std::memory_order_relaxed) != InputSourceMode::connection)
                    continue;

                auto* src = in->sourceNode.load (std::memory_order_relaxed);
                if (src != nullptr && byPtr.find (src) != byPtr.end())
                {
                    dependents[src].push_back (n.get());
                    inDegree[n.get()]++;
                }
            }
        }

        // Kahn's algorithm, with the ready set kept sorted by id so the
        // result is deterministic run to run (helpful for debugging and
        // for any future "why did this glitch" diffing between two
        // compiled sequences).
        std::vector<Node*> ready;
        for (auto& [node, degree] : inDegree)
            if (degree == 0)
                ready.push_back (node);
        std::sort (ready.begin(), ready.end(), byId);

        std::vector<Node*> order;
        order.reserve (nodes.size());

        while (! ready.empty())
        {
            Node* n = ready.front();
            ready.erase (ready.begin());
            order.push_back (n);

            auto it = dependents.find (n);
            if (it == dependents.end())
                continue;

            for (auto* dep : it->second)
            {
                if (--inDegree[dep] == 0)
                {
                    auto pos = std::lower_bound (ready.begin(), ready.end(), dep, byId);
                    ready.insert (pos, dep);
                }
            }
        }

        if (order.size() == nodes.size())
        {
            seq->order.reserve (order.size());
            for (auto* n : order)
                seq->order.push_back (byPtr[n]);
            return seq;
        }

        // Otherwise: still a cycle even allowing delay-breaking (falls
        // through to try that relaxation on the next loop iteration), or a
        // cycle that persists even with it (falls through to the error
        // below, since the loop is finished).
    }

    seq->valid = false;
    seq->error = "Cycle detected in the node graph -- audio is muted until it's resolved. "
                 "(A Delay node can legitimately close a feedback loop; anything else in a cycle can't.)";
    return seq;
}

Macro& NodeGraph::addMacro (std::shared_ptr<Macro> macro)
{
    macros.push_back (std::move (macro));
    return *macros.back();
}

void NodeGraph::removeMacro (const juce::String& macroId)
{
    auto* target = findMacro (macroId);
    if (target == nullptr)
        return;

    // Revert every port currently attached to this macro back to a plain
    // constant *before* the macro itself is destroyed below -- see this
    // method's own header comment for why a linear scan here, rather than
    // Macro tracking its own reverse list of attachments, is the simpler
    // and equally correct choice.
    for (auto& n : nodes)
        for (auto& in : n->inputs)
            if (in->mode.load() == InputSourceMode::macro && in->macroSource.load() == target)
            {
                in->macroSource = nullptr;
                in->mode = InputSourceMode::constant;
            }

    macros.erase (
        std::remove_if (macros.begin(), macros.end(),
                         [&] (const std::shared_ptr<Macro>& m) { return m->id == macroId; }),
        macros.end());
}

Macro* NodeGraph::findMacro (const juce::String& macroId) const
{
    for (auto& m : macros)
        if (m->id == macroId)
            return m.get();
    return nullptr;
}

juce::String NodeGraph::generateUniqueMacroId() const
{
    int suffix = 1;
    juce::String candidate;

    do
    {
        candidate = "macro-" + juce::String (suffix++);
    } while (findMacro (candidate) != nullptr);

    return candidate;
}

bool NodeGraph::attachMacroToPort (const juce::String& macroId, const juce::String& dstId, int inIdx, float rangeMin, float rangeMax)
{
    auto* macro = findMacro (macroId);
    auto* dst = findNode (dstId);

    if (macro == nullptr || dst == nullptr)
        return false;
    if (! juce::isPositiveAndBelow (inIdx, (int) dst->inputs.size()))
        return false;

    auto& in = *dst->inputs[(size_t) inIdx];
    in.macroSource = macro;
    in.macroRangeMin = rangeMin;
    in.macroRangeMax = rangeMax;
    in.mode = InputSourceMode::macro;
    return true;
}

} // namespace gallium
