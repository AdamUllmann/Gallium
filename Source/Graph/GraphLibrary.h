#pragma once

#include <JuceHeader.h>

#include <map>
#include <vector>

namespace gallium
{

/**
    One named graph a Subgraph node can be made from.

    `content` is the graph itself in the same JSON shape a whole patch
    uses (nodes with positions, connections, macros -- see
    Graph/GraphState.h), kept as a parsed juce::var. Every Subgraph node
    made from this definition builds its own live NodeGraph from it (see
    Nodes/SubgraphNode.h); the definition itself never runs.

    Two kinds:
      - **saved** (draft == false): a named, reusable graph. Its content
        never changes once saved -- every instance made from it is
        *linked*, and editing inside one instance forks that instance
        onto a private draft instead (see Project::detectEdits()). To keep
        those edits as a reusable graph you save the draft under a new
        name.
      - **draft** (draft == true): private to exactly one Subgraph node.
        A brand-new graph made from the add-node menu starts as a draft
        (nothing to stay linked to yet); so does a linked instance the
        moment it's edited, with derivedFrom naming the saved graph it
        came from. A draft's live instance is the source of truth --
        `content` is refreshed from it whenever the project is saved
        (Project::syncDrafts()).

    `id` is a stable, file-name-safe slug, separate from `name` so a
    graph can be renamed freely without breaking anything that refers to
    it.
*/
struct GraphDefinition
{
    juce::String id;
    juce::String name;
    juce::var content;
    bool draft = false;
    juce::String derivedFrom;
};

/** Every graph definition in a project, keyed by id. Message-thread only; the audio thread never sees it. */
class GraphLibrary
{
public:
    GraphDefinition* find (const juce::String& id);
    const GraphDefinition* find (const juce::String& id) const;

    /** Adds (or replaces) by def.id. */
    GraphDefinition& add (GraphDefinition def);

    void remove (const juce::String& id);
    void clear() { defs.clear(); }
    bool isEmpty() const noexcept { return defs.empty(); }

    const std::map<juce::String, GraphDefinition>& getAll() const noexcept { return defs; }

    /** Saved (non-draft) definitions, sorted by name -- what the add-node menu offers. */
    std::vector<const GraphDefinition*> getSavedSortedByName() const;

    /**
        A fresh id derived from `name`: lower-case letters, digits and
        dashes ("Filter Bank" -> "filter-bank"), suffixed -2, -3, ... until
        it's unused. Never "main" (the root graph's own id in project files).
    */
    juce::String makeUniqueId (const juce::String& name) const;

    /** True if a *saved* definition other than `exceptId` already uses this name (case-insensitive). Drafts don't count -- several drafts can share a name. */
    bool isSavedNameTaken (const juce::String& name, const juce::String& exceptId = {}) const;

    /** `base` if no saved graph uses it, otherwise "base 2", "base 3", ... */
    juce::String makeUniqueSavedName (const juce::String& base) const;

    static juce::String slugify (const juce::String& name);

private:
    std::map<juce::String, GraphDefinition> defs;
};

} // namespace gallium
