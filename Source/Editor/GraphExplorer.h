#pragma once

#include <JuceHeader.h>
#include "../Graph/Project.h"

#include <functional>
#include <memory>

namespace gallium::editor
{

/**
    The collapsible panel on the left of the editor: a VS Code-style tree of
    which graphs are inside which.

      Main
        Filter Bank          <- a Subgraph node in Main (linked, used 2x)
          Band               <- a Subgraph node inside that Filter Bank
        Filter Bank          <- the second, linked instance
        Wobble  (modified)   <- an edited copy, not saved yet
      SAVED GRAPHS
        Band            1 use
        Filter Bank     2 uses

    The upper tree is the project's live structure -- one row per Subgraph
    node, nested exactly as they're nested -- and clicking a row opens that
    graph on the canvas. The lower list is the library of saved graphs
    (what "Existing Graph" in the add-node menu offers); clicking one opens
    its first instance. Right-click either for rename/save/revert/export/
    delete; the actual work is delegated back to GraphEditorPanel through
    the callbacks below.

    Rebuilt (preserving which rows are expanded) whenever the project's
    shape changes -- checked a few times a second against a cheap summary
    string, since the project can change from several places (the canvas,
    text mode, a load, the host restoring state).
*/
class GraphExplorer : public juce::Component,
                      private juce::Timer
{
public:
    explicit GraphExplorer (gallium::Project& projectToShow);
    ~GraphExplorer() override;

    /** Highlights the graph currently on the canvas. */
    void setCurrentPath (const gallium::GraphPath& path);

    /** Rebuilds immediately rather than waiting for the next poll. */
    void refresh();

    std::function<void (const gallium::GraphPath&)> onNavigate;
    std::function<void (const gallium::GraphPath&, juce::Point<int> screenPos)> onGraphContextMenu;
    std::function<void (const juce::String& definitionId, juce::Point<int> screenPos)> onSavedGraphContextMenu;

    void paint (juce::Graphics& g) override;
    void resized() override;

    gallium::Project& project;
    gallium::GraphPath currentPath;

private:
    class GraphItem;
    class SavedGraphItem;
    class HeaderItem;

    void timerCallback() override;
    void navigateAsync (const gallium::GraphPath& path);
    bool isMouseHeldInTree() const;
    juce::String computeSummary() const;
    void rebuild();

    juce::Label titleLabel;
    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> rootItem;
    juce::String lastSummary;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphExplorer)
};

} // namespace gallium::editor
