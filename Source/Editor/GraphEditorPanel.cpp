#include "GraphEditorPanel.h"
#include "../Graph/GraphText.h"
#include "../Graph/GraphState.h"
#include "../Graph/DefaultPatch.h"

namespace gallium::editor
{

GraphEditorPanel::GraphEditorPanel (gallium::NodeGraph& graphToDisplay, std::function<void()> onGraphChangedCallback, gallium::MacroParameterPool& macroParameterPoolToUse)
    : graph (graphToDisplay),
      macroParameterPool (macroParameterPoolToUse),
      onGraphChanged (onGraphChangedCallback),
      nodeEditor (graphToDisplay, onGraphChangedCallback),
      macroToolbar (graphToDisplay, nodeEditor.getLinkController(), macroParameterPoolToUse)
{
    newButton.setTooltip ("Clear the graph, leaving just an Audio Out node");
    newButton.onClick = [this] { requestNew(); };
    addAndMakeVisible (newButton);

    loadFileButton.setTooltip ("Load a patch from a JSON file on disk");
    loadFileButton.onClick = [this] { requestLoad(); };
    addAndMakeVisible (loadFileButton);

    saveFileButton.setTooltip ("Save the current patch to a JSON file on disk");
    saveFileButton.onClick = [this] { requestSaveToFile(); };
    addAndMakeVisible (saveFileButton);

    addAndMakeVisible (modeToggle);
    modeToggle.setTextMode (false, false); // explicit initial state: Nodes, no animation -- see ModeToggle.h, its logical and visual defaults don't agree on their own
    modeToggle.onToggle = [this] (bool wantsTextMode)
    {
        if (wantsTextMode)
            requestSwitchToTextMode();
        else
            switchToNodeMode();
    };

    // A macro's colour (or removal) changed something a port dot's own
    // paint() -- and every MacroLinkableSlider's own overlay -- reads, so
    // repaint so that's reflected immediately rather than waiting for
    // some unrelated canvas repaint to happen to catch it.
    macroToolbar.onMacrosChanged = [this] { nodeEditor.repaint(); };

    macroToolbar.onRequestDeleteConfirmation = [this] (const juce::String& macroId, const juce::String& macroName)
    {
        requestDeleteMacro (macroId, macroName);
    };
    addAndMakeVisible (macroToolbar);

    nodeEditor.onRequestDeleteNodeConfirmation = [this] (const juce::String& nodeId, const juce::String& nodeName)
    {
        requestDeleteNode (nodeId, nodeName);
    };
    addAndMakeVisible (nodeEditor);

    textEditor.setMultiLine (true, true);
    textEditor.setReturnKeyStartsNewLine (true);
    textEditor.setTabKeyUsedAsCharacter (true);
    textEditor.setFont (juce::Font (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
    textEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1c1c22));
    addChildComponent (textEditor); // added, but hidden until text mode is entered

    saveButton.onClick = [this] { requestSave(); };
    addChildComponent (saveButton);

    errorLabel.setFont (juce::Font (13.0f));
    errorLabel.setJustificationType (juce::Justification::topLeft);
    errorLabel.setColour (juce::Label::textColourId, juce::Colours::orangered);
    addChildComponent (errorLabel);

    addChildComponent (confirmOverlay); // last: on top when shown; starts hidden
}

void GraphEditorPanel::resized()
{
    confirmOverlay.setBounds (getLocalBounds());

    auto area = getLocalBounds();

    auto toggleRow = area.removeFromTop (36);
    modeToggle.setBounds (toggleRow.removeFromRight (140));

    newButton.setBounds (toggleRow.removeFromLeft (56));
    toggleRow.removeFromLeft (6);
    loadFileButton.setBounds (toggleRow.removeFromLeft (56));
    toggleRow.removeFromLeft (6);
    saveFileButton.setBounds (toggleRow.removeFromLeft (56));

    area.removeFromTop (8);

    // 100px, not a smaller round number: MacroWidget's own internal layout
    // (name row, gap, rotary, gap, bottom row, all inside this toolbar's
    // own reduced(6) and the widget's own reduced(4)) has about 60px of
    // fixed-height chrome before the rotary knob gets anything at all --
    // verified this arithmetic numerically before picking this number,
    // after an earlier, smaller height here left the knob just 4px tall.
    macroToolbar.setBounds (area.removeFromTop (100));
    area.removeFromTop (8);

    nodeEditor.setBounds (area);

    auto errorRow = area.removeFromBottom (44);
    errorLabel.setBounds (errorRow);
    area.removeFromBottom (4);

    auto saveRow = area.removeFromBottom (32);
    saveButton.setBounds (saveRow.removeFromRight (150));
    area.removeFromBottom (8);

    textEditor.setBounds (area);
}

void GraphEditorPanel::requestDeleteMacro (const juce::String& macroId, const juce::String& macroName)
{
    pendingMacroDeleteId = macroId;

    confirmOverlay.show (
        "Delete macro \"" + macroName + "\"?",
        "Every parameter currently attached to this macro reverts to its own plain constant value and default colour. This can't be undone.",
        "Delete",
        [this] (bool confirmed)
        {
            if (confirmed)
                macroToolbar.deleteMacroConfirmed (pendingMacroDeleteId);
            pendingMacroDeleteId.clear();
        });
}

void GraphEditorPanel::requestDeleteNode (const juce::String& nodeId, const juce::String& nodeName)
{
    pendingNodeDeleteId = nodeId;

    confirmOverlay.show (
        "Delete \"" + nodeName + "\"?",
        "Every connection to or from this node is removed along with it. This can't be undone.",
        "Delete",
        [this] (bool confirmed)
        {
            if (confirmed)
                nodeEditor.deleteNodeConfirmed (pendingNodeDeleteId);
            pendingNodeDeleteId.clear();
        });
}

void GraphEditorPanel::requestSwitchToTextMode()
{
    confirmOverlay.show (
        "Switch to text view?",
        "Text view shows the graph's structure only, not how you've arranged "
        "nodes on the canvas. Saving from text view rebuilds the graph and "
        "lays every node out fresh -- any manual arrangement will be lost.",
        "Switch to Text",
        [this] (bool confirmed)
        {
            if (confirmed)
                switchToTextModeConfirmed();
            else
                modeToggle.setTextMode (false, false); // snap back, no animation needed for a cancelled request
        });
}

void GraphEditorPanel::switchToTextModeConfirmed()
{
    regenerateTextFromGraph();

    modeToggle.setTextMode (true, true);
    nodeEditor.setVisible (false);
    textEditor.setVisible (true);
    saveButton.setVisible (true);
    errorLabel.setVisible (false);
}

void GraphEditorPanel::switchToNodeMode()
{
    modeToggle.setTextMode (false, true);
    nodeEditor.setVisible (true);
    textEditor.setVisible (false);
    saveButton.setVisible (false);
    errorLabel.setVisible (false);
}

void GraphEditorPanel::regenerateTextFromGraph()
{
    textEditor.setText (gallium::serializeGraphToText (graph), juce::dontSendNotification);
}

void GraphEditorPanel::requestSave()
{
    confirmOverlay.show (
        "Save and apply changes?",
        "This rebuilds the node graph from the text below and applies it "
        "immediately. If the text doesn't parse, nothing changes and you'll "
        "see why below instead. If it does parse, node layout is regenerated "
        "-- any manual arrangement from before switching to text view is "
        "replaced.",
        "Save & Apply",
        [this] (bool confirmed)
        {
            if (confirmed)
                performSave();
        });
}

void GraphEditorPanel::performSave()
{
    auto parsed = gallium::parseGraphFromText (textEditor.getText());

    if (! parsed.success)
    {
        errorLabel.setText (parsed.error, juce::dontSendNotification);
        errorLabel.setVisible (true);
        return; // graph is untouched -- parseGraphFromText never mutates it
    }

    errorLabel.setVisible (false);

    replaceGraphContents (*parsed.graph);

    if (onGraphChanged)
        onGraphChanged();

    refreshFromGraph();
}

void GraphEditorPanel::replaceGraphContents (const gallium::NodeGraph& parsedGraph)
{
    // Before graph.clear() below destroys the current macros: clears
    // every slot in the pool first, so the audio thread's own
    // syncFromHost() can never dereference one of them after they're
    // gone -- see MacroParameterPool::clearAllSlots()'s own comment.
    macroParameterPool.clearAllSlots();

    graph.clear();
    for (auto& n : parsedGraph.getNodes())
        graph.addNode (n);
    for (auto& m : parsedGraph.getMacros())
        graph.addMacro (m);

    // Assigns a fresh hostSlot to any macro that came in without one
    // (parseGraphFromText()'s own schema doesn't carry it at all -- see
    // Macro::hostSlot's own comment for why) or with one that's missing/
    // out of range/collided with another macro's (parseGraphState()'s
    // own schema does carry it, but a hand-edited or foreign file could
    // still have something invalid there), and republishes the pool's
    // slot map to match -- which also repopulates everything
    // clearAllSlots() above just cleared for any macro that already had
    // a valid one and survived this round-trip unchanged.
    macroParameterPool.reconcileSlots (graph);
}

void GraphEditorPanel::refreshFromGraph()
{
    nodeEditor.refreshFromGraph();
    macroToolbar.refreshFromGraph();
    switchToNodeMode();
}

void GraphEditorPanel::requestNew()
{
    confirmOverlay.show (
        "Start a new, empty patch?",
        "This replaces the entire current graph with a single Audio Out node. Any unsaved work will be lost. This can't be undone.",
        "New",
        [this] (bool confirmed)
        {
            if (confirmed)
                performNew();
        });
}

void GraphEditorPanel::performNew()
{
    // Same macro-slot discipline replaceGraphContents() documents -- see
    // its own comment -- but there's no parsed source graph to pull
    // nodes/macros from here, just resetGraphToDefaultPatch()'s own
    // single node (which has no macros at all), so this doesn't go
    // through that shared helper.
    macroParameterPool.clearAllSlots();
    gallium::resetGraphToDefaultPatch (graph);

    if (onGraphChanged)
        onGraphChanged();

    refreshFromGraph();
}

void GraphEditorPanel::requestLoad()
{
    confirmOverlay.show (
        "Load a different patch?",
        "This replaces the entire current graph with whatever's in the file you pick. Any unsaved work will be lost. This can't be undone.",
        "Load",
        [this] (bool confirmed)
        {
            if (confirmed)
                showLoadFileChooser();
        });
}

void GraphEditorPanel::showLoadFileChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Load patch...", juce::File(), "*.json");
    const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    // A named local, not `this` captured directly inside the async
    // callback's own init-capture below -- see Editor/SamplerNodeComponent.cpp's
    // own comment on the specific shape that reliably breaks MSVC (a
    // lambda's init-capture constructing a SafePointer from `this`,
    // where that lambda is itself nested inside another lambda that
    // already captured [this]). This method's own body isn't lexically
    // nested inside another lambda at all -- it's a plain member
    // function, merely *called from* requestLoad()'s confirm callback
    // rather than written inside it -- so this specific case wouldn't
    // actually hit that bug regardless. Matching the same defensive
    // shape everywhere costs nothing and removes the question entirely
    // rather than relying on that distinction being reasoned through
    // correctly next time this pattern gets copied somewhere new.
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (flags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled

        safeThis->performLoad (file);
    });
}

void GraphEditorPanel::performLoad (const juce::File& file)
{
    const auto text = file.loadFileAsString();
    auto parsed = gallium::parseGraphState (text);

    if (! parsed.success)
    {
        confirmOverlay.showMessage (
            "Couldn't load patch",
            "\"" + file.getFileName() + "\" couldn't be loaded:\n" + parsed.error,
            "OK", nullptr);
        return;
    }

    replaceGraphContents (*parsed.graph);

    if (onGraphChanged)
        onGraphChanged();

    refreshFromGraph();
}

void GraphEditorPanel::requestSaveToFile()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Save patch as...", juce::File(), "*.json");
    const int flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting;

    // See showLoadFileChooser()'s own comment on why this named local,
    // not `this` captured inline, even though this method's own body
    // isn't nested inside another lambda either.
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (flags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled

        if (file.getFileExtension().isEmpty())
            file = file.withFileExtension ("json");

        const auto json = gallium::serializeGraphState (safeThis->graph);

        if (! file.replaceWithText (json))
        {
            safeThis->confirmOverlay.showMessage (
                "Couldn't save patch",
                "Failed to write to \"" + file.getFullPathName()
                    + "\" -- check that the location is writable and there's enough disk space.",
                "OK", nullptr);
        }
    });
}

} // namespace gallium::editor
