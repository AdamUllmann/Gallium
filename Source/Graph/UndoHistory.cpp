#include "UndoHistory.h"
#include "NodeTypes.h"
#include "Recordings.h"
#include "Sounds.h"

#include <cmath>
#include <map>
#include <set>

namespace gallium
{

namespace
{
    juce::String toText (const juce::var& v) { return juce::JSON::toString (v, true); }

    void stripMacroValues (juce::var& graphVar)
    {
        if (auto* macros = graphVar.getProperty ("macros", juce::var()).getArray())
            for (auto& m : *macros)
                if (auto* obj = m.getDynamicObject())
                {
                    obj->removeProperty ("value");
                    obj->removeProperty ("byhand");
                    obj->removeProperty ("hostslot");
                }
    }

    juce::String nodeLabel (const juce::var& node)
    {
        // The name its title bar shows: "Audio Out", not "AudioOutput".
        const auto type = node.getProperty ("type", juce::var()).toString();
        if (const auto known = nodeTypeFromIdentifier (type))
            return nodeTypeToString (*known);
        return type.isNotEmpty() ? type : juce::String ("a node");
    }

    juce::String countOf (int n, const juce::String& what)
    {
        return juce::String (n) + " " + what + (n == 1 ? "" : "s");
    }

    std::map<juce::String, juce::var> nodesById (const juce::var& graph)
    {
        std::map<juce::String, juce::var> out;
        if (auto* nodes = graph.getProperty ("nodes", juce::var()).getArray())
            for (auto& n : *nodes)
                out[n.getProperty ("id", juce::var()).toString()] = n;
        return out;
    }

    std::set<juce::String> connectionSet (const juce::var& graph)
    {
        std::set<juce::String> out;
        if (auto* connections = graph.getProperty ("connections", juce::var()).getArray())
            for (auto& c : *connections)
                out.insert (c.getProperty ("from", juce::var()).toString() + ">" + c.getProperty ("to", juce::var()).toString());
        return out;
    }
}

juce::String UndoHistory::signatureOf (const juce::String& snapshot)
{
    auto v = juce::JSON::parse (snapshot);
    auto root = v.getProperty ("root", juce::var());
    stripMacroValues (root);
    return toText (v);
}

void UndoHistory::reset (const juce::String& snapshot)
{
    undoStack.clear();
    redoStack.clear();
    pendingSignature = {};
    current = Step (snapshot);
    currentSignature = signatureOf (snapshot);
}

UndoHistory::Step::Step (const juce::String& snapshot)
    : text (snapshot), recordings (recordings::holdOn (recordings::idsIn (snapshot))), sounds (sounds::holdOn (sounds::idsIn (snapshot)))
{
}

size_t UndoHistory::totalChars (const std::vector<Step>& stack)
{
    size_t n = 0;
    for (auto& s : stack)
        n += (size_t) s.text.length();
    return n;
}

void UndoHistory::push (std::vector<Step>& stack, const Step& step)
{
    stack.push_back (step);
    while (stack.size() > 1 && ((int) stack.size() > maxSteps || totalChars (stack) > maxTotalChars))
        stack.erase (stack.begin());
}

void UndoHistory::commit (const juce::String& snapshot, const juce::String& signature)
{
    push (undoStack, current);
    redoStack.clear();
    current = Step (snapshot);
    currentSignature = signature;
    pendingSignature = {};
}

void UndoHistory::observe (const juce::String& snapshot, bool userClicked, bool settleNow)
{
    if (current.text.isEmpty())
    {
        reset (snapshot); // the first look at this project: nothing to undo yet
        return;
    }

    if (snapshot == current.text)
    {
        pendingSignature = {};
        return;
    }

    const auto signature = signatureOf (snapshot);

    if (signature != currentSignature)
    {
        // A real edit: record it once it has stopped changing.
        if (! settleNow && signature != pendingSignature)
        {
            pendingSignature = signature;
            return;
        }
        commit (snapshot, signature);
        return;
    }

    // Only macro values changed: the user turning a macro knob, or the host
    // automating one.
    if (userClicked)
    {
        commit (snapshot, signature);
    }
    else
    {
        current = Step (snapshot);
        pendingSignature = {};
    }
}

juce::String UndoHistory::undo()
{
    if (undoStack.empty())
        return {};

    auto target = std::move (undoStack.back());
    undoStack.pop_back();
    push (redoStack, current);
    current = std::move (target); // holds on to its recordings until it's restored
    return current.text;
}

juce::String UndoHistory::redo()
{
    if (redoStack.empty())
        return {};

    auto target = std::move (redoStack.back());
    redoStack.pop_back();
    push (undoStack, current);
    current = std::move (target);
    return current.text;
}

void UndoHistory::restored (const juce::String& snapshot)
{
    current = Step (snapshot);
    currentSignature = signatureOf (snapshot);
    pendingSignature = {};
}

juce::String UndoHistory::describeUndo() const
{
    return undoStack.empty() ? juce::String() : describeChange (undoStack.back().text, current.text);
}

juce::String UndoHistory::describeRedo() const
{
    return redoStack.empty() ? juce::String() : describeChange (current.text, redoStack.back().text);
}

namespace
{
    bool isNumber (const juce::var& v) { return v.isDouble() || v.isInt() || v.isInt64() || v.isBool(); }

    /** The same setting, however it was written: 440 and 440.0 match, and so
        do 0.13 and the 0.12999999523 it becomes when held as a float. */
    bool sameValue (const juce::var& a, const juce::var& b)
    {
        if (isNumber (a) && isNumber (b))
            return std::abs ((double) a - (double) b) <= 1.0e-6 * juce::jmax (1.0, std::abs ((double) a));
        return toText (a) == toText (b);
    }

    /** Whether two nodes' settings differ. A setting only one of them writes
        out (a default a saved file left out) doesn't count. */
    bool settingsDiffer (const juce::var& a, const juce::var& b, bool ignoreGraphRef)
    {
        auto* objA = a.getDynamicObject();
        if (objA == nullptr || ! b.isObject())
            return toText (a) != toText (b);

        for (auto& p : objA->getProperties())
        {
            if (ignoreGraphRef && p.name.toString() == "graph")
                continue;
            if (b.hasProperty (p.name) && ! sameValue (p.value, b[p.name]))
                return true;
        }
        return false;
    }

    /** What changed between two versions of one graph, or an empty string if
        nothing did. `ignoreSubgraphRefs`: a Subgraph node switching to a new
        copy of its graph doesn't count -- that's an edit made inside it,
        described from the graph itself. */
    juce::String describeGraphChange (const juce::var& before, const juce::var& after, bool ignoreSubgraphRefs)
    {
        const auto nodesBefore = nodesById (before);
        const auto nodesAfter = nodesById (after);

        // Nodes added or deleted (their cables go with them).
        std::vector<juce::var> added, removed;
        for (auto& [id, n] : nodesAfter)
            if (nodesBefore.count (id) == 0)
                added.push_back (n);
        for (auto& [id, n] : nodesBefore)
            if (nodesAfter.count (id) == 0)
                removed.push_back (n);

        if (! added.empty() && removed.empty())
            return added.size() == 1 ? "Added " + nodeLabel (added.front()) : "Added " + countOf ((int) added.size(), "node");
        if (! removed.empty() && added.empty())
            return removed.size() == 1 ? "Deleted " + nodeLabel (removed.front()) : "Deleted " + countOf ((int) removed.size(), "node");
        if (! added.empty())
            return "Replaced the patch";

        // An Oscillator's warps, whose cables go with them.
        for (auto& [id, a] : nodesAfter)
        {
            const auto now = a["properties"]["warps"], was = nodesBefore.at (id)["properties"]["warps"];
            if (now.size() > was.size()) return "Added a warp to " + nodeLabel (a);
            if (now.size() < was.size()) return "Took a warp off " + nodeLabel (a);
            if (toText (now) != toText (was)) return "Changed the warps of " + nodeLabel (a);
        }

        // Cables.
        const auto cablesBefore = connectionSet (before);
        const auto cablesAfter = connectionSet (after);
        if (cablesBefore != cablesAfter)
        {
            std::vector<juce::String> made, cut;
            for (auto& c : cablesAfter)  if (cablesBefore.count (c) == 0) made.push_back (c);
            for (auto& c : cablesBefore) if (cablesAfter.count (c) == 0) cut.push_back (c);

            const auto label = [&nodesAfter] (const juce::String& end)
            {
                const auto it = nodesAfter.find (end.upToFirstOccurrenceOf (".", false, false));
                return it != nodesAfter.end() ? nodeLabel (it->second) : juce::String ("a node");
            };
            const auto from = [&label] (const juce::String& c) { return label (c.upToFirstOccurrenceOf (">", false, false)); };
            const auto to = [&label] (const juce::String& c) { return label (c.fromFirstOccurrenceOf (">", false, false)); };

            if (made.size() == 1 && cut.empty())
                return "Connected " + from (made.front()) + " to " + to (made.front());
            if (cut.size() == 1 && made.empty())
                return "Disconnected " + from (cut.front()) + " from " + to (cut.front());
            return "Changed cables";
        }

        // Nodes turned on or off.
        const auto isOff = [] (const juce::var& node)
        {
            const auto p = node.getProperty ("properties", juce::var());
            return (bool) p.getProperty ("off", false) || (bool) p.getProperty ("bypass", false);
        };
        std::vector<juce::var> switched;
        for (auto& [id, a] : nodesAfter)
            if (isOff (a) != isOff (nodesBefore.at (id)))
                switched.push_back (a);
        if (! switched.empty())
            return "Turned " + (switched.size() == 1 ? nodeLabel (switched.front()) : countOf ((int) switched.size(), "node")) + (isOff (switched.front()) ? " off" : " on");

        // Settings, positions and sizes of nodes that are in both.
        std::vector<juce::var> changed, moved, resized;
        for (auto& [id, a] : nodesAfter)
        {
            const auto& b = nodesBefore.at (id);
            const bool ignoreGraphRef = ignoreSubgraphRefs && a.getProperty ("type", juce::var()).toString() == "Subgraph";

            if (settingsDiffer (a.getProperty ("properties", juce::var()), b.getProperty ("properties", juce::var()), ignoreGraphRef))
                changed.push_back (a);
            else if (! sameValue (a.getProperty ("x", 0.0), b.getProperty ("x", 0.0))
                     || ! sameValue (a.getProperty ("y", 0.0), b.getProperty ("y", 0.0)))
                moved.push_back (a);
            else if (! sameValue (a.getProperty ("editorwidth", 0.0), b.getProperty ("editorwidth", 0.0))
                     || ! sameValue (a.getProperty ("editorheight", 0.0), b.getProperty ("editorheight", 0.0)))
                resized.push_back (a);
        }

        if (! changed.empty())
            return changed.size() == 1 ? "Changed " + nodeLabel (changed.front()) : "Changed " + countOf ((int) changed.size(), "node");

        // Macros.
        const auto macrosBefore = before.getProperty ("macros", juce::var());
        const auto macrosAfter = after.getProperty ("macros", juce::var());
        if (toText (macrosBefore) != toText (macrosAfter))
        {
            const int countBefore = macrosBefore.isArray() ? macrosBefore.size() : 0;
            const int countAfter = macrosAfter.isArray() ? macrosAfter.size() : 0;
            if (countAfter > countBefore) return "Added a macro";
            if (countAfter < countBefore) return "Deleted a macro";

            // An input linked to a macro, or taken off one.
            const auto extraLink = [] (const juce::var& has, const juce::var& hasNot) -> juce::String
            {
                std::set<juce::String> others;
                const auto key = [] (const juce::var& target) { return target["node"].toString() + "." + target["input"].toString(); };
                const auto targets = has["targets"], otherTargets = hasNot["targets"];
                for (int i = 0; i < otherTargets.size(); ++i)
                    others.insert (key (otherTargets[i]));
                for (int i = 0; i < targets.size(); ++i)
                    if (others.count (key (targets[i])) == 0)
                        return targets[i]["input"].toString();
                return {};
            };
            for (int i = 0; i < countAfter; ++i)
                if (const auto input = extraLink (macrosAfter[i], macrosBefore[i]); input.isNotEmpty())
                    return "Linked " + input + " to " + macrosAfter[i]["name"].toString();
            for (int i = 0; i < countAfter; ++i)
                if (const auto input = extraLink (macrosBefore[i], macrosAfter[i]); input.isNotEmpty())
                    return "Took " + input + " off " + macrosAfter[i]["name"].toString();

            for (int i = 0; i < countAfter; ++i)
            {
                auto a = macrosAfter[i], b = macrosBefore[i];
                if (a.getProperty ("value", juce::var()) != b.getProperty ("value", juce::var()))
                    return "Turned " + a.getProperty ("name", "a macro").toString();
            }
            return "Changed a macro";
        }

        if (! moved.empty())
            return moved.size() == 1 ? "Moved " + nodeLabel (moved.front()) : "Moved " + countOf ((int) moved.size(), "node");
        if (! resized.empty())
            return "Resized " + nodeLabel (resized.front());

        if (toText (before.getProperty ("voiceboxes", juce::var())) != toText (after.getProperty ("voiceboxes", juce::var())))
            return "Changed a voice box";

        return {};
    }
}

juce::String UndoHistory::describeChange (const juce::String& beforeText, const juce::String& afterText)
{
    const auto before = juce::JSON::parse (beforeText);
    const auto after = juce::JSON::parse (afterText);
    const auto rootBefore = before.getProperty ("root", juce::var());
    const auto rootAfter = after.getProperty ("root", juce::var());

    // A whole different patch: New, Load, or the patch browser.
    if (before.getProperty ("name", juce::var()) != after.getProperty ("name", juce::var()))
    {
        const auto nodes = rootAfter.getProperty ("nodes", juce::var());
        if (nodes.isArray() && nodes.size() == 1 && nodes[0].getProperty ("type", juce::var()).toString() == "AudioOutput")
            return "New project";
        return "Loaded " + after.getProperty ("name", "a patch").toString();
    }

    if (auto d = describeGraphChange (rootBefore, rootAfter, true); d.isNotEmpty())
        return d;

    // An edit inside a subgraph: say what, and in which graph. A graph
    // edited for the first time is a new copy, compared with the one it
    // was made from.
    const auto graphsBefore = before.getProperty ("graphs", juce::var());
    if (auto* graphsAfter = after.getProperty ("graphs", juce::var()).getDynamicObject())
    {
        for (auto& g : graphsAfter->getProperties())
        {
            auto old = graphsBefore.getProperty (g.name, juce::var());
            if (old.isVoid())
                old = graphsBefore.getProperty (juce::Identifier (g.value.getProperty ("derivedfrom", "-").toString()), juce::var());
            if (old.isVoid() || toText (old) == toText (g.value))
                continue;

            if (auto d = describeGraphChange (old, g.value, true); d.isNotEmpty())
                return d + " in " + g.value.getProperty ("name", "a subgraph").toString();
        }
    }

    if (auto d = describeGraphChange (rootBefore, rootAfter, false); d.isNotEmpty())
        return d;

    if (toText (before.getProperty ("graphs", juce::var())) != toText (after.getProperty ("graphs", juce::var())))
        return "Edited a subgraph";

    return "Edited the patch";
}

} // namespace gallium
