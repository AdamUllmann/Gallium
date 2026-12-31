#pragma once

#include <JuceHeader.h>
#include "ModeToggle.h"
#include "NodeGraphEditor.h"
#include "MacroToolbar.h"
#include "ConfirmationOverlay.h"
#include "OutputMeter.h"
#include "GraphExplorer.h"
#include "KeepPanel.h"
#include "Logo.h"
#include "SkinManager.h"
#include "SettingsPanel.h"
#include "PatchBrowser.h"
#include "PedalboardView.h"
#include "EffectBrowser.h"
#include "../Graph/Project.h"
#include "../Graph/Resample.h"
#include "../Graph/Sounds.h"
#include "../MacroParameterPool.h"

#include <functional>
#include <map>
#include <memory>

namespace gallium::editor
{

/**
    The whole editor: the toolbar (Graphs toggle, New/Load/Save, the
    breadcrumb of where you are, the Node/Text toggle), the collapsible
    graph explorer on the left (see GraphExplorer), the macro toolbar, and
    either the node canvas or a plain-text view of the graph being shown.

    WHICH GRAPH: the panel always shows exactly one graph -- the root, or
    a subgraph reached through a GraphPath (the Subgraph nodes passed
    through on the way down). Opening one (a Subgraph node's "Open"
    button, a row in the explorer, a breadcrumb segment) rebuilds the
    canvas and macro toolbar for that graph (showGraph()); each graph
    remembers its own pan/zoom while the editor is open. Inside a
    subgraph:
      - the macro toolbar shows *that* graph's macros, which are the
        knobs on its Subgraph node -- a knob turned here sets that node's
        socket, and these macros never take a host automation slot;
      - an Audio Out can't be added (only the root's reaches the host).

    EDITS: every edit -- from the canvas, the macro toolbar or text mode --
    goes through handleGraphEdited(), and a 4 Hz timer covers the ones that
    don't announce themselves (a knob turn, a rename typed into a Graph
    Input). Both run Project::detectEdits() on the current path, which
    forks a linked instance that's been changed and rebuilds Subgraph node
    sockets to match their inner graph, then republish the audio engine.

    SAVING (the Save menu):
      - Save Project...: the bundle file plus the project folder next to
        it -- see Project's own class comment for both layouts.
      - Save Graph... (in a subgraph): saves the graph you're in as a
        named, reusable graph -- under a new name if it's a modified copy
        of a saved one, since a saved graph never changes.
      - Revert to Saved Graph: throws away a modified copy's edits.
      - Export This Graph...: one self-contained file with just this graph
        and the graphs it uses.
      - Rename This Graph...
    Load accepts any of those files, or a patch from before subgraphs.

    Text mode, New and Load keep the confirmations they always had.

    PACKS of patches (Graph/PackLibrary.h) are added by dropping one
    anywhere here, with the patch browser's button or with Load, or by
    putting the file in the packs folder.
*/
class GraphEditorPanel : public juce::Component,
                         public juce::FileDragAndDropTarget,
                         private juce::Timer
{
public:
    GraphEditorPanel (gallium::Project& projectToEdit, std::function<void()> onGraphChangedCallback, gallium::MacroParameterPool& macroParameterPoolToUse);
    ~GraphEditorPanel() override;

    /** Adds the packs in `files`, asking first about any that would replace one already there. */
    void addPacks (const juce::Array<juce::File>& files);

    void resized() override;
    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;

    // Dropping a pack (or several) adds it.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /** Rebuilds everything from the project (staying in the same graph if it still exists) and switches to Node mode -- for any change this panel didn't make itself (a host state restore -- see PluginProcessor::setStateInformation()). */
    void refreshFromGraph();

    /** After an undo or redo: rebuilds the graph on screen from the project,
        keeping the zoom and position of every graph and staying in the
        same subgraph (or the nearest one that still exists), and shows
        `status` ("Undo: Moved Filter"). */
    void refreshAfterUndo (const juce::String& status);

    /** The toolbar's Undo and Redo buttons: what they'd undo or redo ("Moved Filter"), or empty when there's nothing. */
    void setUndoState (const juce::String& undoWhat, bool canUndo, const juce::String& redoWhat, bool canRedo);
    std::function<void()> onUndo, onRedo;

    /** For Resample: the last key played (-1: none yet), and making whatever
        recordings the patch needs before returning. The editor says how. */
    std::function<int()> getLastKey;

    /** What's wrong with the sound, for the canvas to say, or an empty string. */
    std::function<juce::String()> getTrouble;
    std::function<void()> makeRecordings;

    /** Keep that -- the editor connects it to what's been heard. */
    KeepPanel& getKeepPanel() noexcept { return keepPanel; }

    /** The toolbar's output meter -- the editor gives it a source of readings. */
    OutputMeter& getOutputMeter() noexcept { return outputMeter; }

    /** True while something on top takes the keyboard -- a confirmation,
        Settings, or the text view (which has its own undo) -- so Ctrl+Z
        is left alone. */
    bool isShowingOverlayOrText() const;

    /** Opens the graph at `path` (or the nearest ancestor of it that still exists). */
    void showGraph (const gallium::GraphPath& path);

    /** The skin changed: picks up its text-view font and shows any problems reading it. */
    void skinChanged();

    /** Switches to the Board or Graph view (Text asks first: see requestView()). */
    void showView (ModeToggle::View view);

    /** Says which sounds the patch should play but can't find, unless that's been said already. */
    void tellAboutMissingSounds();

    /** The view changed (to remember it while the plugin is open -- see GalliumAudioProcessor::editorView). */
    std::function<void (ModeToggle::View)> onViewChanged;

private:
    class Breadcrumb;

    void timerCallback() override;

    gallium::NodeGraph& currentGraph() const;
    bool isInSubgraph() const noexcept { return ! currentPath.isEmpty(); }

    /** The one place every edit is reported -- see the class comment. */
    void handleGraphEdited();
    void afterEditCheck (const gallium::Project::EditCheck& check);
    void showGraphAsync (const gallium::GraphPath& path);

    /** "Resample" was chosen: a Sampler takes the place of `sound`, playing a recording of it. */
    void resampleSound (const gallium::resample::Sound& sound);

    /** Keep that made a Sampler of `sound`: into the main graph with it. */
    void addKept (const KeepPanel::Take::Audio& sound, int key);

    void setStatus (const juce::String& text, bool lasting = false);
    int statusNumber = 0; // which setStatus() is showing, so an old one's timer doesn't clear a newer one

    // -- Views: Board, Graph, Text --

    /** The toggle was clicked. */
    void requestView (ModeToggle::View requested);
    /** Shows `newView` and hides the others; the toggle follows. */
    void setView (ModeToggle::View newView, bool animate);
    /** Each view's components shown or hidden to match `view`. */
    void applyView();
    ModeToggle::View view = ModeToggle::View::graph;

    void switchToTextMode();
    /** Calls `then`, asking first if the text view has changes in it that haven't been applied. */
    void leaveText (std::function<void()> then);
    juce::String textAsShown; // what the text view was given to show
    gallium::sounds::Shown soundsInText; // and what the names of the sounds in it mean

    // -- Effects (Graph/EffectLibrary.h) and the chain before Audio Out (Graph/EffectChain.h) --

    /** A built-in effect, added to the project as a saved graph: its definition id, or empty (and the error shown). */
    juce::String importEffect (int effectIndex);
    void addEffectAt (int effectIndex, juce::Point<float> worldPos);
    void addEffectToChain (int effectIndex, int chainIndex);
    void requestAddEffectToChain (int chainIndex);
    void requestRemovePedal (const juce::String& nodeId);
    void movePedal (const juce::String& nodeId, int newIndex);
    void pinKnob (const juce::String& nodeId, int inputIndex);
    /** After the board (or Add Effect) rewired the main graph: the engine, the hidden canvas, the explorer and the board catch up. */
    void afterChainEdit();
    int pendingChainIndex = -1;
    void applyText();
    void regenerateTextFromGraph();
    void requestDeleteMacro (const juce::String& macroId, const juce::String& macroName);
    void requestDeleteNode (const juce::String& nodeId, const juce::String& nodeName);
    /** The Delete key on a selection: one node asks as requestDeleteNode does, several ask once for all of them. */
    void requestDeleteNodes (const juce::StringArray& nodeIds);

    // -- New / Load / Save --

    void requestNew();
    void performNew();

    void requestLoad();
    void showLoadFileChooser();
    /** `saveBackThere` false: Save starts a new file in your patches folder, rather than offering to write over this one. */
    void performLoad (const juce::File& file, bool saveBackThere = true);

    /** Loads a project from text -- a built-in demo, from the patch browser. */
    void performLoadText (const juce::String& name, const juce::String& text);

    // The patch browser's "Loaded" mark. Every patch loaded from it is
    // remembered by project name, so an undo or redo back to one of them
    // puts the mark back on it (and anything else clears it).
    void markLoaded (const juce::String& key);
    std::map<juce::String, juce::String> loadedKeysByName;

    // -- Packs --

    void showAddPackChooser();
    void addWaitingPacks(); // put in one of the folders by hand (packs::waiting())
    /** Opens a patch somebody sent as a file of its own (packs::writePatch()), once that's confirmed. */
    void openShared (std::shared_ptr<gallium::packs::Unpacked> from, const gallium::packs::Pack& pack);
    void requestSavePackFile (const gallium::packs::Pack& pack);
    void requestRemovePack (const gallium::packs::Pack& pack);
    bool packOverWindow = false; // one is being dragged over: say what dropping it does

    void showSaveMenu();
    void requestNewSkin();
    void showInstallSkinChooser();
    void showGraphMenu (const gallium::GraphPath& path, juce::Point<int> screenPos);
    void showSavedGraphMenu (const juce::String& definitionId, juce::Point<int> screenPos);

    void requestSaveProject();
    void requestSaveToShare();
    void requestSaveGraph (const gallium::GraphPath& path);
    void requestRevert (const gallium::GraphPath& path);
    void requestExportGraph (const gallium::GraphPath& path);
    void requestRenameGraph (const gallium::GraphPath& path);
    void requestRenameSavedGraph (const juce::String& definitionId);
    void requestDeleteSavedGraph (const juce::String& definitionId);
    void requestReplaceEverywhere (const juce::String& fromId, const juce::String& toId);

    /** For a node linked to a saved graph that was saved from an edited copy of another one: that original, if anything still uses it. */
    juce::String originalStillInUse (const gallium::GraphPath& path) const;

    void requestNewGraphAt (juce::Point<float> worldPos);
    void requestImportGraphAt (juce::Point<float> worldPos);

    void showError (const juce::String& title, const juce::String& message);

    /**
        Replaces `target`'s nodes and macros with `parsedGraph`'s. For the
        root graph (isRoot), handles the macro-parameter-pool bookkeeping
        around destroying the old macros; a subgraph's macros never hold
        host slots. Doesn't notify or refresh -- callers do.
    */
    void replaceGraphContents (gallium::NodeGraph& target, const gallium::NodeGraph& parsedGraph, bool isRoot);

    void layoutToolbar (juce::Rectangle<int> row);

    gallium::Project& project;
    gallium::MacroParameterPool& macroParameterPool;
    std::function<void()> notifyEngine;

    gallium::GraphPath currentPath;
    std::map<juce::String, NodeGraphEditor::ViewState> viewStates;

    logo::Button logoButton;
    juce::TextButton explorerButton { "Graphs" };
    juce::TextButton newButton { "New" };
    juce::TextButton loadFileButton { "Load" };
    juce::TextButton saveFileButton { "Save" };
    juce::TextButton undoButton, redoButton;
    OutputMeter outputMeter;
    std::unique_ptr<Breadcrumb> breadcrumb;
    juce::Label statusLabel;
    juce::TextButton settingsButton { "Settings" };
    SettingsPanel settingsPanel;
    juce::TextButton patchesButton { "Patches" };
    PatchBrowser patchBrowser;
    juce::TextButton keepButton { "Keep that" };
    KeepPanel keepPanel;

    juce::SharedResourcePointer<gallium::skin::SkinManager> skins;
    bool showingSkinWarning = false;

    ModeToggle modeToggle;
    PedalboardView board;
    EffectBrowser effectBrowser;
    GraphExplorer explorer;
    bool explorerVisible = true;

    // Recreated by showGraph() for whichever graph is shown. The macro
    // toolbar holds a reference to the canvas's MacroLinkController, so
    // it's always destroyed first.
    std::unique_ptr<NodeGraphEditor> nodeEditor;
    std::unique_ptr<MacroToolbar> macroToolbar;

    juce::TextEditor textEditor;
    juce::TextButton saveButton { "Save and apply" };
    juce::Label errorLabel;

    juce::String pendingMacroDeleteId;
    juce::StringArray pendingNodeDeleteIds;

    // juce::FileChooser has to stay alive for the duration of its own
    // async dialog -- see Editor/SamplerNodeComponent.h's own comment on
    // the identical pattern there (including the SafePointer discipline
    // its own async callbacks need on top of this).
    std::unique_ptr<juce::FileChooser> fileChooser;
    juce::File lastProjectFile;

    // Kept on top of everything: re-raised whenever showGraph() adds new children.
    ConfirmationOverlay confirmOverlay;

    static constexpr int margin = 16; // round everything, but not round the dialogs: those dim the whole window
    static constexpr int explorerWidth = 230;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphEditorPanel)
};

} // namespace gallium::editor
