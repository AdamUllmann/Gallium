#include "GraphState.h"
#include "Arrange.h"
#include "MidiMigration.h"

namespace gallium
{

namespace
{
    bool isNumericVar (const juce::var& v) noexcept
    {
        return v.isDouble() || v.isInt() || v.isInt64();
    }
}

juce::String serializeGraphState (const NodeGraph& graph)
{
    return juce::JSON::toString (graphStateToVar (graph));
}

juce::String computeGraphSignature (const NodeGraph& graph)
{
    auto v = graphStateToVar (graph);

    if (auto* macrosArray = v.getProperty ("macros", juce::var()).getArray())
        for (auto& m : *macrosArray)
            if (auto* obj = m.getDynamicObject())
            {
                obj->removeProperty ("value");
                obj->removeProperty ("byhand");
                obj->removeProperty ("hostslot");
            }

    return juce::JSON::toString (v, true);
}

juce::var graphStateToVar (const NodeGraph& graph)
{
    // A fresh object tree every call (serializeGraphToVar() builds new
    // DynamicObjects), so overlaying extra fields on it below can't leak
    // into anything else.
    juce::var parsed = serializeGraphToVar (graph);
    jassert (parsed.isObject());

    if (auto* nodesArray = parsed.getProperty ("nodes", juce::var()).getArray())
    {
        for (auto& nodeVar : *nodesArray)
        {
            auto* obj = nodeVar.getDynamicObject();
            if (obj == nullptr)
                continue;

            const juce::String id = nodeVar.getProperty ("id", juce::var()).toString();
            auto* node = graph.findNode (id);
            if (node == nullptr)
                continue; // shouldn't happen -- every id here came from serializing this same graph

            obj->setProperty ("x", (double) node->editorPosition.x);
            obj->setProperty ("y", (double) node->editorPosition.y);

            // Only written when actually customized -- most node types
            // never set these at all; see Node::editorWidth's own comment.
            if (node->editorWidth > 0.0f)
                obj->setProperty ("editorwidth", (double) node->editorWidth);
            if (node->editorHeight > 0.0f)
                obj->setProperty ("editorheight", (double) node->editorHeight);
        }
    }

    // Same overlay, for each macro's own hostSlot -- see Macro::hostSlot's
    // own comment for why this belongs here (plugin state specifically)
    // rather than in serializeGraphToText()'s own, portable macro schema:
    // which host parameter a macro currently automates is tied to this
    // specific plugin instance's own automation lanes, not something a
    // copy-pasted patch should carry into a different instance that may
    // already have its own macros sitting in those same slots.
    if (auto* macrosArray = parsed.getProperty ("macros", juce::var()).getArray())
    {
        for (auto& macroVar : *macrosArray)
        {
            auto* obj = macroVar.getDynamicObject();
            if (obj == nullptr)
                continue;

            const juce::String id = macroVar.getProperty ("id", juce::var()).toString();
            auto* macro = graph.findMacro (id);
            if (macro == nullptr)
                continue; // shouldn't happen -- every id here came from serializing this same graph

            if (macro->hostSlot >= 0)
                obj->setProperty ("hostslot", macro->hostSlot);
        }
    }

    return parsed;
}

ParsedGraphResult parseGraphState (const juce::String& text, const GraphParseContext& context)
{
    juce::var parsed;
    const auto jsonResult = juce::JSON::parse (text, parsed);

    if (! jsonResult.wasOk())
    {
        ParsedGraphResult result;
        result.error = "Couldn't parse as JSON: " + jsonResult.getErrorMessage();
        return result;
    }

    return parseGraphStateVar (parsed, context);
}

ParsedGraphResult parseGraphStateVar (const juce::var& parsed, const GraphParseContext& context)
{
    // Structural parse (nodes/connections/macros) plus a fallback layout
    // for anything this format's own position fields, below, don't end up
    // covering -- exactly parseGraphFromText()'s own contract, reused
    // rather than reimplemented. If this fails, there's no graph to layer
    // position data onto, so the caller's ParsedGraphResult is already
    // the right thing to return as-is.
    auto result = parseGraphFromVar (parsed, context, true);
    if (! result.success)
        return result;

    // Shouldn't happen -- parseGraphFromText() above already parsed this
    // exact text as JSON successfully. Nothing more to overlay if it
    // somehow isn't an object; the structural result from above still
    // stands, just without position data (falls back to parseGraphFromText()'s
    // own layout).
    if (! parsed.isObject())
        return result;

    if (auto* nodesArray = parsed.getProperty ("nodes", juce::var()).getArray())
    {
        for (auto& nodeVar : *nodesArray)
        {
            const juce::String id = nodeVar.getProperty ("id", juce::var()).toString();
            auto* node = result.graph->findNode (id);
            if (node == nullptr)
                continue;

            const auto xVar = nodeVar.getProperty ("x", juce::var());
            const auto yVar = nodeVar.getProperty ("y", juce::var());
            if (isNumericVar (xVar) && isNumericVar (yVar))
                node->editorPosition = { (float) (double) xVar, (float) (double) yVar };

            const auto wVar = nodeVar.getProperty ("editorwidth", juce::var());
            const auto hVar = nodeVar.getProperty ("editorheight", juce::var());
            if (isNumericVar (wVar) && isNumericVar (hVar))
            {
                node->editorWidth = (float) (double) wVar;
                node->editorHeight = (float) (double) hVar;
            }
        }
    }

    // Same overlay, for each macro's own hostSlot -- see
    // serializeGraphState()'s own comment. A missing or non-numeric
    // "hostslot" simply leaves that macro at its parseGraphFromText()-
    // assigned default (-1, since the structural format doesn't carry
    // this field at all) -- MacroParameterPool::reconcileSlots(), called
    // by every caller of parseGraphState() right after, is what assigns
    // a fresh slot to any macro that still needs one at that point,
    // including one whose saved slot here turns out to collide with
    // another macro's (reconcileSlots() resolves that the same way it
    // resolves any other missing-slot case, not something this function
    // needs to detect itself).
    if (auto* macrosArray = parsed.getProperty ("macros", juce::var()).getArray())
    {
        for (auto& macroVar : *macrosArray)
        {
            const juce::String id = macroVar.getProperty ("id", juce::var()).toString();
            auto* macro = result.graph->findMacro (id);
            if (macro == nullptr)
                continue;

            const auto slotVar = macroVar.getProperty ("hostslot", juce::var());
            if (isNumericVar (slotVar))
                macro->hostSlot = (int) (double) slotVar;
        }
    }

    // A MIDI In added to bring an older patch up to date has no saved
    // position: put it beside the nodes it feeds, now theirs are known.
    if (result.addedMidiInId.isNotEmpty())
        placeMidiInBesideListeners (*result.graph, result.addedMidiInId);

    keepOnCanvas (*result.graph);
    return result;
}

} // namespace gallium
