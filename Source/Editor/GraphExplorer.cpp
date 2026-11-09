#include "GraphExplorer.h"
#include "../Nodes/SubgraphNode.h"

namespace gallium::editor
{

namespace
{
    const juce::Colour rowHighlight { 0xff2f4a66 };
    const juce::Colour dimText { 0xff8a8a96 };
    const juce::Colour modifiedText { 0xffe0a030 };

    juce::String statusSuffix (gallium::Project::Status status)
    {
        switch (status)
        {
            case gallium::Project::Status::modified: return "modified";
            case gallium::Project::Status::unsaved:  return "unsaved";
            case gallium::Project::Status::missing:  return "missing";
            case gallium::Project::Status::root:
            case gallium::Project::Status::saved:    break;
        }
        return {};
    }

    /** Subgraph node ids directly inside the graph at `path`, in the graph's own order. */
    juce::StringArray childSubgraphIds (gallium::Project& project, const gallium::GraphPath& path)
    {
        juce::StringArray ids;
        if (auto* g = project.resolve (path))
            for (auto& n : g->getNodes())
                if (dynamic_cast<gallium::SubgraphNode*> (n.get()) != nullptr)
                    ids.add (n->id);
        return ids;
    }
}

// ---------------------------------------------------------------------------

class GraphExplorer::HeaderItem : public juce::TreeViewItem
{
public:
    explicit HeaderItem (juce::String textToShow) : text (std::move (textToShow)) {}

    bool mightContainSubItems() override { return getNumSubItems() > 0; }
    bool canBeSelected() const override { return false; }
    int getItemHeight() const override { return 26; }
    juce::String getUniqueName() const override { return "header:" + text; }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        g.setColour (dimText);
        g.setFont (juce::Font (11.0f, juce::Font::bold));
        g.drawText (text.toUpperCase(), 4, 0, width - 8, height, juce::Justification::bottomLeft);
    }

private:
    juce::String text;
};

class GraphExplorer::GraphItem : public juce::TreeViewItem
{
public:
    GraphItem (GraphExplorer& ownerToUse, gallium::GraphPath pathToShow, juce::String suffixToShow = {})
        : owner (ownerToUse), path (std::move (pathToShow)), instanceSuffix (std::move (suffixToShow))
    {
        // Two nodes using the same graph side by side would read as two
        // identical rows -- number them ("#1", "#2") so they're tellable apart.
        juce::StringArray childNames;
        const auto ids = childSubgraphIds (owner.project, path);
        for (auto& id : ids)
        {
            auto childPath = path;
            childPath.add (id);
            childNames.add (owner.project.getDisplayName (childPath));
        }

        for (int i = 0; i < ids.size(); ++i)
        {
            auto childPath = path;
            childPath.add (ids[i]);

            juce::String childSuffix;
            int total = 0, ordinal = 0;
            for (int j = 0; j < childNames.size(); ++j)
                if (childNames[j] == childNames[i])
                {
                    ++total;
                    if (j <= i)
                        ++ordinal;
                }
            if (total > 1)
                childSuffix = "#" + juce::String (ordinal);

            addSubItem (new GraphItem (owner, childPath, childSuffix));
        }
    }

    bool mightContainSubItems() override { return getNumSubItems() > 0; }
    int getItemHeight() const override { return 24; }
    juce::String getUniqueName() const override { return "graph:" + path.joinIntoString ("/"); }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        const bool isCurrent = path == owner.currentPath;
        if (isCurrent)
        {
            g.setColour (rowHighlight);
            g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, 1.0f, (float) width, (float) height - 2.0f), 4.0f);
        }

        const auto status = owner.project.getStatus (path);
        const auto statusText = statusSuffix (status);
        auto area = juce::Rectangle<int> (4, 0, width - 8, height);

        // A tiny glyph: a filled square for the root, an outlined one for a subgraph.
        auto glyph = area.removeFromLeft (14).withSizeKeepingCentre (8, 8).toFloat();
        g.setColour (path.isEmpty() ? juce::Colour (0xff4fa3e0) : juce::Colour (0xff9a9aaa));
        if (path.isEmpty())
            g.fillRoundedRectangle (glyph, 2.0f);
        else
            g.drawRoundedRectangle (glyph, 2.0f, 1.2f);
        area.removeFromLeft (4);

        if (statusText.isNotEmpty())
        {
            g.setFont (juce::Font (11.0f, juce::Font::italic));
            g.setColour (status == gallium::Project::Status::missing ? juce::Colours::orangered : modifiedText);
            g.drawText (statusText, area.removeFromRight (60), juce::Justification::centredRight);
        }

        g.setFont (juce::Font (13.0f, isCurrent ? juce::Font::bold : juce::Font::plain));
        const auto name = owner.project.getDisplayName (path);
        g.setColour (juce::Colours::white);
        g.drawText (name, area, juce::Justification::centredLeft, true);

        if (instanceSuffix.isNotEmpty())
        {
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText (g.getCurrentFont(), name, 0.0f, 0.0f);
            const int nameWidth = (int) std::ceil (glyphs.getBoundingBox (0, -1, true).getWidth());
            g.setFont (juce::Font (11.0f));
            g.setColour (dimText);
            g.drawText (instanceSuffix, area.withTrimmedLeft (nameWidth + 6), juce::Justification::centredLeft, true);
        }
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (owner.onGraphContextMenu)
                owner.onGraphContextMenu (path, e.getScreenPosition());
            return;
        }

        owner.navigateAsync (path);
    }

private:
    GraphExplorer& owner;
    gallium::GraphPath path;
    juce::String instanceSuffix; // "#2" when siblings use the same graph
};

class GraphExplorer::SavedGraphItem : public juce::TreeViewItem
{
public:
    SavedGraphItem (GraphExplorer& ownerToUse, juce::String definitionId)
        : owner (ownerToUse), id (std::move (definitionId)) {}

    bool mightContainSubItems() override { return false; }
    int getItemHeight() const override { return 22; }
    juce::String getUniqueName() const override { return "saved:" + id; }

    void paintItem (juce::Graphics& g, int width, int height) override
    {
        const auto* def = owner.project.getLibrary().find (id);
        if (def == nullptr)
            return;

        auto area = juce::Rectangle<int> (4, 0, width - 8, height);
        const int uses = owner.project.countInstances (id);

        g.setFont (juce::Font (11.0f));
        g.setColour (dimText);
        g.drawText (uses == 1 ? juce::String ("1 use") : juce::String (uses) + " uses", area.removeFromRight (56),
                    juce::Justification::centredRight);

        g.setFont (juce::Font (12.5f));
        g.setColour (juce::Colours::lightgrey);
        g.drawText (def->name, area, juce::Justification::centredLeft, true);
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (owner.onSavedGraphContextMenu)
                owner.onSavedGraphContextMenu (id, e.getScreenPosition());
            return;
        }

        // Open the first instance of it, if there is one.
        std::function<bool (const gallium::GraphPath&)> findFirst = [&] (const gallium::GraphPath& at) -> bool
        {
            for (auto& childId : childSubgraphIds (owner.project, at))
            {
                auto childPath = at;
                childPath.add (childId);
                if (auto* node = owner.project.resolveNode (childPath))
                {
                    if (node->getDefinitionId() == id)
                    {
                        owner.navigateAsync (childPath);
                        return true;
                    }
                }
                if (findFirst (childPath))
                    return true;
            }
            return false;
        };

        findFirst ({});
    }

private:
    GraphExplorer& owner;
    juce::String id;
};

// ---------------------------------------------------------------------------

GraphExplorer::GraphExplorer (gallium::Project& projectToShow) : project (projectToShow)
{
    titleLabel.setText ("Graphs", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (13.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (titleLabel);

    tree.setRootItemVisible (false);
    tree.setDefaultOpenness (true);
    tree.setIndentSize (14);
    tree.setColour (juce::TreeView::backgroundColourId, juce::Colours::transparentBlack);
    tree.setColour (juce::TreeView::linesColourId, juce::Colour (0xff3a3a46));
    addAndMakeVisible (tree);

    rebuild();
    startTimerHz (3);
}

GraphExplorer::~GraphExplorer()
{
    stopTimer();
    tree.setRootItem (nullptr); // before rootItem is destroyed
}

void GraphExplorer::navigateAsync (const gallium::GraphPath& path)
{
    // Deferred: navigating rebuilds this tree (the highlight moves), which
    // would delete the very item whose click handler is still running.
    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<GraphExplorer> (this), path]
    {
        if (safeThis != nullptr && safeThis->onNavigate)
            safeThis->onNavigate (path);
    });
}

void GraphExplorer::setCurrentPath (const gallium::GraphPath& path)
{
    if (path == currentPath)
        return;

    // Only the highlight moves -- the rows themselves are unchanged, so
    // repaint rather than rebuild. (Rebuilding here was the crash: this
    // runs while the mouse button that clicked a row is often still held.
    // See rebuild().)
    currentPath = path;
    tree.repaint();
    repaint();
}

void GraphExplorer::refresh()
{
    if (computeSummary() != lastSummary)
        rebuild();
    else
        tree.repaint();
}

bool GraphExplorer::isMouseHeldInTree() const
{
    for (auto& source : juce::Desktop::getInstance().getMouseSources())
        if (source.isDragging())
            if (auto* under = source.getComponentUnderMouse())
                if (&tree == under || tree.isParentOf (under))
                    return true;

    return false;
}

juce::String GraphExplorer::computeSummary() const
{
    juce::String summary = project.getRootName();

    std::function<void (const gallium::GraphPath&)> walk = [&] (const gallium::GraphPath& at)
    {
        for (auto& id : childSubgraphIds (project, at))
        {
            auto childPath = at;
            childPath.add (id);
            summary << "|" << childPath.joinIntoString ("/") << "=" << project.getDisplayName (childPath)
                    << ":" << (int) project.getStatus (childPath);
            walk (childPath);
        }
    };
    walk ({});

    for (auto* def : project.getLibrary().getSavedSortedByName())
        summary << "|saved:" << def->id << "=" << def->name << ":" << project.countInstances (def->id);

    return summary;
}

void GraphExplorer::rebuild()
{
    // Never delete rows while a mouse button is held on one: JUCE's
    // TreeView deliberately keeps the row component under a held mouse
    // alive across a rebuild, still pointing at its (now deleted) item --
    // a use-after-free that crashed the host. Retried by the timer once
    // the button is released.
    if (isMouseHeldInTree())
    {
        lastSummary = {}; // forces the timer to rebuild as soon as it's safe
        return;
    }

    const auto openness = tree.getOpennessState (true);

    tree.setRootItem (nullptr);

    auto root = std::make_unique<HeaderItem> ("root");

    root->addSubItem (new GraphItem (*this, {}));

    const auto saved = project.getLibrary().getSavedSortedByName();
    auto* savedHeader = new HeaderItem ("Saved Graphs");
    for (auto* def : saved)
        savedHeader->addSubItem (new SavedGraphItem (*this, def->id));
    root->addSubItem (savedHeader);

    rootItem = std::move (root);
    tree.setRootItem (rootItem.get());

    if (openness != nullptr)
        tree.restoreOpennessState (*openness, true);

    lastSummary = computeSummary();
    repaint();
}

void GraphExplorer::timerCallback()
{
    if (computeSummary() != lastSummary)
        rebuild();
}

void GraphExplorer::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff18181d));
    g.setColour (juce::Colour (0xff333340));
    g.drawVerticalLine (getWidth() - 1, 0.0f, (float) getHeight());
}

void GraphExplorer::resized()
{
    auto area = getLocalBounds().reduced (6, 4);
    titleLabel.setBounds (area.removeFromTop (24));
    tree.setBounds (area);
}

} // namespace gallium::editor
