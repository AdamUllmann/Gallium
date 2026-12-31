#include "NodeGraph.h"
#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/SubgraphNode.h"
#include "../Nodes/AudioInputNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/RecordingTapNode.h"
#include "../Nodes/VisualizerNode.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace gallium
{

Node& NodeGraph::addNode (std::shared_ptr<Node> node)
{
    nodes.push_back (std::move (node));
    return *nodes.back();
}

void NodeGraph::removeNode (const juce::String& idOfNode)
{
    const auto nodeId = idOfNode; // it may be the node's own, which goes with it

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
                    in->mode = InputSourceMode::constant; // first: it's back at its number at once, not at nothing for a moment
                    in->sourceNode = nullptr;
                    in->sourceOutputIndex = -1;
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
    voiceBoxes.clear();
    latency = 0.0;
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

    // MIDI goes only from a MIDI output into a MIDI socket, and nothing else goes into a MIDI socket.
    if (! canConnect (*src->outputs[(size_t) outIdx], in))
        return false;

    // The node it goes to may be playing, and reads this from now on. One
    // that's only just been added isn't, until the graph is next compiled: what
    // the input was at is there meanwhile, so that it doesn't jump to 0.
    if (! src->hasBeenPrepared())
        src->outputs[(size_t) outIdx]->fill (in.signalOnly || in.acceptsMidi ? 0.0f : in.getShown().now);

    in.sourceOutputIndex = outIdx;
    in.sourceNode = src;
    in.mode = InputSourceMode::connection;
    return true;
}

void NodeGraph::disconnect (const juce::String& dstId, int inIdx)
{
    auto* dst = findNode (dstId);
    if (dst == nullptr || ! juce::isPositiveAndBelow (inIdx, (int) dst->inputs.size()))
        return;

    auto& in = *dst->inputs[(size_t) inIdx];
    in.mode = InputSourceMode::constant; // first, as above
    in.sourceNode = nullptr;
    in.sourceOutputIndex = -1;
}

void NodeGraph::insertArpeggiator (const juce::String& arpId, const juce::String& midiInId)
{
    auto* arp = dynamic_cast<ArpeggiatorNode*> (findNode (arpId));
    auto* midiIn = dynamic_cast<MidiInNode*> (findNode (midiInId));
    if (arp == nullptr || midiIn == nullptr)
        return;

    // Its outputs are a MIDI In's, as far as they go.
    for (auto& n : nodes)
        if (n.get() != arp)
            for (auto& in : n->inputs)
                if (in->mode.load() == InputSourceMode::connection && in->sourceNode.load() == midiIn
                    && juce::isPositiveAndBelow (in->sourceOutputIndex.load(), (int) arp->outputs.size()))
                {
                    if (! arp->hasBeenPrepared())
                        arp->outputs[(size_t) in->sourceOutputIndex.load()]->fill (in->acceptsMidi ? 0.0f : in->getShown().now); // as in connect()
                    in->sourceNode = arp;
                }

    connect (midiInId, 0, arpId, 0);
}

void NodeGraph::takeOutArpeggiator (const juce::String& nodeId)
{
    auto* arp = dynamic_cast<ArpeggiatorNode*> (findNode (nodeId));
    if (arp == nullptr || arp->midiInput.mode.load() != InputSourceMode::connection)
        return;
    auto* source = arp->midiInput.sourceNode.load();
    if (source == nullptr)
        return;

    const bool givesValues = dynamic_cast<MidiInNode*> (source) != nullptr || dynamic_cast<ArpeggiatorNode*> (source) != nullptr
                             || dynamic_cast<AudioToMidiNode*> (source) != nullptr;
    for (auto& n : nodes)
        for (auto& in : n->inputs)
            if (in->mode.load() == InputSourceMode::connection && in->sourceNode.load() == arp)
            {
                const int output = in->sourceOutputIndex.load();
                if (output > 0 && ! givesValues)
                    continue; // a Graph Input: only notes
                in->sourceOutputIndex = output > 0 ? output : arp->midiInput.sourceOutputIndex.load();
                in->sourceNode = source;
            }
}

namespace
{
    /** One schedulable entry of the flattened graph -- see NodeGraph::compile(). */
    struct FlatEntry
    {
        std::shared_ptr<Node> node;
        juce::String sortKey;                  // "sub-1/osc-2" -- unique across the whole flattened graph, used for deterministic ordering
        SubgraphNode* enclosing = nullptr;     // the Subgraph node this entry sits directly inside (nullptr at the root)
        SubgraphNode* stageOwner = nullptr;    // set only for a SubgraphInputStage entry: whose inputs it resolves
    };

    void flattenInto (const NodeGraph& graph, const juce::String& prefix, SubgraphNode* enclosing, std::vector<FlatEntry>& out)
    {
        for (auto& n : graph.getNodes())
        {
            // Only the root graph's Audio Out reaches the host.
            if (enclosing != nullptr && dynamic_cast<AudioOutputNode*> (n.get()) != nullptr)
                continue;

            if (auto* sub = dynamic_cast<SubgraphNode*> (n.get()))
            {
                out.push_back ({ sub->getInputStage(), prefix + n->id + "/<", enclosing, sub });
                flattenInto (sub->getInnerGraph(), prefix + n->id + "/", sub, out);
                out.push_back ({ n, prefix + n->id, enclosing, nullptr });
                continue;
            }

            out.push_back ({ n, prefix + n->id, enclosing, nullptr });
        }
    }
}

namespace
{
    /** Takes out of `flat` whatever plays only for a recording (see
        InputPort::recorded) and puts it in `leftOut`: a recording has
        already heard it. Everything else plays as it always has, wired to
        the output or not. */
    void leaveOutRecorded (std::vector<FlatEntry>& flat, std::vector<const Node*>& leftOut)
    {
        const auto isWired = [] (const InputPort& in) { return in.mode.load (std::memory_order_relaxed) == InputSourceMode::connection; };
        const auto records = [&isWired] (const FlatEntry& e)
        {
            return e.stageOwner == nullptr && std::any_of (e.node->inputs.begin(), e.node->inputs.end(), [&] (auto& in) { return in->recorded && isWired (*in); });
        };
        if (std::none_of (flat.begin(), flat.end(), records))
            return;

        std::unordered_map<const Node*, size_t> indexOf;
        std::unordered_map<const SubgraphNode*, size_t> stageOf;
        for (size_t i = 0; i < flat.size(); ++i)
        {
            indexOf[flat[i].node.get()] = i;
            if (flat[i].stageOwner != nullptr)
                stageOf[flat[i].stageOwner] = i;
        }

        // What each entry works from, as compile() orders them.
        std::vector<std::vector<size_t>> worksFrom (flat.size());
        std::vector<bool> feedsSomething (flat.size(), false), isRecorded (flat.size(), false);
        const auto feed = [&] (const Node* from, size_t to)
        {
            if (const auto it = indexOf.find (from); it != indexOf.end())
            {
                worksFrom[to].push_back (it->second);
                feedsSomething[it->second] = true;
            }
        };
        const auto feedInputs = [&] (const Node& n, size_t to)
        {
            for (auto& in : n.inputs)
                if (isWired (*in))
                {
                    if (! in->recorded)
                        feed (in->sourceNode.load (std::memory_order_relaxed), to);
                    else if (const auto it = indexOf.find (in->sourceNode.load (std::memory_order_relaxed)); it != indexOf.end())
                        isRecorded[it->second] = true;
                }
        };

        for (size_t i = 0; i < flat.size(); ++i)
        {
            const auto& e = flat[i];
            if (e.stageOwner != nullptr)
            {
                feedInputs (*e.stageOwner, i);
                continue;
            }
            if (auto* sub = dynamic_cast<const SubgraphNode*> (e.node.get()))
            {
                for (auto& out : sub->getOutputNodes())
                    feed (out.get(), i);
                continue;
            }
            feedInputs (*e.node, i);
            if (const auto stage = stageOf.find (e.enclosing); stage != stageOf.end()
                && (dynamic_cast<const GraphInputNode*> (e.node.get()) != nullptr
                    || std::any_of (e.node->inputs.begin(), e.node->inputs.end(), [] (auto& in) { return in->mode.load (std::memory_order_relaxed) == InputSourceMode::macro; })))
                feed (flat[stage->second].node.get(), i);
        }

        const auto spread = [&] (std::vector<size_t> from, std::vector<bool>& reached)
        {
            while (! from.empty())
            {
                const auto i = from.back();
                from.pop_back();
                if (reached[i])
                    continue;
                reached[i] = true;
                from.insert (from.end(), worksFrom[i].begin(), worksFrom[i].end());
            }
        };

        // Needed: whatever ends somewhere (the output, a Visualizer, nowhere)
        // and all it works from. Left out: the rest, if a recording is made from it.
        std::vector<size_t> ends, sources;
        for (size_t i = 0; i < flat.size(); ++i)
        {
            if (! feedsSomething[i] && ! isRecorded[i])
                ends.push_back (i);
            if (isRecorded[i])
                sources.push_back (i);
        }
        std::vector<bool> needed (flat.size(), false), behindRecording (flat.size(), false);
        spread (ends, needed);
        spread (sources, behindRecording);

        std::vector<FlatEntry> kept;
        for (size_t i = 0; i < flat.size(); ++i)
        {
            if (needed[i] || ! behindRecording[i])
                kept.push_back (flat[i]);
            else
                leftOut.push_back (flat[i].node.get());
        }
        flat = std::move (kept);
    }
}

std::vector<std::shared_ptr<Node>> NodeGraph::collectRunnableNodes() const
{
    std::vector<FlatEntry> flat;
    flattenInto (*this, {}, nullptr, flat);

    std::vector<std::shared_ptr<Node>> result;
    result.reserve (flat.size());
    for (auto& e : flat)
        result.push_back (e.node);
    return result;
}

bool NodeGraph::canPlayPerNote (const Node& node)
{
    return dynamic_cast<const MidiInNode*> (&node) == nullptr
        && dynamic_cast<const ArpeggiatorNode*> (&node) == nullptr
        && dynamic_cast<const AudioToMidiNode*> (&node) == nullptr
        && dynamic_cast<const AudioOutputNode*> (&node) == nullptr
        && dynamic_cast<const AudioInputNode*> (&node) == nullptr
        && dynamic_cast<const VisualizerNode*> (&node) == nullptr
        && dynamic_cast<const GraphInputNode*> (&node) == nullptr
        && dynamic_cast<const GraphOutputNode*> (&node) == nullptr
        && dynamic_cast<const SubgraphNode*> (&node) == nullptr
        && dynamic_cast<const RecordingTapNode*> (&node) == nullptr;
}

std::vector<Node*> NodeGraph::nodesInVoiceBox (const VoiceBox& box) const
{
    std::vector<Node*> inside;
    for (auto& n : nodes)
        if (canPlayPerNote (*n) && box.bounds.contains (n->editorPosition + juce::Point<float> (1.0f, 1.0f)))
            inside.push_back (n.get());
    return inside;
}

std::vector<NodeGraph::VoiceGroupSpec> NodeGraph::collectVoiceGroups() const
{
    // Two ways to make nodes play once per note:
    //  - a voice box: the nodes inside it on the canvas;
    //  - a Subgraph node switched to "Once per note": everything inside it.
    // A voice box inside a per-note subgraph adds nothing -- all of it is
    // per note already -- so those aren't looked at.
    std::vector<VoiceGroupSpec> specs;

    for (auto& box : voiceBoxes)
    {
        VoiceGroupSpec spec;
        spec.members = nodesInVoiceBox (box);
        spec.voices = box.voices;
        spec.restrike = box.restrike;
        spec.playing = box.playing;
        if (! spec.members.empty())
            specs.push_back (std::move (spec));
    }

    for (auto& n : nodes)
    {
        auto* sub = dynamic_cast<SubgraphNode*> (n.get());
        if (sub == nullptr)
            continue;

        if (sub->perNote.load())
        {
            VoiceGroupSpec spec;
            for (auto& inner : sub->getInnerGraph().getNodes())
                if (canPlayPerNote (*inner))
                    spec.members.push_back (inner.get());
            spec.voices = sub->voices.load();
            spec.restrike = sub->restrike.load();
            spec.playing = sub->playing;
            if (! spec.members.empty())
                specs.push_back (std::move (spec));
        }
        else
        {
            for (auto& spec : sub->getInnerGraph().collectVoiceGroups())
                specs.push_back (spec);
        }
    }
    return specs;
}

std::shared_ptr<RenderSequence> NodeGraph::compile() const
{
    auto seq = std::make_shared<RenderSequence>();

    std::vector<FlatEntry> flat;
    flattenInto (*this, {}, nullptr, flat);

    seq->nodesInUse.reserve (flat.size());
    for (auto& e : flat)
        seq->nodesInUse.push_back (e.node);

    for (auto& m : macros)
        seq->macrosInUse.push_back (m);
    for (auto& e : flat)
        if (auto* sub = dynamic_cast<SubgraphNode*> (e.node.get()))
            for (auto& m : sub->getInnerGraph().getMacros())
                seq->macrosInUse.push_back (m);

    std::unordered_map<Node*, size_t> indexOf;
    for (size_t i = 0; i < flat.size(); ++i)
        indexOf[flat[i].node.get()] = i;

    std::unordered_map<SubgraphNode*, Node*> stageOf;
    for (auto& e : flat)
        if (e.stageOwner != nullptr)
            stageOf[e.stageOwner] = e.node.get();

    const auto byKey = [&flat] (size_t a, size_t b) { return flat[a].sortKey < flat[b].sortKey; };

    // Per-note groups. Each member runs as a VoiceMemberNode
    // at its own place in the order; every member also waits on the
    // group's MIDI source, so voices are assigned before any of them runs.
    std::unordered_map<Node*, std::pair<std::shared_ptr<VoiceGroup>, size_t>> voiceMemberOf;

    // Everything `source` can't run before: what's wired into it, what's wired
    // into that, and so on, as far as a node that can break a loop.
    const auto whatFeeds = [&] (Node* source)
    {
        std::unordered_set<const Node*> found;
        std::vector<Node*> toVisit { source };
        const auto visitInputs = [&toVisit] (const Node& n)
        {
            for (auto& in : n.inputs)
                if (! in->recorded && in->mode.load (std::memory_order_relaxed) == InputSourceMode::connection)
                    if (auto* src = in->sourceNode.load (std::memory_order_relaxed))
                        toVisit.push_back (src);
        };
        while (! toVisit.empty())
        {
            auto* n = toVisit.back();
            toVisit.pop_back();
            const auto it = indexOf.find (n);
            if (it == indexOf.end() || ! found.insert (n).second)
                continue;

            if (auto* sub = dynamic_cast<SubgraphNode*> (n))
            {
                for (auto& out : sub->getOutputNodes())
                    toVisit.push_back (out.get());
                continue;
            }
            const bool readsSockets = dynamic_cast<GraphInputNode*> (n) != nullptr
                || std::any_of (n->inputs.begin(), n->inputs.end(), [] (const auto& in) { return in->mode.load (std::memory_order_relaxed) == InputSourceMode::macro; });
            if (auto* enclosing = flat[it->second].enclosing; enclosing != nullptr && readsSockets)
                visitInputs (*enclosing);
            if (! n->breaksCyclesAsDelay())
                visitInputs (*n);
        }
        return found;
    };

    const auto voiceGroupSpecs = collectVoiceGroups();
    leaveOutRecorded (flat, seq->leftOut);
    if (! seq->leftOut.empty())
    {
        indexOf.clear();
        for (size_t i = 0; i < flat.size(); ++i)
            indexOf[flat[i].node.get()] = i;
    }

    for (auto& spec : voiceGroupSpecs)
    {
        std::vector<std::shared_ptr<Node>> members;
        for (auto* m : spec.members)
            if (auto it = indexOf.find (m); it != indexOf.end() && ! voiceMemberOf.count (m))
                members.push_back (flat[it->second].node);

        // Whatever an Arpeggiator or an Audio to MIDI works from (an LFO, the
        // Filter in front of it) has to run before it, so before any voice it
        // plays: even in the same box, it runs once for all of them.
        std::shared_ptr<VoiceGroup> group;
        while (group == nullptr && ! members.empty())
        {
            group = std::make_shared<VoiceGroup> (members, spec.voices, spec.restrike, spec.playing);
            if (auto* notes = group->getMidiSourceNode(); notes != nullptr && notes->schedulesNotes())
            {
                const auto before = whatFeeds (notes);
                const auto kept = std::remove_if (members.begin(), members.end(), [&before] (const auto& m) { return before.count (m.get()) > 0; });
                if (kept != members.end())
                {
                    members.erase (kept, members.end());
                    group = nullptr; // again, without them
                }
            }
        }
        if (group == nullptr)
            continue;

        for (size_t k = 0; k < group->members.size(); ++k)
            voiceMemberOf[group->members[k].master.get()] = { group, k };
        seq->voiceGroups.push_back (group);
    }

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
    // relax 0: every connection orders. 1: a delay-breaking node's
    // cycleBreakingInput() doesn't (its other inputs still do). 2: none of a
    // delay-breaking node's inputs do (a loop through a Delay's Time, say).
    //
    // Only nodes that are actually in a loop are relaxed: a loop somewhere
    // else (inside a reverb, say) must not let a Delay in a plain chain run
    // before its input, which would add up to a block of extra delay, more
    // or less depending on the host's buffer size. cycleOf[i] is the loop
    // (strongly connected component) node i is in, from the first attempt's
    // dependencies; loopSize says how many nodes that loop has.
    std::vector<int> cycleOf, loopSize;
    const auto inSameLoop = [&cycleOf, &loopSize] (size_t a, size_t b)
    {
        return ! cycleOf.empty() && cycleOf[a] == cycleOf[b] && loopSize[(size_t) cycleOf[a]] > 1;
    };

    for (const int relax : { 0, 1, 2 })
    {
        const bool allowDelayBreak = relax > 0;
        std::vector<int> inDegree (flat.size(), 0);
        std::vector<std::vector<size_t>> dependents (flat.size());

        const auto addEdge = [&] (Node* from, size_t to)
        {
            const auto it = indexOf.find (from);
            if (it == indexOf.end())
                return; // dangling/mid-rewire source -- resolve() already falls back to silence for it
            dependents[it->second].push_back (to);
            ++inDegree[to];
        };

        for (size_t i = 0; i < flat.size(); ++i)
        {
            auto& e = flat[i];

            if (auto it = voiceMemberOf.find (e.node.get()); it != voiceMemberOf.end())
                if (auto* midiSource = it->second.first->getMidiSourceNode())
                    addEdge (midiSource, i);

            if (e.stageOwner != nullptr)
            {
                // The stage resolves the Subgraph node's own inputs, so it
                // (not the Subgraph node) waits on whatever feeds them.
                for (auto& in : e.stageOwner->inputs)
                    if (in->mode.load (std::memory_order_relaxed) == InputSourceMode::connection)
                        if (auto* src = in->sourceNode.load (std::memory_order_relaxed))
                            addEdge (src, i);
                continue;
            }

            if (auto* sub = dynamic_cast<SubgraphNode*> (e.node.get()))
            {
                // Runs after everything that produces its outputs.
                for (auto& outNode : sub->getOutputNodes())
                    addEdge (outNode.get(), i);
                continue;
            }

            const bool delayBreaker = allowDelayBreak && e.node->breaksCyclesAsDelay() && inSameLoop (i, i);
            if (delayBreaker && relax == 2)
                continue; // this node's own inputs don't create ordering dependencies this attempt
            const InputPort* relaxedInput = nullptr;
            if (delayBreaker)
                if (auto* loopIn = e.node->cycleBreakingInput())
                    if (auto* src = loopIn->sourceNode.load (std::memory_order_relaxed))
                        if (auto it = indexOf.find (src); it != indexOf.end() && inSameLoop (it->second, i))
                            relaxedInput = loopIn; // the loop arrives through here

            Node* enclosingStage = nullptr;
            if (e.enclosing != nullptr)
            {
                const auto it = stageOf.find (e.enclosing);
                if (it != stageOf.end())
                    enclosingStage = it->second;
            }

            if (enclosingStage != nullptr && dynamic_cast<GraphInputNode*> (e.node.get()) != nullptr)
                addEdge (enclosingStage, i);

            bool readsEnclosingMacro = false;

            for (auto& in : e.node->inputs)
            {
                const auto mode = in->mode.load (std::memory_order_relaxed);

                if (in->recorded)
                    continue; // read by a recording, not as this plays

                if (mode == InputSourceMode::connection)
                {
                    if (in.get() == relaxedInput)
                        continue; // the loop may arrive through here: no ordering dependency this attempt
                    if (auto* src = in->sourceNode.load (std::memory_order_relaxed))
                        addEdge (src, i);
                }
                else if (mode == InputSourceMode::macro)
                {
                    readsEnclosingMacro = true;
                }
            }

            // Inside a subgraph every macro belongs to that subgraph, and
            // its per-block signal is written by the stage.
            if (readsEnclosingMacro && enclosingStage != nullptr)
                addEdge (enclosingStage, i);
        }

        // Kahn's algorithm, with the ready set kept sorted by key so the
        // result is deterministic run to run (helpful for debugging and
        // for any future "why did this glitch" diffing between two
        // compiled sequences).
        std::vector<size_t> ready;
        for (size_t i = 0; i < flat.size(); ++i)
            if (inDegree[i] == 0)
                ready.push_back (i);
        std::sort (ready.begin(), ready.end(), byKey);

        std::vector<size_t> order;
        order.reserve (flat.size());

        while (! ready.empty())
        {
            const size_t n = ready.front();
            ready.erase (ready.begin());
            order.push_back (n);

            for (auto dep : dependents[n])
            {
                if (--inDegree[dep] == 0)
                {
                    auto pos = std::lower_bound (ready.begin(), ready.end(), dep, byKey);
                    ready.insert (pos, dep);
                }
            }
        }

        if (order.size() == flat.size())
        {
            seq->order.reserve (order.size());
            for (auto i : order)
            {
                if (auto it = voiceMemberOf.find (flat[i].node.get()); it != voiceMemberOf.end())
                    seq->order.push_back (std::make_shared<VoiceMemberNode> (it->second.first, it->second.second));
                else
                    seq->order.push_back (flat[i].node);

                if (flat[i].node->schedulesNotes())
                    seq->noteSchedulers.push_back (flat[i].node.get());
            }

            // A delay-breaking node that now runs before the node feeding its
            // loop input reads its history first and takes that input after
            // the rest of the graph (see Node::processBeforeInput()), so the
            // loop is exactly as long as its delay. Inside a voice box the
            // entry is the member's VoiceMemberNode, which runs every voice's
            // copy that way.
            seq->deferInput.assign (order.size(), false);
            if (allowDelayBreak)
            {
                std::unordered_map<const Node*, size_t> positionOf;
                for (size_t k = 0; k < order.size(); ++k)
                    positionOf[flat[order[k]].node.get()] = k;

                for (size_t k = 0; k < order.size(); ++k)
                {
                    auto& node = flat[order[k]].node;
                    if (! node->breaksCyclesAsDelay())
                        continue;

                    auto* loopInput = node->cycleBreakingInput();
                    if (loopInput == nullptr || loopInput->mode.load (std::memory_order_relaxed) != InputSourceMode::connection)
                        continue;

                    const auto it = positionOf.find (loopInput->sourceNode.load (std::memory_order_relaxed));
                    if (it != positionOf.end() && it->second > k)
                    {
                        seq->deferInput[k] = true;
                        seq->deferredIndices.push_back (k);
                    }
                }
            }
            return seq;
        }

        // The first attempt found a loop: work out which nodes are in one
        // (Tarjan's strongly connected components), so the next attempts
        // relax only those.
        if (relax == 0)
        {
            const size_t n = flat.size();
            cycleOf.assign (n, -1);
            std::vector<int> index (n, -1), low (n, 0);
            std::vector<bool> onStack (n, false);
            std::vector<size_t> stack;
            int nextIndex = 0;

            for (size_t root = 0; root < n; ++root)
            {
                if (index[root] >= 0)
                    continue;

                // Iterative depth-first search: (node, next dependent to visit).
                std::vector<std::pair<size_t, size_t>> work { { root, 0 } };
                index[root] = low[root] = nextIndex++;
                stack.push_back (root);
                onStack[root] = true;

                while (! work.empty())
                {
                    auto& [v, next] = work.back();
                    if (next < dependents[v].size())
                    {
                        const size_t w = dependents[v][next++];
                        if (index[w] < 0)
                        {
                            index[w] = low[w] = nextIndex++;
                            stack.push_back (w);
                            onStack[w] = true;
                            work.push_back ({ w, 0 });
                        }
                        else if (onStack[w])
                        {
                            low[v] = std::min (low[v], index[w]);
                        }
                        continue;
                    }

                    if (low[v] == index[v])
                    {
                        const int id = (int) loopSize.size();
                        int size = 0;
                        size_t w;
                        do
                        {
                            w = stack.back();
                            stack.pop_back();
                            onStack[w] = false;
                            cycleOf[w] = id;
                            ++size;
                        } while (w != v);
                        loopSize.push_back (size);
                    }

                    const size_t finished = v;
                    work.pop_back();
                    if (! work.empty())
                        low[work.back().first] = std::min (low[work.back().first], low[finished]);
                }
            }

            // A node wired straight back into itself is a loop of its own.
            for (size_t v = 0; v < n; ++v)
                if (std::find (dependents[v].begin(), dependents[v].end(), v) != dependents[v].end())
                    loopSize[(size_t) cycleOf[v]] = std::max (loopSize[(size_t) cycleOf[v]], 2);
        }

        // Otherwise: still a cycle even allowing delay-breaking (falls
        // through to try that relaxation on the next loop iteration), or a
        // cycle that persists even with it (falls through to the error
        // below, since the loop is finished).
    }

    seq->valid = false;
    seq->error = "There's a loop in the graph, so the sound is muted until it's broken. "
                 "(Only a Delay or Feedback node can close a loop.)";
    return seq;
}

std::shared_ptr<Node> NodeGraph::replaceNode (const juce::String& nodeId, std::shared_ptr<Node> replacement)
{
    for (auto& n : nodes)
    {
        if (n->id == nodeId)
        {
            auto old = n;
            n = std::move (replacement);
            return old;
        }
    }

    jassertfalse; // no such node
    return nullptr;
}

Macro& NodeGraph::addMacro (std::shared_ptr<Macro> macro)
{
    macro->byHand = macro->getValueByHand();
    macros.push_back (std::move (macro));
    return *macros.back();
}

void NodeGraph::removeMacro (const juce::String& idOfMacro)
{
    const auto macroId = idOfMacro; // it may be the macro's own
    auto* target = findMacro (macroId);
    if (target == nullptr)
        return;

    // Every port attached to this macro lets go of it *before* it's
    // destroyed below -- see this method's own header comment for why a
    // linear scan here, rather than Macro tracking its own reverse list of
    // attachments, is the simpler and equally correct choice.
    for (auto& n : nodes)
        for (auto& in : n->inputs)
            if (in->macroSource.load() == target)
                in->releaseMacro();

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
