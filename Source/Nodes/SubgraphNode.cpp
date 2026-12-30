#include "SubgraphNode.h"

#include <algorithm>

namespace gallium
{

namespace
{
    juce::String normalisePortKey (const juce::String& name)
    {
        // Same normalisation Graph/GraphText.cpp uses to turn a port name
        // into a JSON property key -- two socket names that normalise to
        // the same key would be indistinguishable in a saved file, so
        // uniqueness is enforced on this form, not the raw display name.
        return name.toLowerCase().removeCharacters (" _-");
    }

    void copyPortState (const InputPort& from, InputPort& to)
    {
        to.constantValue = from.constantValue.load();
        to.sourceNode = from.sourceNode.load();
        to.sourceOutputIndex = from.sourceOutputIndex.load();
        to.midiType = from.midiType.load();
        to.midiControllerNumber = from.midiControllerNumber.load();
        to.macroSource = from.macroSource.load();
        to.macroRangeMin = from.macroRangeMin.load();
        to.macroRangeMax = from.macroRangeMax.load();
        to.mode = from.mode.load(); // last, so a reader never sees the new mode with stale fields
    }

    template <typename NodePtr>
    void sortByOrderThenId (std::vector<NodePtr>& v)
    {
        std::sort (v.begin(), v.end(), [] (const NodePtr& a, const NodePtr& b)
        {
            if (a->order != b->order)
                return a->order < b->order;
            return a->id < b->id;
        });
    }
}

// ---------------------------------------------------------------------------

SubgraphInputStage::SubgraphInputStage (SubgraphNode& ownerNode, std::vector<Target> targetsInOrder)
    : Node (ownerNode.id + "/<in", "Subgraph Input Stage"),
      owner (ownerNode),
      targets (std::move (targetsInOrder))
{
}

void SubgraphInputStage::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);

    for (auto& t : targets)
        if (t.macro != nullptr)
            t.macro->signal.setSize (1, newMaxBlockSize, false, false, true);
}

void SubgraphInputStage::process (const BlockContext& ctx)
{
    const int count = juce::jmin ((int) targets.size(), (int) owner.inputs.size());

    for (int i = 0; i < count; ++i)
    {
        auto& t = targets[(size_t) i];
        auto& socket = *owner.inputs[(size_t) i];

        if (socket.acceptsMidi)
        {
            // Pass on the notes the socket is wired to (or none), and light
            // the cable inside while one is held.
            if (t.graphInput != nullptr && t.graphInput->output.buffer.getNumSamples() >= ctx.numSamples)
            {
                const auto* notes = socket.midiSource();
                t.graphInput->output.midiData = notes;
                juce::FloatVectorOperations::fill (t.graphInput->output.buffer.getWritePointer (0),
                                                    notes != nullptr && notes->isNoteHeld() ? 1.0f : 0.0f, ctx.numSamples);
                t.graphInput->fedThisBlock = true;
            }
            continue;
        }

        if (t.graphInput != nullptr)
        {
            auto& inside = t.graphInput->output;
            if (inside.buffer.getNumSamples() >= ctx.numSamples)
            {
                if (socket.isStereo())
                {
                    for (int side = 0; side < 2; ++side)
                        juce::FloatVectorOperations::copy (inside.sides.getWritePointer (side), socket.resolveSide (ctx, side), ctx.numSamples);
                    inside.mixSides (ctx.numSamples);
                }
                else
                {
                    juce::FloatVectorOperations::copy (inside.buffer.getWritePointer (0), socket.resolve (ctx), ctx.numSamples);
                    inside.setMono();
                }
                t.graphInput->fedThisBlock = true;
            }
        }
        else if (t.macro != nullptr)
        {
            const float* src = socket.resolve (ctx);
            auto& sig = t.macro->signal;
            if (sig.getNumSamples() < ctx.numSamples)
                continue; // not prepared yet (shouldn't happen) -- the macro just keeps its last value

            // Clamped to the same 0..1 a macro knob covers, so a wired
            // signal can't push an inner parameter outside the range its
            // macro target was set up to sweep.
            float* dst = sig.getWritePointer (0);
            for (int s = 0; s < ctx.numSamples; ++s)
                dst[s] = juce::jlimit (0.0f, 1.0f, src[s]);

            t.macro->value.store (dst[0], std::memory_order_relaxed);
            t.macro->signalActive.store (true, std::memory_order_relaxed);
        }
    }
}

bool SubgraphInputStage::hasSameTargets (const SubgraphNode::Interface& iface) const
{
    if (iface.inputs.size() != targets.size())
        return false;

    for (size_t i = 0; i < targets.size(); ++i)
        if (iface.inputs[i].target.graphInput != targets[i].graphInput
            || iface.inputs[i].target.macro != targets[i].macro)
            return false;

    return true;
}

// ---------------------------------------------------------------------------

SubgraphNode::Interface SubgraphNode::computeInterface (const NodeGraph& innerGraph)
{
    Interface iface;

    std::vector<std::shared_ptr<GraphInputNode>> ins;
    std::vector<std::shared_ptr<GraphOutputNode>> outs;

    for (auto& n : innerGraph.getNodes())
    {
        if (auto gi = std::dynamic_pointer_cast<GraphInputNode> (n))
            ins.push_back (gi);
        else if (auto go = std::dynamic_pointer_cast<GraphOutputNode> (n))
            outs.push_back (go);
    }

    sortByOrderThenId (ins);
    sortByOrderThenId (outs);

    // "graph" is the Subgraph node's own property key in the text format
    // (which definition it uses), so no socket may normalise to it.
    juce::StringArray usedInputKeys { "graph" };
    juce::StringArray usedOutputKeys;

    const auto makeUnique = [] (juce::String name, const juce::String& fallback, juce::StringArray& used)
    {
        name = name.trim();
        if (name.isEmpty())
            name = fallback;

        const auto base = name;
        for (int k = 2; used.contains (normalisePortKey (name)); ++k)
            name = base + " " + juce::String (k);

        used.add (normalisePortKey (name));
        return name;
    };

    for (auto& gi : ins)
    {
        Interface::Input in;
        in.midi = gi->isMidi();
        // A different key for a MIDI input, so switching one between a
        // signal and MIDI rebuilds its socket (dropping a cable that no
        // longer fits) rather than just renaming it.
        in.key = (in.midi ? "midi:" : "in:") + gi->id;
        in.name = makeUnique (gi->portName, in.midi ? "MIDI" : "In", usedInputKeys);
        in.defaultValue = gi->defaultValue.load();
        in.target.graphInput = gi;
        iface.inputs.push_back (std::move (in));
    }

    for (auto& m : innerGraph.getMacros())
    {
        Interface::Input in;
        in.key = "macro:" + m->id;
        in.name = makeUnique (m->name, "Macro", usedInputKeys);
        in.defaultValue = m->value.load();
        in.target.macro = m;
        iface.inputs.push_back (std::move (in));
    }

    for (auto& go : outs)
    {
        Interface::Output out;
        out.key = "out:" + go->id;
        out.name = makeUnique (go->portName, "Out", usedOutputKeys);
        out.node = go;
        iface.outputs.push_back (std::move (out));
    }

    return iface;
}

SubgraphNode::SubgraphNode (juce::String nodeId, juce::String definitionIdToUse, std::shared_ptr<NodeGraph> innerGraph)
    : Node (std::move (nodeId), "Subgraph"),
      definitionId (std::move (definitionIdToUse)),
      inner (std::move (innerGraph))
{
    jassert (inner != nullptr);
    if (inner == nullptr)
        inner = std::make_shared<NodeGraph>();

    buildFromInterface (computeInterface (*inner));
}

void SubgraphNode::buildFromInterface (const Interface& iface)
{
    std::vector<SubgraphInputStage::Target> targets;

    for (auto& in : iface.inputs)
    {
        auto& port = in.midi ? addMidiInput (in.name) : in.target.graphInput != nullptr ? addSignalInput (in.name) : addInput (in.name);
        port.constantValue = in.defaultValue;
        inputKeys.add (in.key);
        targets.push_back (in.target);

        if (in.target.graphInput != nullptr)
            ++numSignalInputs;
    }

    for (auto& out : iface.outputs)
    {
        out.node->input.side = InputPort::sideCalled (out.name); // one called Left passes on the left of a stereo cable
        addOutput (out.name);
        outputKeys.add (out.key);
        outputNodes.push_back (out.node);
    }

    stage = std::make_shared<SubgraphInputStage> (*this, std::move (targets));
}

void SubgraphNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);

    // Also prepared by GraphEngine::rebuild() through
    // NodeGraph::collectRunnableNodes(); doing it here too means a
    // replacement built by syncInterface() is fully usable the moment
    // it's swapped in, before that rebuild has happened.
    if (stage != nullptr)
        stage->prepare (newSampleRate, newMaxBlockSize);
}

void SubgraphNode::process (const BlockContext& ctx)
{
    const int count = juce::jmin ((int) outputNodes.size(), (int) outputs.size());
    const float target = bypassed.load (std::memory_order_relaxed) ? 1.0f : 0.0f;
    const float step = (float) (1.0 / juce::jmax (1.0, getSampleRate() * 0.01)); // 10 ms from one to the other

    // A node that starts out bypassed (a project just opened) is simply bypassed, with no fade.
    if (! playedYet)
    {
        bypassAmount = target;
        playedYet = true;
    }
    float amount = bypassAmount;

    const bool inUse = bypassAmount <= 0.0f && target <= 0.0f; // not bypassed, and not fading
    for (int k = 0; k < count; ++k)
    {
        auto& wetInput = outputNodes[(size_t) k]->input;
        auto& output = *outputs[(size_t) k];
        if (output.buffer.getNumSamples() < ctx.numSamples)
            continue;

        // While it's bypassed, the input in the same position, or silence.
        auto* dryInput = ! inUse && k < numSignalInputs && ! inputs[(size_t) k]->acceptsMidi ? inputs[(size_t) k].get() : nullptr;
        const bool stereo = wetInput.isStereo() || (dryInput != nullptr && dryInput->isStereo());

        for (int side = 0; side < (stereo ? 2 : 1); ++side)
        {
            const float* wet = stereo ? wetInput.resolveSide (ctx, side) : wetInput.resolve (ctx);
            float* out = stereo ? output.sides.getWritePointer (side) : output.buffer.getWritePointer (0);
            if (inUse)
            {
                juce::FloatVectorOperations::copy (out, wet, ctx.numSamples);
                continue;
            }

            const float* dry = dryInput == nullptr ? nullptr : stereo ? dryInput->resolveSide (ctx, side) : dryInput->resolve (ctx);
            amount = bypassAmount;
            for (int s = 0; s < ctx.numSamples; ++s)
            {
                amount = amount < target ? juce::jmin (target, amount + step) : juce::jmax (target, amount - step);
                const float d = dry != nullptr ? dry[s] : 0.0f;
                out[s] = wet[s] + (d - wet[s]) * amount;
            }
        }

        if (stereo)
            output.mixSides (ctx.numSamples);
        else
            output.setMono();
    }

    bypassAmount = count > 0 ? amount : target;
}

Macro* SubgraphNode::getMacroForInput (int index) const
{
    if (! juce::isPositiveAndBelow (index, inputKeys.size()))
        return nullptr;

    const auto& key = inputKeys.getReference (index);
    if (! key.startsWith ("macro:"))
        return nullptr;

    return inner->findMacro (key.substring (6));
}

SubgraphNode::SyncResult SubgraphNode::syncInterface (NodeGraph& parent, const juce::String& nodeId)
{
    auto* old = dynamic_cast<SubgraphNode*> (parent.findNode (nodeId));
    if (old == nullptr)
        return SyncResult::unchanged;

    const auto iface = computeInterface (*old->inner);

    // Same sockets, in the same order, backed by the very same inner
    // objects? Then at most some names changed. Object identity matters,
    // not just keys: a text-mode Save & Apply inside the subgraph rebuilds
    // every inner node under the same ids, and the stage must then point
    // at the new objects, not the discarded ones.
    bool sameShape = old->stage != nullptr
                  && iface.inputs.size() == (size_t) old->inputKeys.size()
                  && iface.outputs.size() == (size_t) old->outputKeys.size();

    for (size_t i = 0; sameShape && i < iface.inputs.size(); ++i)
        sameShape = iface.inputs[i].key == old->inputKeys[(int) i];

    for (size_t k = 0; sameShape && k < iface.outputs.size(); ++k)
        sameShape = iface.outputs[k].key == old->outputKeys[(int) k]
                 && iface.outputs[k].node == old->outputNodes[k];

    if (sameShape)
        sameShape = old->stage->hasSameTargets (iface);

    if (sameShape)
    {
        bool renamed = false;

        for (size_t i = 0; i < iface.inputs.size(); ++i)
        {
            auto& port = *old->inputs[i];
            if (port.name != iface.inputs[i].name)
            {
                port.name = iface.inputs[i].name;
                port.side = InputPort::sideCalled (port.name);
                renamed = true;
            }
        }

        for (size_t k = 0; k < iface.outputs.size(); ++k)
        {
            auto& port = *old->outputs[k];
            if (port.name != iface.outputs[k].name)
            {
                port.name = iface.outputs[k].name;
                iface.outputs[k].node->input.side = InputPort::sideCalled (port.name);
                renamed = true;
            }
        }

        return renamed ? SyncResult::renamed : SyncResult::unchanged;
    }

    swapInto (parent, *old, std::make_shared<SubgraphNode> (old->id, old->definitionId, old->inner));
    return SyncResult::rebuilt;
}

void SubgraphNode::swapInto (NodeGraph& parent, SubgraphNode& oldNode, std::shared_ptr<SubgraphNode> replacement)
{
    auto* old = &oldNode;
    if (replacement->baselineSignature.isEmpty())
        replacement->baselineSignature = old->baselineSignature;
    replacement->editorPosition = old->editorPosition;
    replacement->perNote = old->perNote.load();
    replacement->bypassed = old->bypassed.load();
    replacement->voices = old->voices.load();
    replacement->playing = old->playing;
    replacement->editorWidth = old->editorWidth;
    replacement->editorHeight = old->editorHeight;

    for (int i = 0; i < (int) replacement->inputs.size(); ++i)
    {
        const int j = old->inputKeys.indexOf (replacement->inputKeys[i]);
        if (j >= 0)
            copyPortState (*old->inputs[(size_t) j], *replacement->inputs[(size_t) i]);
    }

    // Fully prepared before anything can reach it -- its output buffers
    // must exist before the first downstream cable is pointed at them.
    replacement->prepare (old->sampleRate, old->maxBlockSize);

    const auto remapCable = [&] (InputPort& in)
    {
        if (in.mode.load() != InputSourceMode::connection || in.sourceNode.load() != old)
            return;

        const int oldIdx = in.sourceOutputIndex.load();
        const int newIdx = juce::isPositiveAndBelow (oldIdx, old->outputKeys.size())
                             ? replacement->outputKeys.indexOf (old->outputKeys[oldIdx])
                             : -1;

        if (newIdx >= 0)
        {
            in.sourceOutputIndex = newIdx;
            in.sourceNode = replacement.get();
        }
        else
        {
            in.mode = InputSourceMode::constant;
            in.sourceNode = nullptr;
            in.sourceOutputIndex = -1;
        }
    };

    for (auto& n : parent.getNodes())
        for (auto& in : n->inputs)
            remapCable (*in);

    for (auto& in : replacement->inputs) // a subgraph feeding itself back (via a Delay) keeps that cable too
        remapCable (*in);

    const auto nodeId = old->id;
    parent.replaceNode (nodeId, replacement);
}

} // namespace gallium
