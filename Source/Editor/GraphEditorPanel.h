#pragma once

#include <JuceHeader.h>
#include "ModeToggle.h"
#include "NodeGraphEditor.h"
#include "MacroToolbar.h"
#include "ConfirmationOverlay.h"
#include "../Graph/NodeGraph.h"
#include "../MacroParameterPool.h"

#include <functional>
#include <memory>
namespace gallium::editor
{

/**
    Owns the toolbar -- New/Load/Save (to a JSON file on disk) on the
    left, the "{;} | Graph" toggle on the right -- and switches between
    the node canvas (NodeGraphEditor) and a plain-text view of the same
    graph.

    Text <-> graph conversion goes entirely through Graph/GraphText.* --
    parseGraphFromText()/serializeGraphToText() -- which never touch the
    live graph; this class is what actually commits a successful parse into
    it (performSave()), which is what guarantees a bad paste leaves the
    running patch untouched: nothing here mutates `graph` until parsing has
    already fully succeeded.

    Load/Save go through Graph/GraphState.h instead -- serializeGraphState()/
    parseGraphState() -- not GraphText's own plain format, specifically so
    a saved file round-trips node positions/sizes and macro host-parameter
    slots, not just structure; see GraphState.h's own comment for why that
    distinction exists at all. replaceGraphContents() is the one place
    that actually commits a parsed graph (from either source) into the
    live one, shared by performSave() and performLoad() so the macro-
    parameter-pool slot bookkeeping (clear before the old macros are
    destroyed, reconcile for the new ones) only has one implementation to
    keep correct.

    Three separate confirmations exist, all by explicit design: switching
    Node -> Text warns that saving from text view will regenerate node
    layout; Save (the text-mode one) warns again, more specifically, right
    before actually doing it; New and Load both warn that they replace the
    entire current graph, since either could discard real, unsaved work.
    Text -> Node (going back without saving) needs no warning -- the live
    graph is never touched by merely viewing or editing text, only Save
    touches it, so there's nothing to lose by backing out.
*/
class GraphEditorPanel : public juce::Component
{
public:
    GraphEditorPanel (gallium::NodeGraph& graphToDisplay, std::function<void()> onGraphChangedCallback, gallium::MacroParameterPool& macroParameterPoolToUse);

    void resized() override;

    /** Refreshes the node canvas and macro toolbar to match whatever's
        currently in `graph`, and switches to Node mode if currently
        showing text -- for any external change to `graph` this panel
        didn't itself make (currently: a host-driven state restore, see
        PluginProcessor::setStateInformation()), the same refresh
        performSave() already does for its own, in-panel edits. */
    void refreshFromGraph();

private:
    void requestSwitchToTextMode();
    void switchToTextModeConfirmed();
    void switchToNodeMode();
    void requestSave();
    void performSave();
    void regenerateTextFromGraph();
    void requestDeleteMacro (const juce::String& macroId, const juce::String& macroName);
    void requestDeleteNode (const juce::String& nodeId, const juce::String& nodeName);

    // -- New/Load/Save to a JSON file on disk --

    void requestNew();
    void performNew();

    void requestLoad();
    void showLoadFileChooser();
    void performLoad (const juce::File& file);

    void requestSaveToFile();

    /** Replaces `graph`'s entire contents with `parsedGraph`'s own nodes
        and macros, handling the macro-parameter-pool slot bookkeeping
        correctly around the destruction of whatever macros `graph`
        already had -- shared by performSave() (a text-mode commit) and
        performLoad() (a file load), the only two places this class ever
        replaces the graph wholesale. Does not call onGraphChanged() or
        refresh the UI itself -- callers do that afterward, since exactly
        when/whether to (e.g. performLoad() only reaches this after its
        own file-read/parse has already succeeded) differs per caller. */
    void replaceGraphContents (const gallium::NodeGraph& parsedGraph);

    gallium::NodeGraph& graph;
    gallium::MacroParameterPool& macroParameterPool;
    std::function<void()> onGraphChanged;

    juce::TextButton newButton { "New" };
    juce::TextButton loadFileButton { "Load" };
    juce::TextButton saveFileButton { "Save" };

    ModeToggle modeToggle;
    NodeGraphEditor nodeEditor;
    MacroToolbar macroToolbar;

    juce::TextEditor textEditor;
    juce::TextButton saveButton { "Save & Apply" };
    juce::Label errorLabel;

    // Set just before confirmOverlay is shown for a macro or node deletion,
    // read back in the confirm callback -- confirmOverlay itself only
    // carries a plain bool result, not which macro/node prompted it. Only
    // one of the two is ever meaningful at a time (whichever deletion is
    // actually pending), matching how confirmOverlay itself can only ever
    // be showing one prompt at once.
    juce::String pendingMacroDeleteId;
    juce::String pendingNodeDeleteId;

    // juce::FileChooser has to stay alive for the duration of its own
    // async dialog -- see Editor/SamplerNodeComponent.h's own comment on
    // the identical pattern there (including the SafePointer discipline
    // its own async callbacks need on top of this). Shared by both
    // showLoadFileChooser() and requestSaveToFile() -- only one file
    // dialog is ever realistically open at once.
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Declared last so it's added last (top of z-order) and paints over
    // everything else above when shown.
    ConfirmationOverlay confirmOverlay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphEditorPanel)
};

} // namespace gallium::editor
