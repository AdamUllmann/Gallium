#pragma once

#include "GraphLibrary.h"
#include "GraphText.h"
#include "NodeGraph.h"

#include <memory>
#include <mutex>

namespace gallium
{

class SubgraphNode;

/**
    A path from the root graph down to one subgraph: the ids of the
    Subgraph nodes passed through, outermost first. Empty == the root
    graph itself. Ids rather than pointers, because a Subgraph node can be
    replaced by a new object under the same id at any time (see
    SubgraphNode::syncInterface()) and a path must survive that.
*/
using GraphPath = juce::StringArray;

/**
    Everything a Gallium project is beyond the live root graph: the
    library of graph definitions its Subgraph nodes are made from, the
    project's own name, and every project-level operation on them --
    creating subgraphs, detecting edits, saving drafts, and reading and
    writing project files.

    THE LIFECYCLE (see Graph/GraphLibrary.h for the two kinds of
    definition):
      1. "New Graph" in the add-node menu creates a *draft* definition
         (unsaved, private to that one node) containing a Graph Input
         wired to a Graph Output, and a Subgraph node using it.
      2. "Save Graph" turns a draft into a *saved* definition under the
         name you give it. Saved graphs appear under "Existing graph" in
         the add-node menu; every node placed from one is *linked* to it.
      3. Editing inside a linked instance -- anything at all: a node, a
         cable, a knob, a position -- is noticed by detectEdits(), which
         forks that one instance onto a new draft ("modified"),
         leaving every other instance linked to the untouched original.
      4. To keep those changes as a reusable graph, "Save Graph" the draft
         under a *new* name (a saved graph's content never changes, so
         the original name stays with the original content); "Revert"
         throws the changes away and relinks the instance.

    FILES (the "Subgraphs" section of docs/dev/NOTES_BY_CLAUDE.md has worked examples):
      - Project bundle (.json): one valid file holding the root graph and
        every definition inline. The sounds it plays are files of their
        own, which it names (Sounds.h).
      - Project folder: <name>/project.json (the root graph, plus a
        reference to each definition's file) and <name>/graphs/<id>.json
        (one file per definition). Every file in it is valid JSON and
        loadable on its own: a graph file finds the graphs it uses next to
        itself.
      Save Project writes both, side by side. Load accepts either, a
      single graph file, an exported graph, or any pre-subgraph patch.

    Message-thread only, like NodeGraph.
*/
class Project
{
public:
    explicit Project (NodeGraph& rootGraph);

    /** The newest version of the file format: the newest it reads, and the most
        it writes. Project.cpp lists what each one added. */
    static constexpr int formatVersion = 10;

    NodeGraph& getRoot() noexcept { return root; }
    const NodeGraph& getRoot() const noexcept { return root; }
    GraphLibrary& getLibrary() noexcept { return library; }
    const GraphLibrary& getLibrary() const noexcept { return library; }

    juce::String getRootName() const { return rootName; }
    void setRootName (const juce::String& newName) { rootName = newName.trim().isEmpty() ? juce::String ("Main") : newName.trim(); }

    /** A parse context backed by this project's library -- for anything that parses graph text which might contain Subgraph nodes (paste, text mode). */
    GraphParseContext makeParseContext() const;

    // -- Navigation ---------------------------------------------------------

    /** The graph `path` leads to, or nullptr if any step no longer exists. */
    NodeGraph* resolve (const GraphPath& path) const;

    /** The Subgraph node at the end of `path` (nullptr for the root, or a broken path). */
    SubgraphNode* resolveNode (const GraphPath& path) const;

    /** The longest prefix of `path` that still resolves. */
    GraphPath truncateToValid (const GraphPath& path) const;

    /** "Main", or the name of the graph the Subgraph node at the end of `path` uses. */
    juce::String getDisplayName (const GraphPath& path) const;

    enum class Status { root, saved, modified, unsaved, missing };

    /** Root; linked to a saved graph; a modified copy of one; a new graph not yet saved; or a node whose graph isn't in the library. */
    Status getStatus (const GraphPath& path) const;

    /** How many live Subgraph nodes, anywhere in the project, use definition `definitionId`. */
    int countInstances (const juce::String& definitionId) const;

    /** What a knob on a Subgraph node is set to in the graph it uses: where it starts, and where a double-click puts it back. 0.5 if it can't be told. */
    float getMacroDefault (const SubgraphNode& node, int inputIndex) const;

    // -- Creating subgraphs ----------------------------------------------

    /** Step 1 of the lifecycle: a new draft graph called `graphName` and a node using it, added to `parent` at `position`. */
    std::shared_ptr<SubgraphNode> addNewGraphNode (NodeGraph& parent, const juce::String& graphName,
                                                    juce::Point<float> position, juce::String& error);

    /** A node linked to the saved definition `definitionId`, added to `parent` at `position`. */
    std::shared_ptr<SubgraphNode> addLinkedNode (NodeGraph& parent, const juce::String& definitionId,
                                                  juce::Point<float> position, juce::String& error);

    /**
        The definition a *new* node copied from one using `definitionId`
        should use: the same id for a saved graph (the copy is linked too),
        or a deep copy -- a fresh draft, with fresh drafts for any drafts
        nested inside it -- for a draft, which can only ever have one owner.
        Used by paste/duplicate.
    */
    juce::String definitionForCopy (const juce::String& definitionId);

    // -- Edits ---------------------------------------------------------------

    struct EditCheck
    {
        bool rebuilt = false; // a Subgraph node was replaced (new sockets) -- rebuild the engine, refresh canvases
        bool renamed = false; // a socket was renamed -- repaint
        bool forked = false;  // an instance was forked onto a draft -- refresh names/explorer
    };

    /**
        Run after anything might have changed inside the graph at `path`:
        walking from that graph up to the root, forks every linked
        instance whose inner graph no longer matches its saved definition
        (lifecycle step 3), and brings each Subgraph node's sockets in line
        with its inner graph. Deepest first, so a fork's new graph id is
        what its parent's own check sees.
    */
    EditCheck detectEdits (const GraphPath& path);

    /**
        Lifecycle step 2/4: saves the graph at `path` as a new saved
        definition called `newName` and relinks its node to it. Fails if
        the name is empty or already used by a saved graph, or if the graph
        still contains unsaved/modified subgraphs of its own (a saved graph
        may only contain saved graphs, since every instance of it would
        otherwise share one private draft) -- `error` lists them.
    */
    bool saveAsNewGraph (const GraphPath& path, const juce::String& newName, juce::String& error);

    /** Lifecycle step 4, the other way: discards the edits of a modified instance and relinks it to the saved graph it came from. */
    bool revertToSaved (const GraphPath& path, juce::String& error);

    /**
        Switches every node using saved graph `fromId` over to saved graph
        `toId`, keeping each node's knob values and cables (by socket
        name/key, as for any socket change). The way to roll out a change:
        edit one instance, save it as a new graph, then replace the old
        one everywhere. Nodes inside another *saved* graph's instance are
        left alone (changing them would be editing that saved graph);
        `skipped` counts them. Returns how many nodes were switched.
    */
    int replaceEverywhere (const juce::String& fromId, const juce::String& toId, int& skipped, juce::String& error);

    /** Renames a definition (names are labels -- renaming isn't an edit, and every linked instance shows the new name). */
    bool renameDefinition (const juce::String& definitionId, const juce::String& newName, juce::String& error);

    /** Deletes a saved definition no node uses any more. */
    bool deleteUnusedDefinition (const juce::String& definitionId, juce::String& error);

    /**
        A draft may only ever be used by one node. Anything that can build
        several nodes from the same draft id at once (a hand-edited text
        view, say) is followed by this: every extra user of a draft is
        pointed at its own copy. Returns true if anything changed.
    */
    bool ensureDraftsHaveSingleOwner();

    /** Copies every draft's live instance into its definition's content -- run before anything reads drafts' content (saving). */
    void syncDrafts();

    /** Drops drafts no live node uses any more (their node was deleted). Saved definitions are always kept. */
    void removeOrphanedDrafts();

    // -- Files ---------------------------------------------------------------

    /** The whole project as one self-contained JSON object (lifecycle-current: drafts synced first). */
    juce::var toBundleVar();

    /** Project bundle at `bundleFile` and project folder next to it (see the
        class comment). The sounds it plays go in the Sounds folder (Sounds.h):
        `problems` says which couldn't, though the project's saved either way. */
    bool saveProject (const juce::File& bundleFile, juce::String& error, juce::StringArray& problems);

    /** A single file holding the graph at `path` and every graph it uses -- loadable as a project, or importable as a graph. */
    bool exportGraph (const GraphPath& path, const juce::File& file, juce::String& error, juce::StringArray& problems);

    /** The whole project as one file to send to someone, with every sound it
        plays (packs::writePatch()). The names of ones that aren't here are
        added to `missing`. */
    bool saveToShare (const juce::File& file, juce::String& error, juce::StringArray& missing);

    struct LoadResult
    {
        bool success = false;
        juce::String error;
        std::unique_ptr<NodeGraph> root;
        GraphLibrary library;
        juce::String rootName;
        std::vector<std::shared_ptr<const void>> sounds; // the ones it plays (Sounds.h, Recordings.h), held on to
    };

    /** Parses any supported file shape (see the class comment). `baseDirectory` resolves file references; pass a default File for text with none (plugin state). Never touches this project -- see adopt(). */
    static LoadResult load (const juce::String& text, const juce::File& baseDirectory);
    static LoadResult loadFile (const juce::File& file);

    /** Held by whatever replaces the patch, and tried by what looks through it
        now and then on the message thread: some hosts restore a project on a
        thread of their own. */
    std::recursive_mutex& beingReplaced() const noexcept { return replacing; }

    /** Takes over a successful LoadResult's library and name. The caller moves its root graph's nodes/macros into the live root graph itself (that needs the host macro-slot bookkeeping only it can do). */
    void adopt (LoadResult& loaded);

    /**
        Makes the root graph of `file` (and every graph it uses) saved graphs
        in this project. definitionId receives the imported root's id.

        A graph identical to a saved graph of the same name already here
        (the same file imported twice, or the same built-in effect added
        twice) isn't copied again: the existing one is used, so the nodes
        made from them are linked. Anything else that clashes with an id or
        a name here is renamed ("Reverb 2").
    */
    bool importGraphFile (const juce::File& file, juce::String& definitionId, juce::String& error);

    /** The same, from a file's text (a built-in effect -- see Graph/EffectLibrary.h). */
    bool importGraphText (const juce::String& text, juce::String& definitionId, juce::String& error);

    /** Back to an empty library and the default name -- for "New". Doesn't touch the root graph. */
    void clearForNew();

    /** What the plugin stores in the host's session: the bundle, as text, with
        `extras` of its own beside it. */
    juce::String toHostStateText (const juce::NamedValueSet& extras = {});
    void writeHostState (juce::OutputStream& out, const juce::NamedValueSet& extras = {});

    /** The project as it is right now, in the same bundle format as
        toHostStateText(), for undo (see UndoHistory.h). Unlike that, it
        changes nothing: drafts are read from their live Subgraph nodes
        without being written back, and unused drafts are kept. */
    juce::String toUndoSnapshotText() const;

    /** Such a snapshot, with the sounds in it that aren't in a file on this
        computer: undo's refer to them all by id, but a backup has to hold them. */
    static juce::String withSounds (const juce::String& snapshot);

    /** The sounds its Samplers should play but can't, to show: "my kick.wav". */
    juce::StringArray getMissingSounds() const;

    /** The ones the user has been told about, so that they aren't told every time the window opens. */
    juce::StringArray toldMissing;

private:
    bool importLoaded (LoadResult& loaded, juce::String& definitionId, juce::String& error);

    /** The saved graph named `name` (any case) whose content matches `content`, if there is one. */
    juce::String findIdenticalSaved (const juce::String& name, const juce::var& content) const;

    template <typename Fn>
    void forEachSubgraphNode (const NodeGraph& graph, Fn&& fn) const;

    juce::var makeGraphFileVar (const GraphDefinition& def) const;

    NodeGraph& root;
    GraphLibrary library;
    mutable std::recursive_mutex replacing;

    // The sounds that came with this project, held on to for the graphs in the
    // library that no node uses at the moment.
    std::vector<std::shared_ptr<const void>> keptSounds;
    juce::String rootName { "Main" };
};

} // namespace gallium
