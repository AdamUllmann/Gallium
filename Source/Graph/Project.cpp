#include "Project.h"
#include "Arrange.h"
#include "GraphState.h"
#include "PackLibrary.h"
#include "Recordings.h"
#include "Sounds.h"
#include "CanvasGeometry.h"
#include "TempoSync.h"
#include "../Nodes/GraphIONodes.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/SamplerNode.h"
#include "../Nodes/SubgraphNode.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>

namespace gallium
{

#ifndef GALLIUM_VERSION
 #define GALLIUM_VERSION "unknown"
#endif

namespace
{
    // The newest version of the file format this Gallium can read, and the
    // newest it writes. Raise it when a file uses anything an older Gallium
    // would misread or silently drop, so that older versions refuse it
    // instead (see docs/dev/COMPATIBILITY.md); files from every earlier
    // version must keep loading.
    // 3: a Subgraph node's "bypass"
    // 4: a Sampler's built-in "sample", Volume and "playonload"; Comment nodes
    // 5: a "notelength" that isn't straight, triplet or dotted (5/16), which
    //    older versions' editors change to the nearest that is; a Sampler's
    //    "packsample"; "restrike" on a voice box or a Subgraph that plays
    //    per note; the built-in samples Grand Piano Loud and Soft;
    //    Arpeggiator nodes
    // 6: Shaper nodes
    // 7: Audio to MIDI nodes
    // 8: a Sampler's recordings (what's wired into its Left and Right, with
    //    "beats" and "take", or "recording"), its "root"; "recordings"
    // 9: an Oscillator's Phase (its FM), and its Start Phase, which was
    //    called Phase before this
    // 10: a Sampler's "file" (or "recording") is the name of a file in the
    //    Sounds folder or beside the patch (Sounds.h), not a full path;
    //    "sounds" in a host's project; an Oscillator's wavetable; how many
    //    "voices" Poly has; a graph's "latency"; an Oscillator's Unison
    //    and "fullrange"; the Stereo output of a Sampler and of an Audio In; a
    //    Range's "zerotoone"; any node's "off"; an Oscillator's "warps" and "sockets"
    constexpr int projectFormatVersion = Project::formatVersion;
    static_assert (projectFormatVersion >= newSocketNamesVersion);

    /** Whether a node uses anything from version 10, first written by 0.1.5. */
    bool needsVersion10 (const juce::var& node)
    {
        const auto p = node.getProperty ("properties", juce::var());
        const auto type = node.getProperty ("type", juce::var()).toString();
        for (const auto* key : { "table", "packtable", "wtposition", "wtblend", "off" })
            if (p.hasProperty (key))
                return true;
        if (type.equalsIgnoreCase ("Range") && p.hasProperty ("zerotoone"))
            return true;
        if (type.equalsIgnoreCase ("Oscillator"))
            for (const auto* key : { "unison", "spacing", "stack", "spread", "width", "blend", "wtspread", "phasespread", "fullrange", "warps", "sockets" })
                if (p.hasProperty (key))
                    return true;
        if (p.hasProperty ("voices") && ! type.equalsIgnoreCase ("Subgraph")) // a per-note one has always had them
            return true;
        const auto recording = p.getProperty ("recording", juce::var()).toString();
        return type.equalsIgnoreCase ("Sampler")
            && (sounds::isNewInFiles (p.getProperty ("file", juce::var()).toString())
                || sounds::Reference::fromString (p.getProperty ("packsample", juce::var()).toString(), true).id.isNotEmpty()
                || (recording.isNotEmpty() && ! recordings::isId (recording)));
    }

    /** Whether a graph has something in one of these sockets of an Oscillator ("Phase"). */
    bool usesSocket (const juce::var& graph, std::initializer_list<const char*> names)
    {
        const auto each = [] (const juce::var& list, auto&& fn)
        {
            if (const auto* items = list.getArray())
                for (const auto& item : *items)
                    fn (item);
        };

        juce::StringArray sockets; // "osc.Phase"
        each (graph.getProperty ("nodes", juce::var()), [&] (const juce::var& node)
        {
            if (node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Oscillator"))
                for (const auto* name : names)
                    sockets.add (node.getProperty ("id", juce::var()).toString() + "." + name);
        });

        bool used = false;
        each (graph.getProperty ("connections", juce::var()), [&] (const juce::var& cable)
        {
            used = used || sockets.contains (cable.getProperty ("to", juce::var()).toString(), true);
        });
        each (graph.getProperty ("macros", juce::var()), [&] (const juce::var& macro)
        {
            each (macro.getProperty ("targets", juce::var()), [&] (const juce::var& target)
            {
                used = used || sockets.contains (target.getProperty ("node", juce::var()).toString() + "."
                                                 + target.getProperty ("input", juce::var()).toString(), true);
            });
        });
        return used;
    }

    /** Whether a cable comes out of a Sampler's or an Audio In's Stereo. */
    bool usesStereoOutput (const juce::var& graph)
    {
        juce::StringArray outputs;
        if (const auto* nodes = graph.getProperty ("nodes", juce::var()).getArray())
            for (const auto& node : *nodes)
                if (const auto type = node.getProperty ("type", juce::var()).toString(); type.equalsIgnoreCase ("Sampler") || type.equalsIgnoreCase ("AudioInput"))
                    outputs.add (node.getProperty ("id", juce::var()).toString() + ".Stereo");
        const auto* cables = graph.getProperty ("connections", juce::var()).getArray();
        return cables != nullptr && std::any_of (cables->begin(), cables->end(), [&outputs] (const juce::var& cable)
        {
            return outputs.contains (cable.getProperty ("from", juce::var()).toString(), true);
        });
    }

    /** Whether a graph uses either of an Oscillator's sockets that got their names in version 9. */
    bool needsVersion9 (const juce::var& graph)
    {
        const auto* nodes = graph.getProperty ("nodes", juce::var()).getArray();
        return usesSocket (graph, { "Phase", "FM", "Phase (FM)", "Start Phase" })
            || (nodes != nullptr && std::any_of (nodes->begin(), nodes->end(), [] (const juce::var& node)
        {
            return node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Oscillator")
                && node.getProperty ("properties", juce::var()).hasProperty ("startphase");
        }));
    }

    /** Whether a graph uses anything from version 8, first written by 0.1.4. */
    bool needsVersion8 (const juce::var& graph)
    {
        const auto* nodes = graph.getProperty ("nodes", juce::var()).getArray();
        return nodes != nullptr && std::any_of (nodes->begin(), nodes->end(), [] (const juce::var& node)
        {
            const auto p = node.getProperty ("properties", juce::var());
            return node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Sampler")
                && (p.hasProperty ("root") || p.hasProperty ("beats") || p.hasProperty ("take") || p.hasProperty ("recording"));
        });
    }

    /** Whether a node uses anything from version 7, first written by 0.1.4. */
    bool needsVersion7 (const juce::var& node)
    {
        return node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("AudioToMidi");
    }

    /** ...or from version 6, 0.1.3's. */
    bool needsVersion6 (const juce::var& node)
    {
        return node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Shaper");
    }

    /** ...or from version 5, 0.1.2's. */
    bool needsVersion5 (const juce::var& node)
    {
        const auto p = node.getProperty ("properties", juce::var());
        return node.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Arpeggiator")
            || p.hasProperty ("packsample")
            || p.getProperty ("sample", juce::var()).toString().startsWith ("Grand Piano ")
            || (bool) p.getProperty ("restrike", false)
            || (p.hasProperty ("notelength") && TempoSync::isOwnLength ((double) p.getProperty ("notelength", 1.0)));
    }

    /** The version to write for a graph, and the ones it uses: the oldest
        that can hold them, so an older Gallium still opens whatever it can. */
    int versionFor (const juce::var& graph, const juce::DynamicObject* otherGraphs = nullptr)
    {
        const auto neededBy = [] (const juce::var& g)
        {
            const auto any = [&g] (const char* list, auto&& needs)
            {
                const auto* items = g.getProperty (list, juce::var()).getArray();
                return items != nullptr && std::any_of (items->begin(), items->end(), needs);
            };
            return any ("nodes", needsVersion10) || usesSocket (g, { "WT Position", "WT Blend", "Spread", "Width", "Blend", "WT Spread", "Phase Spread", "Warp 1", "Warp 2", "Warp 3", "Warp 4" })
                       || usesStereoOutput (g) || g.hasProperty ("latency") ? 10
                 : needsVersion9 (g) ? 9
                 : needsVersion8 (g) ? 8
                 : any ("nodes", needsVersion7) ? 7
                 : any ("nodes", needsVersion6) ? 6
                 : any ("nodes", needsVersion5)
                       || any ("voiceboxes", [] (const juce::var& box) { return (bool) box.getProperty ("restrike", false); }) ? 5
                 : 4;
        };

        int version = neededBy (graph);
        if (otherGraphs != nullptr)
            for (const auto& g : otherGraphs->getProperties())
                version = juce::jmax (version, neededBy (g.value));
        return version;
    }

    // Stamped next to "version" on every save: which Gallium wrote the file,
    // for messages and for working out where a file came from. Never read
    // to decide anything.
    const juce::String savedBy = juce::String ("Gallium ") + GALLIUM_VERSION;

    /** Says which Gallium wrote it, and how wide its nodes are: a patch that
        doesn't say was laid out for narrower ones (makeRoomForWidths()). */
    void stamp (juce::DynamicObject& file)
    {
        file.setProperty ("savedby", savedBy);
        file.setProperty ("nodewidth", (int) standardNodeWidth);
    }

    /** A file from a newer Gallium than this one: say so, rather than half-load it. */
    bool isFromNewerVersion (const juce::var& v, juce::String& error)
    {
        const int version = (int) v.getProperty ("version", 0);
        if (version <= projectFormatVersion)
            return false;

        const auto writer = v.getProperty ("savedby", juce::var()).toString();
        error = "This was made with a newer version of Gallium"
                + (writer.isNotEmpty() ? " (" + writer + ")" : juce::String())
                + ", which saves in a format this one (" + savedBy + ") can't read. Update Gallium to open it.";
        return true;
    }

    /** Works out the versions in a project again: what's in it has changed. */
    void updateVersions (juce::var& bundle)
    {
        const auto graphs = bundle.getProperty ("graphs", juce::var());
        if (auto* all = graphs.getDynamicObject())
            for (const auto& g : all->getProperties())
                if (auto* graph = g.value.getDynamicObject())
                    graph->setProperty ("version", versionFor (g.value));
        bundle.getDynamicObject()->setProperty ("version", versionFor (bundle.getProperty ("root", juce::var()), graphs.getDynamicObject()));
    }

    /** A patch file's text. Its sounds are files of their own (sounds::prepareForFile()), except any that couldn't be. */
    juce::String fileText (const juce::var& file)
    {
        return sounds::addTo (recordings::toText (file), sounds::Carry::everything);
    }

    juce::var deepCopy (const juce::var& v)
    {
        return juce::JSON::parse (juce::JSON::toString (v, true));
    }

    /** Calls fn(graphId) for every Subgraph node in a graph's JSON, and replaces its "graph" property with whatever fn returns. */
    void rewriteSubgraphRefs (juce::var& content, const std::function<juce::String (const juce::String&)>& fn)
    {
        auto* nodesArray = content.getProperty ("nodes", juce::var()).getArray();
        if (nodesArray == nullptr)
            return;

        for (auto& nodeVar : *nodesArray)
        {
            if (! nodeVar.getProperty ("type", juce::var()).toString().equalsIgnoreCase ("Subgraph"))
                continue;

            if (auto* props = nodeVar.getProperty ("properties", juce::var()).getDynamicObject())
                props->setProperty ("graph", fn (props->getProperty ("graph").toString()));
        }
    }

    juce::StringArray subgraphRefsIn (const juce::var& content)
    {
        juce::StringArray refs;
        auto copy = content; // rewriteSubgraphRefs() mutates; returning the same id makes this a pure read
        rewriteSubgraphRefs (copy, [&refs] (const juce::String& id) { refs.addIfNotAlreadyThere (id); return id; });
        return refs;
    }

    GraphDefinition definitionFromVar (const juce::String& id, const juce::var& v)
    {
        GraphDefinition def;
        def.id = id;
        def.name = v.getProperty ("name", id).toString();
        def.draft = (bool) v.getProperty ("draft", false);
        def.derivedFrom = v.getProperty ("derivedfrom", juce::var()).toString();
        def.content = v;
        return def;
    }

    bool parseJsonFile (const juce::File& f, juce::var& out, juce::String& error)
    {
        if (! f.existsAsFile())
        {
            error = "Missing file \"" + f.getFullPathName() + "\".";
            return false;
        }

        const auto result = juce::JSON::parse (f.loadFileAsString(), out);
        if (! result.wasOk() || ! out.isObject())
        {
            error = "\"" + f.getFileName() + "\" isn't valid JSON: " + result.getErrorMessage();
            return false;
        }
        return true;
    }

    /** For a lone graph file: pulls in every graph it uses (transitively) from <id>.json files next to it. */
    void loadSiblingGraphs (const juce::var& content, const juce::File& dir, GraphLibrary& library)
    {
        juce::StringArray pending = subgraphRefsIn (content);

        while (! pending.isEmpty())
        {
            const auto id = pending[0];
            pending.remove (0);

            if (library.find (id) != nullptr || dir == juce::File())
                continue;

            juce::var gv;
            juce::String ignored;
            if (! parseJsonFile (dir.getChildFile (id + ".json"), gv, ignored))
                continue; // reported clearly later, by instantiateSubgraph(), as "uses graph X, which isn't in this project"

            useNewSocketNames (gv);
            if (! gv.hasProperty ("nodewidth"))
                makeRoomForWidths (gv);
            library.add (definitionFromVar (id, gv));
            for (auto& ref : subgraphRefsIn (gv))
                pending.addIfNotAlreadyThere (ref);
        }
    }

    juce::var withMeta (juce::var graphVar, const juce::String& id, const juce::String& name)
    {
        if (auto* obj = graphVar.getDynamicObject())
        {
            // Re-inserted at the front for readability: id/name before the node list.
            juce::DynamicObject::Ptr ordered = new juce::DynamicObject();
            ordered->setProperty ("id", id);
            ordered->setProperty ("name", name);
            for (auto& p : obj->getProperties())
                ordered->setProperty (p.name, p.value);
            return juce::var (ordered.get());
        }
        return graphVar;
    }
}

Project::Project (NodeGraph& rootGraph) : root (rootGraph) {}

GraphParseContext Project::makeParseContext() const
{
    GraphParseContext ctx;
    ctx.library = &library;
    return ctx;
}

template <typename Fn>
void Project::forEachSubgraphNode (const NodeGraph& graph, Fn&& fn) const
{
    for (auto& n : graph.getNodes())
    {
        if (auto* sub = dynamic_cast<SubgraphNode*> (n.get()))
        {
            fn (*sub);
            forEachSubgraphNode (sub->getInnerGraph(), fn);
        }
    }
}

// -- Navigation ---------------------------------------------------------------

NodeGraph* Project::resolve (const GraphPath& path) const
{
    auto* g = &root;
    for (auto& id : path)
    {
        auto* sub = dynamic_cast<SubgraphNode*> (g->findNode (id));
        if (sub == nullptr)
            return nullptr;
        g = &sub->getInnerGraph();
    }
    return g;
}

SubgraphNode* Project::resolveNode (const GraphPath& path) const
{
    if (path.isEmpty())
        return nullptr;

    GraphPath parentPath (path);
    parentPath.remove (parentPath.size() - 1);

    auto* parent = resolve (parentPath);
    return parent != nullptr ? dynamic_cast<SubgraphNode*> (parent->findNode (path[path.size() - 1])) : nullptr;
}

GraphPath Project::truncateToValid (const GraphPath& path) const
{
    GraphPath valid;
    for (auto& id : path)
    {
        GraphPath next (valid);
        next.add (id);
        if (resolve (next) == nullptr)
            break;
        valid = next;
    }
    return valid;
}

juce::String Project::getDisplayName (const GraphPath& path) const
{
    if (path.isEmpty())
        return rootName;

    if (auto* node = resolveNode (path))
        if (auto* def = library.find (node->getDefinitionId()))
            return def->name;

    return "(missing graph)";
}

Project::Status Project::getStatus (const GraphPath& path) const
{
    if (path.isEmpty())
        return Status::root;

    auto* node = resolveNode (path);
    const auto* def = node != nullptr ? library.find (node->getDefinitionId()) : nullptr;

    if (def == nullptr)
        return Status::missing;
    if (! def->draft)
        return Status::saved;
    return def->derivedFrom.isNotEmpty() ? Status::modified : Status::unsaved;
}

float Project::getMacroDefault (const SubgraphNode& node, int inputIndex) const
{
    const auto* def = library.find (node.getDefinitionId());
    const auto* macro = node.getMacroForInput (inputIndex);
    if (def != nullptr && macro != nullptr)
        if (auto* macros = def->content.getProperty ("macros", juce::var()).getArray())
            for (auto& m : *macros)
                if (m.getProperty ("id", juce::var()).toString() == macro->id)
                    return juce::jlimit (0.0f, 1.0f, (float) (double) m.getProperty ("value", 0.5));
    return 0.5f;
}

int Project::countInstances (const juce::String& definitionId) const
{
    int count = 0;
    forEachSubgraphNode (root, [&] (SubgraphNode& s) { if (s.getDefinitionId() == definitionId) ++count; });
    return count;
}

// -- Creating subgraphs ---------------------------------------------------------

std::shared_ptr<SubgraphNode> Project::addNewGraphNode (NodeGraph& parent, const juce::String& graphName,
                                                         juce::Point<float> position, juce::String& error)
{
    // A pass-through to start from: In -> Out, so the new node is useful
    // (and audible) the moment it's placed, and its two sockets show
    // where the boundary nodes live.
    NodeGraph content;
    auto in = std::make_shared<GraphInputNode> ("graph-input-1");
    // Near the top-left of where a freshly opened canvas looks (its view
    // starts with canvasWorldCenter at its own top-left corner).
    in->editorPosition = { canvasWorldCenter + 60.0f, canvasWorldCenter + 80.0f };
    auto out = std::make_shared<GraphOutputNode> ("graph-output-1");
    out->editorPosition = { canvasWorldCenter + 380.0f, canvasWorldCenter + 80.0f };
    content.addNode (in);
    content.addNode (out);
    content.connect (in->id, 0, out->id, 0);

    GraphDefinition def;
    def.name = graphName.trim().isEmpty() ? juce::String ("New Graph") : graphName.trim();
    def.id = library.makeUniqueId (def.name);
    def.draft = true;
    def.content = graphStateToVar (content);
    const auto defId = def.id;
    library.add (std::move (def));

    auto node = addLinkedNode (parent, defId, position, error);
    if (node == nullptr)
        library.remove (defId);
    return node;
}

std::shared_ptr<SubgraphNode> Project::addLinkedNode (NodeGraph& parent, const juce::String& definitionId,
                                                       juce::Point<float> position, juce::String& error)
{
    auto node = instantiateSubgraph (parent.generateUniqueId ("subgraph"), definitionId, makeParseContext(), error);
    if (node == nullptr)
        return nullptr;

    node->editorPosition = position;
    parent.addNode (node);
    return node;
}

juce::String Project::definitionForCopy (const juce::String& definitionId)
{
    const auto* def = library.find (definitionId);
    if (def == nullptr || ! def->draft)
        return definitionId;

    syncDrafts();

    std::function<juce::String (const juce::String&)> cloneDraft = [&] (const juce::String& id) -> juce::String
    {
        const auto* src = library.find (id);
        if (src == nullptr || ! src->draft)
            return id; // saved graphs stay linked in the copy too

        GraphDefinition copy;
        copy.name = src->name;
        copy.draft = true;
        copy.derivedFrom = src->derivedFrom;
        copy.content = deepCopy (src->content);
        copy.id = library.makeUniqueId (src->name);

        rewriteSubgraphRefs (copy.content, cloneDraft);

        const auto newId = copy.id;
        library.add (std::move (copy));
        return newId;
    };

    return cloneDraft (definitionId);
}

// -- Edits ----------------------------------------------------------------------

Project::EditCheck Project::detectEdits (const GraphPath& path)
{
    EditCheck check;

    for (int depth = path.size(); depth >= 1; --depth)
    {
        GraphPath parentPath;
        for (int i = 0; i < depth - 1; ++i)
            parentPath.add (path[i]);

        auto* parent = resolve (parentPath);
        if (parent == nullptr)
            continue;

        const auto nodeId = path[depth - 1];
        auto* node = dynamic_cast<SubgraphNode*> (parent->findNode (nodeId));
        if (node == nullptr)
            continue;

        if (const auto* def = library.find (node->getDefinitionId()); def != nullptr && ! def->draft)
        {
            if (computeGraphSignature (node->getInnerGraph()) != node->baselineSignature)
            {
                // Fork: this instance gets its own draft, carrying the
                // edits; every other instance stays linked to `def`.
                GraphDefinition draft;
                draft.name = def->name;
                draft.draft = true;
                draft.derivedFrom = def->id;
                draft.id = library.makeUniqueId (def->name + " edit");
                draft.content = graphStateToVar (node->getInnerGraph());
                node->setDefinitionId (draft.id);
                library.add (std::move (draft));
                check.forked = true;
            }
        }

        switch (SubgraphNode::syncInterface (*parent, nodeId))
        {
            case SubgraphNode::SyncResult::rebuilt:   check.rebuilt = true; break;
            case SubgraphNode::SyncResult::renamed:   check.renamed = true; break;
            case SubgraphNode::SyncResult::unchanged: break;
        }
    }

    return check;
}

bool Project::saveAsNewGraph (const GraphPath& path, const juce::String& newName, juce::String& error)
{
    auto* node = resolveNode (path);
    if (node == nullptr)
    {
        error = "The top-level graph is saved with Save project. Save graph is for subgraphs.";
        return false;
    }

    const auto name = newName.trim();
    if (name.isEmpty())
    {
        error = "Give the graph a name.";
        return false;
    }

    if (library.isSavedNameTaken (name))
    {
        error = "There's already a saved graph called \"" + name + "\". A saved graph never changes, so edits are saved under a new name. Pick a different one.";
        return false;
    }

    juce::StringArray unsavedInside;
    forEachSubgraphNode (node->getInnerGraph(), [&] (SubgraphNode& s)
    {
        const auto* d = library.find (s.getDefinitionId());
        if (d == nullptr || d->draft)
            unsavedInside.addIfNotAlreadyThere (d != nullptr ? d->name : s.getDefinitionId());
    });

    if (! unsavedInside.isEmpty())
    {
        error = "It contains subgraphs that aren't saved yet: " + unsavedInside.joinIntoString (", ")
              + ". Save (or revert) those first: a saved graph can only contain saved graphs.";
        return false;
    }

    const auto oldId = node->getDefinitionId();
    const auto* oldDef = library.find (oldId);
    const bool oldWasDraft = oldDef != nullptr && oldDef->draft;

    GraphDefinition def;
    def.name = name;
    def.id = library.makeUniqueId (name);
    def.draft = false;
    def.content = graphStateToVar (node->getInnerGraph());
    // Lineage, for "use this graph everywhere the original was used".
    if (oldDef != nullptr)
        def.derivedFrom = oldDef->draft ? oldDef->derivedFrom : oldDef->id;
    const auto newId = def.id;
    library.add (std::move (def));

    node->setDefinitionId (newId);
    node->baselineSignature = computeGraphSignature (node->getInnerGraph());

    if (oldWasDraft)
        library.remove (oldId);

    return true;
}

bool Project::revertToSaved (const GraphPath& path, juce::String& error)
{
    auto* node = resolveNode (path);
    const auto* def = node != nullptr ? library.find (node->getDefinitionId()) : nullptr;

    if (def == nullptr || ! def->draft || def->derivedFrom.isEmpty())
    {
        error = "This graph isn't a modified copy of a saved graph, so there's nothing to revert to.";
        return false;
    }

    if (library.find (def->derivedFrom) == nullptr)
    {
        error = "The saved graph it was copied from is no longer in this project.";
        return false;
    }

    GraphPath parentPath (path);
    parentPath.remove (parentPath.size() - 1);
    auto* parent = resolve (parentPath);
    if (parent == nullptr)
        return false;

    auto fresh = instantiateSubgraph (node->id, def->derivedFrom, makeParseContext(), error);
    if (fresh == nullptr)
        return false;

    SubgraphNode::swapInto (*parent, *node, fresh);
    removeOrphanedDrafts();
    return true;
}

int Project::replaceEverywhere (const juce::String& fromId, const juce::String& toId, int& skipped, juce::String& error)
{
    skipped = 0;
    const auto* to = library.find (toId);
    if (to == nullptr || to->draft || library.find (fromId) == nullptr || fromId == toId)
    {
        error = "Pick two different saved graphs.";
        return 0;
    }

    // Collect first, swap after: swapping replaces node objects mid-walk otherwise.
    std::vector<std::pair<NodeGraph*, juce::String>> targets;

    std::function<void (NodeGraph&, bool)> walk = [&] (NodeGraph& g, bool insideSaved)
    {
        for (auto& n : g.getNodes())
        {
            auto* sub = dynamic_cast<SubgraphNode*> (n.get());
            if (sub == nullptr)
                continue;

            if (sub->getDefinitionId() == fromId)
            {
                if (insideSaved)
                    ++skipped;
                else
                    targets.push_back ({ &g, sub->id });
            }

            const auto* d = library.find (sub->getDefinitionId());
            walk (sub->getInnerGraph(), insideSaved || (d != nullptr && ! d->draft));
        }
    };
    walk (root, false);

    int replaced = 0;
    for (auto& [graph, nodeId] : targets)
    {
        auto* old = dynamic_cast<SubgraphNode*> (graph->findNode (nodeId));
        if (old == nullptr)
            continue;

        auto fresh = instantiateSubgraph (nodeId, toId, makeParseContext(), error);
        if (fresh == nullptr)
            return replaced;

        SubgraphNode::swapInto (*graph, *old, fresh);
        ++replaced;
    }

    return replaced;
}

bool Project::renameDefinition (const juce::String& definitionId, const juce::String& newName, juce::String& error)
{
    auto* def = library.find (definitionId);
    const auto name = newName.trim();

    if (def == nullptr || name.isEmpty())
    {
        error = "Give the graph a name.";
        return false;
    }

    if (! def->draft && library.isSavedNameTaken (name, definitionId))
    {
        error = "There's already a saved graph called \"" + name + "\".";
        return false;
    }

    def->name = name;
    return true;
}

bool Project::deleteUnusedDefinition (const juce::String& definitionId, juce::String& error)
{
    if (countInstances (definitionId) > 0)
    {
        error = "It's still used in this project. Delete those nodes first.";
        return false;
    }

    for (auto& [id, def] : library.getAll())
        if (id != definitionId && subgraphRefsIn (def.content).contains (definitionId))
        {
            error = "The saved graph \"" + def.name + "\" uses it.";
            return false;
        }

    library.remove (definitionId);
    return true;
}

bool Project::ensureDraftsHaveSingleOwner()
{
    std::set<juce::String> seen;
    bool changed = false;

    forEachSubgraphNode (root, [&] (SubgraphNode& s)
    {
        const auto* def = library.find (s.getDefinitionId());
        if (def == nullptr || ! def->draft)
            return;

        if (seen.insert (def->id).second)
            return; // first owner keeps it

        GraphDefinition copy;
        copy.name = def->name;
        copy.draft = true;
        copy.derivedFrom = def->derivedFrom;
        copy.content = graphStateToVar (s.getInnerGraph());
        copy.id = library.makeUniqueId (def->name);
        s.setDefinitionId (copy.id);
        seen.insert (copy.id);
        library.add (std::move (copy));
        changed = true;
    });

    return changed;
}

void Project::syncDrafts()
{
    forEachSubgraphNode (root, [this] (SubgraphNode& s)
    {
        if (auto* def = library.find (s.getDefinitionId()); def != nullptr && def->draft)
            def->content = graphStateToVar (s.getInnerGraph());
    });
}

void Project::removeOrphanedDrafts()
{
    std::set<juce::String> used;
    forEachSubgraphNode (root, [&used] (SubgraphNode& s) { used.insert (s.getDefinitionId()); });

    juce::StringArray orphans;
    for (auto& [id, def] : library.getAll())
        if (def.draft && used.find (id) == used.end())
            orphans.add (id);

    for (auto& id : orphans)
        library.remove (id);
}

// -- Files ------------------------------------------------------------------------

juce::var Project::makeGraphFileVar (const GraphDefinition& def) const
{
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty ("format", "gallium-graph");
    obj->setProperty ("version", versionFor (def.content));
    stamp (*obj);
    obj->setProperty ("id", def.id);
    obj->setProperty ("name", def.name);
    obj->setProperty ("draft", def.draft);
    if (def.derivedFrom.isNotEmpty())
        obj->setProperty ("derivedfrom", def.derivedFrom);

    for (auto* key : { "nodes", "connections", "macros" })
    {
        const auto v = def.content.getProperty (key, juce::var());
        obj->setProperty (key, v.isVoid() ? juce::var (juce::Array<juce::var>()) : v);
    }

    for (auto* key : { "voiceboxes", "latency" })
        if (def.content.hasProperty (key))
            obj->setProperty (key, def.content.getProperty (key, juce::var()));

    return juce::var (obj.get());
}

juce::var Project::toBundleVar()
{
    syncDrafts();
    removeOrphanedDrafts();

    juce::DynamicObject::Ptr graphs = new juce::DynamicObject();
    for (auto& [id, def] : library.getAll())
        graphs->setProperty (id, makeGraphFileVar (def));

    const auto rootVar = withMeta (graphStateToVar (root), "main", rootName);

    juce::DynamicObject::Ptr bundle = new juce::DynamicObject();
    bundle->setProperty ("format", "gallium-project");
    bundle->setProperty ("version", versionFor (rootVar, graphs.get()));
    stamp (*bundle);
    bundle->setProperty ("name", rootName);
    bundle->setProperty ("root", rootVar);
    bundle->setProperty ("graphs", juce::var (graphs.get()));
    return juce::var (bundle.get());
}

juce::String Project::toUndoSnapshotText() const
{
    // What syncDrafts() would write, without writing it.
    std::map<juce::String, juce::var> liveDrafts;
    forEachSubgraphNode (root, [this, &liveDrafts] (SubgraphNode& s)
    {
        if (auto* def = library.find (s.getDefinitionId()); def != nullptr && def->draft)
            liveDrafts[def->id] = graphStateToVar (s.getInnerGraph());
    });

    juce::DynamicObject::Ptr graphs = new juce::DynamicObject();
    for (auto& [id, def] : library.getAll())
    {
        if (const auto it = liveDrafts.find (id); it != liveDrafts.end())
        {
            auto copy = def;
            copy.content = it->second;
            graphs->setProperty (id, makeGraphFileVar (copy));
        }
        else
        {
            graphs->setProperty (id, makeGraphFileVar (def));
        }
    }

    const auto rootVar = withMeta (graphStateToVar (root), "main", rootName);

    juce::DynamicObject::Ptr bundle = new juce::DynamicObject();
    bundle->setProperty ("format", "gallium-project");
    bundle->setProperty ("version", versionFor (rootVar, graphs.get()));
    stamp (*bundle);
    bundle->setProperty ("name", rootName);
    bundle->setProperty ("root", rootVar);
    bundle->setProperty ("graphs", juce::var (graphs.get()));
    return juce::JSON::toString (juce::var (bundle.get()), true);
}

juce::String Project::withSounds (const juce::String& snapshot)
{
    return sounds::addTo (recordings::addTo (snapshot, recordings::idsIn (snapshot)), sounds::Carry::whatsNeeded);
}

juce::StringArray Project::getMissingSounds() const
{
    juce::StringArray missing;
    const auto look = [&missing] (const NodeGraph& graph)
    {
        for (const auto& n : graph.getNodes())
            if (const auto* osc = dynamic_cast<const OscillatorNode*> (n.get()); osc != nullptr && osc->isTableMissing())
                missing.addIfNotAlreadyThere (sounds::Reference::fromString (osc->getTableName(), osc->isTableInPack()).getFileName());
            else if (const auto* sampler = dynamic_cast<const SamplerNode*> (n.get()); sampler != nullptr && sampler->isMissing() && ! sampler->isLinked())
            {
                const auto name = sampler->getSoundName().isNotEmpty() ? sampler->getSoundName() : sampler->getRecordingId();
                missing.addIfNotAlreadyThere (recordings::isId (name) ? juce::String ("A recording")
                                                  : sounds::Reference::fromString (name, false).getFileName()
                                                        + (sampler->isUnplayable() ? " (a kind of file this computer can't play)" : ""));
            }
    };
    look (root);
    forEachSubgraphNode (root, [&look] (SubgraphNode& s) { look (s.getInnerGraph()); });
    return missing;
}

juce::String Project::toHostStateText (const juce::NamedValueSet& extras)
{
    juce::MemoryOutputStream text;
    writeHostState (text, extras);
    return text.toUTF8();
}

void Project::writeHostState (juce::OutputStream& out, const juce::NamedValueSet& extras)
{
    const auto bundle = toBundleVar();
    for (const auto& extra : extras)
        bundle.getDynamicObject()->setProperty (extra.name, extra.value);
    sounds::write (out, recordings::toText (bundle, true), sounds::Carry::everything);
}

bool Project::saveProject (const juce::File& bundleFile, juce::String& error, juce::StringArray& problems)
{
    auto bundle = toBundleVar().clone(); // it shares what's in it with the library
    sounds::prepareForFile (bundle, bundleFile.getParentDirectory(), rootName, problems);
    updateVersions (bundle);

    if (! bundleFile.replaceWithText (fileText (bundle)))
    {
        error = "Couldn't write \"" + bundleFile.getFullPathName() + "\". Check that you can save to that folder.";
        return false;
    }

    // The folder copy: <name>/project.json + <name>/graphs/<id>.json.
    const auto folder = bundleFile.getParentDirectory().getChildFile (bundleFile.getFileNameWithoutExtension());
    if (folder.existsAsFile())
    {
        error = "Saved \"" + bundleFile.getFileName() + "\", but couldn't write the project folder: a file called \""
              + folder.getFileName() + "\" is in the way.";
        return false;
    }

    const auto graphsDir = folder.getChildFile ("graphs");
    if (! graphsDir.createDirectory().wasOk())
    {
        error = "Saved \"" + bundleFile.getFileName() + "\", but couldn't create \"" + graphsDir.getFullPathName() + "\".";
        return false;
    }

    // Graph files from an earlier save of this project that no longer
    // exist (a deleted or renamed-on-save draft) would otherwise linger --
    // only ever removes files that are recognisably Gallium graph files.
    for (auto& f : graphsDir.findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        if (library.find (f.getFileNameWithoutExtension()) != nullptr)
            continue;
        juce::var v;
        juce::String ignored;
        if (parseJsonFile (f, v, ignored) && v.getProperty ("format", juce::var()).toString() == "gallium-graph")
            f.deleteFile();
    }

    juce::DynamicObject::Ptr refs = new juce::DynamicObject();
    for (const auto& entry : library.getAll())
    {
        const auto& id = entry.first;
        const auto f = graphsDir.getChildFile (id + ".json");
        if (! f.replaceWithText (fileText (bundle.getProperty ("graphs", juce::var()).getProperty (juce::Identifier (id), juce::var()))))
        {
            error = "Couldn't write \"" + f.getFullPathName() + "\".";
            return false;
        }

        juce::DynamicObject::Ptr ref = new juce::DynamicObject();
        ref->setProperty ("file", "graphs/" + id + ".json");
        refs->setProperty (id, juce::var (ref.get()));
    }

    juce::DynamicObject::Ptr manifest = new juce::DynamicObject();
    manifest->setProperty ("format", "gallium-project");
    manifest->setProperty ("version", bundle.getProperty ("version", projectFormatVersion));
    stamp (*manifest);
    manifest->setProperty ("name", rootName);
    manifest->setProperty ("root", bundle.getProperty ("root", juce::var()));
    manifest->setProperty ("graphs", juce::var (refs.get()));

    const auto manifestFile = folder.getChildFile ("project.json");
    if (! manifestFile.replaceWithText (fileText (juce::var (manifest.get()))))
    {
        error = "Couldn't write \"" + manifestFile.getFullPathName() + "\".";
        return false;
    }

    return true;
}

bool Project::exportGraph (const GraphPath& path, const juce::File& file, juce::String& error, juce::StringArray& problems)
{
    auto* graph = resolve (path);
    if (graph == nullptr)
    {
        error = "That graph no longer exists.";
        return false;
    }

    syncDrafts();

    // Every definition used anywhere under this graph -- each has a live
    // instance in this subtree, so walking the live nodes finds them all.
    juce::StringArray used;
    forEachSubgraphNode (*graph, [&used] (SubgraphNode& s) { used.addIfNotAlreadyThere (s.getDefinitionId()); });

    juce::DynamicObject::Ptr graphs = new juce::DynamicObject();
    for (auto& id : used)
        if (auto* def = library.find (id))
            graphs->setProperty (id, makeGraphFileVar (*def));

    const auto name = getDisplayName (path);
    const auto rootVar = withMeta (graphStateToVar (*graph), "main", name);

    juce::DynamicObject::Ptr bundle = new juce::DynamicObject();
    bundle->setProperty ("format", "gallium-project");
    bundle->setProperty ("version", versionFor (rootVar, graphs.get()));
    stamp (*bundle);
    bundle->setProperty ("name", name);
    bundle->setProperty ("root", rootVar);
    bundle->setProperty ("graphs", juce::var (graphs.get()));

    auto prepared = juce::var (bundle.get()).clone();
    sounds::prepareForFile (prepared, file.getParentDirectory(), name, problems);
    updateVersions (prepared);

    if (! file.replaceWithText (fileText (prepared)))
    {
        error = "Couldn't write \"" + file.getFullPathName() + "\". Check that you can save to that folder.";
        return false;
    }
    return true;
}

bool Project::saveToShare (const juce::File& file, juce::String& error, juce::StringArray& missing)
{
    auto bundle = toBundleVar().clone();
    sounds::Files files;
    sounds::prepareToShare (bundle, rootName, files, missing);
    updateVersions (bundle);

    const auto result = packs::writePatch (file, rootName, fileText (bundle), files);
    error = result.getErrorMessage();
    return result.wasOk();
}

Project::LoadResult Project::load (const juce::String& text, const juce::File& baseDirectory)
{
    LoadResult r;

    juce::var v;
    const auto json = juce::JSON::parse (sounds::takeFrom (text.toRawUTF8(), text.getNumBytesAsUTF8(), r.sounds), v);
    if (! json.wasOk())
    {
        r.error = "Couldn't parse as JSON: " + json.getErrorMessage();
        return r;
    }
    if (! v.isObject())
    {
        r.error = "Expected a JSON object at the top level.";
        return r;
    }

    const auto format = v.getProperty ("format", juce::var()).toString();
    const int version = (int) v.getProperty ("version", 0);
    juce::var rootVar;

    if (format.isNotEmpty() && isFromNewerVersion (v, r.error))
        return r;

    // The sounds that came with it, and those it names.
    const auto findSounds = [&r, &baseDirectory] (juce::var& file)
    {
        packs::useOwnSamples (file, baseDirectory);
        for (auto& held : recordings::fromVar (file.getProperty ("recordings", juce::var())))
            r.sounds.push_back (std::move (held));
        for (auto& held : sounds::fromVar (file.getProperty ("sounds", juce::var())))
            r.sounds.push_back (std::move (held));
        sounds::resolve (file, baseDirectory, r.sounds);
    };
    findSounds (v);

    if (format.isEmpty())
    {
        // A patch from before subgraphs existed: just a graph.
        rootVar = v;
        r.rootName = v.getProperty ("name", juce::var()).toString();
    }
    else if (format == "gallium-graph")
    {
        rootVar = v;
        r.rootName = v.getProperty ("name", juce::var()).toString();
        loadSiblingGraphs (v, baseDirectory, r.library);
        for (auto& [id, def] : r.library.getAll())
            findSounds (r.library.find (id)->content);
    }
    else if (format == "gallium-project")
    {
        if (auto* graphs = v.getProperty ("graphs", juce::var()).getDynamicObject())
        {
            for (auto& entry : graphs->getProperties())
            {
                juce::var gv = entry.value;

                if (gv.hasProperty ("file"))
                {
                    if (baseDirectory == juce::File())
                    {
                        r.error = "Graph \"" + entry.name.toString() + "\" is stored in a separate file, which can't be found from here.";
                        return r;
                    }

                    if (! parseJsonFile (baseDirectory.getChildFile (gv.getProperty ("file", {}).toString()), gv, r.error))
                        return r;
                    findSounds (gv);
                }

                if (! gv.isObject())
                {
                    r.error = "Graph \"" + entry.name.toString() + "\" isn't a JSON object.";
                    return r;
                }

                useNewSocketNames (gv, version);
                if (! v.hasProperty ("nodewidth") && ! gv.hasProperty ("nodewidth"))
                    makeRoomForWidths (gv);
                r.library.add (definitionFromVar (entry.name.toString(), gv));
            }
        }

        rootVar = v.getProperty ("root", juce::var());
        if (rootVar.hasProperty ("file") && ! rootVar.hasProperty ("nodes"))
        {
            if (! parseJsonFile (baseDirectory.getChildFile (rootVar.getProperty ("file", {}).toString()), rootVar, r.error))
                return r;
            findSounds (rootVar);
        }

        r.rootName = v.getProperty ("name", rootVar.getProperty ("name", juce::var())).toString();
    }
    else
    {
        r.error = "Unrecognised file format \"" + format + "\".";
        return r;
    }

    if (! rootVar.isObject())
    {
        r.error = "The project has no root graph.";
        return r;
    }
    useNewSocketNames (rootVar, version);
    if (! v.hasProperty ("nodewidth"))
        makeRoomForWidths (rootVar);

    GraphParseContext ctx;
    ctx.library = &r.library;

    auto parsed = parseGraphStateVar (rootVar, ctx);
    if (! parsed.success)
    {
        r.error = parsed.error;
        return r;
    }

    r.root = std::move (parsed.graph);
    if (r.rootName.trim().isEmpty())
        r.rootName = "Main";
    r.success = true;
    return r;
}

Project::LoadResult Project::loadFile (const juce::File& file)
{
    auto r = load (file.loadFileAsString(), file.getParentDirectory());
    if (r.success && r.rootName == "Main" && file.getFileNameWithoutExtension() != "project")
        r.rootName = file.getFileNameWithoutExtension();
    return r;
}

void Project::adopt (LoadResult& loaded)
{
    library = std::move (loaded.library);
    keptSounds = std::move (loaded.sounds);
    setRootName (loaded.rootName);
}

bool Project::importGraphFile (const juce::File& file, juce::String& definitionId, juce::String& error)
{
    auto loaded = loadFile (file);
    return importLoaded (loaded, definitionId, error);
}

bool Project::importGraphText (const juce::String& text, juce::String& definitionId, juce::String& error)
{
    auto loaded = load (text, juce::File());
    return importLoaded (loaded, definitionId, error);
}

juce::String Project::findIdenticalSaved (const juce::String& name, const juce::var& content) const
{
    // Compared as live graphs (computeGraphSignature()), not as JSON text:
    // the same graph can be written with its fields in another order, or
    // with numbers that read back the same but print differently.
    const auto ctx = makeParseContext();
    juce::String wanted;

    // "Reverb 2" is a Reverb too: what a second, different one was called when it came in.
    const auto isNamed = [&name] (const juce::String& other)
    {
        return other.equalsIgnoreCase (name)
            || (other.startsWithIgnoreCase (name + " ") && other.substring (name.length() + 1).containsOnly ("0123456789"));
    };

    for (auto* def : library.getSavedSortedByName())
    {
        if (! isNamed (def->name))
            continue;

        if (wanted.isEmpty())
        {
            auto parsed = parseGraphStateVar (content, ctx);
            if (! parsed.success)
                return {};
            wanted = computeGraphSignature (*parsed.graph);
        }

        auto existing = parseGraphStateVar (def->content, ctx);
        if (existing.success && computeGraphSignature (*existing.graph) == wanted)
            return def->id;
    }

    return {};
}

bool Project::importLoaded (LoadResult& loaded, juce::String& definitionId, juce::String& error)
{
    if (! loaded.success)
    {
        error = loaded.error;
        return false;
    }

    // Each incoming graph either matches a saved graph already here (and
    // is used as it is) or is added under an id and a name nothing else
    // has. A graph is only compared once every graph it uses is settled,
    // since its content refers to them by id -- so they're settled
    // innermost first.
    std::map<juce::String, juce::String> remap;

    const auto mapRef = [&remap] (const juce::String& id)
    {
        auto it = remap.find (id);
        return it != remap.end() ? it->second : id;
    };

    // The incoming ids are held as placeholders while this runs, so a
    // graph given a new id can't take one another incoming graph still
    // needs (placeholders are drafts: they don't hold a saved *name*).
    std::vector<juce::String> placeholders;
    for (auto& [oldId, def] : loaded.library.getAll())
    {
        if (library.find (oldId) != nullptr)
            continue;
        GraphDefinition placeholder;
        placeholder.id = oldId;
        placeholder.draft = true;
        library.add (std::move (placeholder));
        placeholders.push_back (oldId);
    }

    const auto isPlaceholder = [&placeholders] (const juce::String& id)
    {
        return std::find (placeholders.begin(), placeholders.end(), id) != placeholders.end();
    };

    const auto settle = [&] (const juce::String& oldId)
    {
        const auto& src = *loaded.library.find (oldId);
        auto content = deepCopy (src.content);
        rewriteSubgraphRefs (content, mapRef);

        auto id = findIdenticalSaved (src.name, content);
        if (id.isEmpty())
        {
            GraphDefinition def;
            def.id = isPlaceholder (oldId) ? oldId : library.makeUniqueId (src.name);
            def.name = library.makeUniqueSavedName (src.name);
            def.draft = false;
            def.content = std::move (content);
            id = def.id;
            library.add (std::move (def)); // replaces its placeholder, if it had one
        }
        remap[oldId] = id;
    };
    for (auto& held : loaded.sounds)
        keptSounds.push_back (held);

    std::vector<juce::String> pending;
    for (auto& [oldId, def] : loaded.library.getAll())
        pending.push_back (oldId);

    while (! pending.empty())
    {
        bool progress = false;

        for (auto it = pending.begin(); it != pending.end();)
        {
            bool ready = true;
            for (auto& ref : subgraphRefsIn (loaded.library.find (*it)->content))
                if (ref != *it && loaded.library.find (ref) != nullptr && remap.count (ref) == 0)
                    ready = false;

            if (! ready)
            {
                ++it;
                continue;
            }

            settle (*it);
            it = pending.erase (it);
            progress = true;
        }

        // Only graphs that use each other in a loop are left (they can't
        // load anyway): settle the next regardless.
        if (! progress)
        {
            settle (pending.front());
            pending.erase (pending.begin());
        }
    }

    // A placeholder whose graph matched one already here isn't needed.
    for (auto& id : placeholders)
        if (auto* def = library.find (id); def != nullptr && def->draft && def->content.isVoid())
            library.remove (id);

    auto content = graphStateToVar (*loaded.root);
    rewriteSubgraphRefs (content, mapRef);

    if (auto* macros = content.getProperty ("macros", juce::var()).getArray())
        for (auto& m : *macros)
            if (auto* obj = m.getDynamicObject())
                obj->removeProperty ("hostslot"); // a subgraph's macros are driven by its node, never by a host slot

    definitionId = findIdenticalSaved (loaded.rootName, content);
    if (definitionId.isNotEmpty())
        return true;

    GraphDefinition top;
    top.name = library.makeUniqueSavedName (loaded.rootName);
    top.id = library.makeUniqueId (top.name);
    top.draft = false;
    top.content = std::move (content);

    definitionId = top.id;
    library.add (std::move (top));
    return true;
}

void Project::clearForNew()
{
    library.clear();
    keptSounds.clear();
    rootName = "Main";
}

} // namespace gallium
