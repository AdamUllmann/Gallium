#include "GraphEditorPanel.h"
#include "StartingPatch.h"
#include "MenuPlacement.h"
#include "NoteBox.h"
#include "Skin.h"
#include "../Graph/Arrange.h"
#include "../Graph/GraphText.h"
#include "../Graph/GraphState.h"
#include "../Graph/DefaultPatch.h"
#include "../Graph/PatchLibrary.h"
#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/SubgraphNode.h"
#include "../Graph/EffectChain.h"
#include "../Graph/EffectLibrary.h"

namespace gallium::editor
{

namespace
{
    // Delete confirmations say how to take it back.
   #if JUCE_MAC
    const juce::String undoHint = "Cmd+Z undoes it.";
   #else
    const juce::String undoHint = "Ctrl+Z undoes it.";
   #endif
}

// ---------------------------------------------------------------------------
// Breadcrumb: "Main > Filter Bank > Band", each segment clickable.

class GraphEditorPanel::Breadcrumb : public juce::Component
{
public:
    explicit Breadcrumb (GraphEditorPanel& ownerPanel) : owner (ownerPanel) {}

    void update()
    {
        buttons.clear();
        separators.clear();

        const auto& path = owner.currentPath;
        for (int depth = 0; depth <= path.size(); ++depth)
        {
            gallium::GraphPath prefix;
            for (int i = 0; i < depth; ++i)
                prefix.add (path[i]);

            if (depth > 0)
            {
                auto sep = std::make_unique<juce::Label> (juce::String(), juce::String::fromUTF8 ("\xe2\x80\xba")); // ›
                sep->getProperties().set ("skinColour", "textDim");
                sep->setJustificationType (juce::Justification::centred);
                addAndMakeVisible (*sep);
                separators.push_back (std::move (sep));
            }

            auto name = owner.project.getDisplayName (prefix);
            const auto status = owner.project.getStatus (prefix);
            if (status == gallium::Project::Status::modified)
                name += "  (modified)";
            else if (status == gallium::Project::Status::unsaved)
                name += "  (unsaved)";

            auto b = std::make_unique<juce::TextButton> (name);
            const bool isLast = depth == path.size();
            b->getProperties().set ("skinRole", isLast ? "crumbCurrent" : "crumb");
            b->setTooltip (isLast ? "The graph you're editing" : "Go back up to this graph");
            b->onClick = [this, prefix] { owner.showGraphAsync (prefix); };
            addAndMakeVisible (*b);
            buttons.push_back (std::move (b));
        }

        resized();
    }

    void resized() override
    {
        auto area = getLocalBounds();
        size_t sepIndex = 0;

        for (size_t i = 0; i < buttons.size(); ++i)
        {
            if (i > 0 && sepIndex < separators.size())
                separators[sepIndex++]->setBounds (area.removeFromLeft (14));

            auto& b = *buttons[i];
            const int w = juce::jmin (220, b.getBestWidthForHeight (area.getHeight()) - 8);
            b.setBounds (area.removeFromLeft (juce::jmin (w, area.getWidth())));
        }
    }

private:
    GraphEditorPanel& owner;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::vector<std::unique_ptr<juce::Label>> separators;
};

// ---------------------------------------------------------------------------

GraphEditorPanel::GraphEditorPanel (gallium::Project& projectToEdit, std::function<void()> onGraphChangedCallback, gallium::MacroParameterPool& macroParameterPoolToUse)
    : project (projectToEdit),
      macroParameterPool (macroParameterPoolToUse),
      notifyEngine (std::move (onGraphChangedCallback)),
      board (projectToEdit),
      explorer (projectToEdit)
{
    explorerButton.setTooltip ("Show or hide the graph explorer");
    explorerButton.setClickingTogglesState (true);
    explorerVisible = gallium::settings::get().showExplorer;
    explorerButton.setToggleState (explorerVisible, juce::dontSendNotification);
    explorerButton.onClick = [this]
    {
        explorerVisible = explorerButton.getToggleState();
        explorer.setVisible (explorerVisible);
        resized();
    };
    addAndMakeVisible (explorerButton);

    patchesButton.setTooltip ("Browse the demo patches, your own and your packs");
    patchesButton.onClick = [this] { patchBrowser.show(); addWaitingPacks(); };
    addAndMakeVisible (patchesButton);

    newButton.setTooltip ("Start a new project. Settings > Editing says what it starts with");
    newButton.onClick = [this] { requestNew(); };
    addAndMakeVisible (newButton);

    loadFileButton.setTooltip ("Load a project, a graph or a patch from a file, or add a pack");
    loadFileButton.onClick = [this] { requestLoad(); };
    addAndMakeVisible (loadFileButton);

    saveFileButton.setTooltip ("Save the project, or the graph you're in");
    saveFileButton.onClick = [this] { showSaveMenu(); };
    addAndMakeVisible (saveFileButton);

    undoButton.onClick = [this] { if (onUndo) onUndo(); };
    redoButton.onClick = [this] { if (onRedo) onRedo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    setUndoState ({}, false, {}, false);

    addAndMakeVisible (outputMeter);

    breadcrumb = std::make_unique<Breadcrumb> (*this);
    addAndMakeVisible (*breadcrumb);

    statusLabel.setFont (juce::Font (juce::FontOptions (12.5f)));
    statusLabel.getProperties().set ("skinColour", "textSecondary");
    statusLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (statusLabel);

    settingsButton.setTooltip ("Skins, zooming and other settings for every project");
    settingsButton.onClick = [this] { settingsPanel.show(); };
    addAndMakeVisible (settingsButton);

    keepButton.setTooltip ("Go back over what you've just heard, and keep any of it");
    keepButton.onClick = [this] { keepPanel.open(); };
    addAndMakeVisible (keepButton);

    logoButton.setTooltip ("About Gallium");
    logoButton.onClick = [this] { settingsPanel.showAbout(); };
    addAndMakeVisible (logoButton);

    // Toolbar buttons: borderless, each with a small icon (GalliumLookAndFeel).
    const std::pair<juce::TextButton*, const char*> toolbarIcons[] = {
        { &explorerButton, "sidebar" }, { &patchesButton, "patches" }, { &newButton, "new" }, { &loadFileButton, "open" },
        { &saveFileButton, "save" }, { &keepButton, "keep" }, { &settingsButton, "gear" }, { &undoButton, "undo" }, { &redoButton, "redo" } };
    for (const auto& [button, icon] : toolbarIcons)
    {
        button->getProperties().set ("skinRole", "toolbar");
        button->getProperties().set ("icon", icon);
    }

    addAndMakeVisible (modeToggle);
    modeToggle.setView (view, false);
    modeToggle.onRequest = [this] (ModeToggle::View requested) { requestView (requested); };

    // The board: every change it asks for is an ordinary edit of the main graph.
    board.onAddEffect = [this] (int chainIndex) { requestAddEffectToChain (chainIndex); };
    board.onOpen = [this] (const juce::String& nodeId) { showGraph (gallium::GraphPath { nodeId }); };
    board.onRemove = [this] (const juce::String& nodeId) { requestRemovePedal (nodeId); };
    board.onMove = [this] (const juce::String& nodeId, int newIndex) { movePedal (nodeId, newIndex); };
    board.onPinKnob = [this] (const juce::String& nodeId, int inputIndex) { pinKnob (nodeId, inputIndex); };
    board.onTurnMacro = [this] (gallium::Macro& macro, float value) { if (macroToolbar != nullptr) macroToolbar->setMacroValue (macro, value); };
    board.onShowGraph = [this] { showView (ModeToggle::View::graph); };
    addChildComponent (board);

    effectBrowser.onChoose = [this] (int effectIndex) { addEffectToChain (effectIndex, pendingChainIndex); };

    explorer.onNavigate = [this] (const gallium::GraphPath& path) { leaveText ([this, path] { showGraph (path); }); };
    explorer.onGraphContextMenu = [this] (const gallium::GraphPath& path, juce::Point<int> pos) { showGraphMenu (path, pos); };
    explorer.onSavedGraphContextMenu = [this] (const juce::String& id, juce::Point<int> pos) { showSavedGraphMenu (id, pos); };
    addChildComponent (explorer);
    explorer.setVisible (explorerVisible); // see the "open the graph explorer" setting

    textEditor.setMultiLine (true, true);
    textEditor.setReturnKeyStartsNewLine (true);
    textEditor.setTabKeyUsedAsCharacter (true);
    textEditor.setFont (juce::Font (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
    addChildComponent (textEditor); // added, but hidden until text mode is entered

    saveButton.getProperties().set ("skinRole", "primary");
    saveButton.onClick = [this] { applyText(); };
    addChildComponent (saveButton);

    errorLabel.setFont (juce::Font (13.0f));
    errorLabel.setJustificationType (juce::Justification::topLeft);
    errorLabel.getProperties().set ("skinColour", "danger");
    addChildComponent (errorLabel);

    settingsPanel.onNewSkin = [this] { requestNewSkin(); };
    settingsPanel.onInstallSkin = [this] { showInstallSkinChooser(); };
    keepPanel.getName = [this] { return project.getRootName(); };
    keepPanel.onMakeSampler = [this] (std::shared_ptr<const KeepPanel::Take::Audio> sound, int key)
    {
        leaveText ([this, sound, key] { addKept (*sound, key); });
    };
    addChildComponent (keepPanel);

    addChildComponent (settingsPanel);  // over everything but the dialogs it opens; starts hidden

    patchBrowser.onLoad = [this] (const gallium::patches::Patch& patch)
    {
        // A tutorial is its nodes and the comments beside them, and the board
        // shows neither: go to the graph.
        if (patch.category == "Tutorials" && view != ModeToggle::View::graph)
            setView (ModeToggle::View::graph, true);

        if (patch.isBuiltIn())
            performLoadText (patch.name, patch.builtInText);
        else
            performLoad (patch.file, gallium::packs::referenceTo (patch.file).isEmpty()); // a pack's patches stay as they came
        markLoaded (patch.key());
    };
    patchBrowser.onAddPack = [this] { showAddPackChooser(); };
    patchBrowser.onLookForPacks = [this] { addWaitingPacks(); };
    patchBrowser.onSavePackFile = [this] (const gallium::packs::Pack& pack) { requestSavePackFile (pack); };
    patchBrowser.onRemovePack = [this] (const gallium::packs::Pack& pack) { requestRemovePack (pack); };
    addChildComponent (patchBrowser);
    addChildComponent (effectBrowser);

    addChildComponent (confirmOverlay); // last: on top when shown; starts hidden

    showGraph ({});
    startTimerHz (4);
}

GraphEditorPanel::~GraphEditorPanel()
{
    stopTimer();
    macroToolbar.reset(); // before the canvas whose link controller it references
    nodeEditor.reset();
}

gallium::NodeGraph& GraphEditorPanel::currentGraph() const
{
    if (auto* g = project.resolve (currentPath))
        return *g;
    return project.getRoot();
}

void GraphEditorPanel::paint (juce::Graphics& g)
{
    juce::ignoreUnused (g);
}

// -- Which graph is shown ------------------------------------------------------

void GraphEditorPanel::showGraphAsync (const gallium::GraphPath& path)
{
    // Navigation destroys the canvas -- deferred so a click handler inside
    // it (a Subgraph node's Open button, a breadcrumb button) has returned
    // before its component goes away.
    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), path]
    {
        if (safeThis != nullptr)
            safeThis->showGraph (path);
    });
}

void GraphEditorPanel::showGraph (const gallium::GraphPath& requestedPath)
{
    const auto path = project.truncateToValid (requestedPath);

    if (nodeEditor != nullptr)
        viewStates[currentPath.joinIntoString ("/")] = nodeEditor->getViewState();

    // Text that's been changed has been asked about by now -- see
    // leaveText(). The board only shows the main graph, so opening
    // a subgraph goes to the Graph view.
    if (view == ModeToggle::View::text || (view == ModeToggle::View::board && ! path.isEmpty()))
        setView (ModeToggle::View::graph, true);

    macroToolbar.reset();
    nodeEditor.reset();

    currentPath = path;
    auto& graph = currentGraph();

    NodeComponentContext context;
    context.project = &project;
    context.openSubgraph = [this] (const juce::String& nodeId)
    {
        auto childPath = currentPath;
        childPath.add (nodeId);
        showGraphAsync (childPath);
    };
    context.path = currentPath;
    context.onResample = [this] (const gallium::resample::Sound& sound) { resampleSound (sound); };
    context.getLastKey = [this] { return getLastKey ? getLastKey() : -1; };

    nodeEditor = std::make_unique<NodeGraphEditor> (graph, [this] { handleGraphEdited(); }, context, isInSubgraph());
    nodeEditor->onRequestDeleteNodeConfirmation = [this] (const juce::String& nodeId, const juce::String& nodeName)
    {
        requestDeleteNode (nodeId, nodeName);
    };
    nodeEditor->onRequestDeleteSelection = [this] (const juce::StringArray& nodeIds) { requestDeleteNodes (nodeIds); };
    nodeEditor->onRequestNewGraph = [this] (juce::Point<float> worldPos) { requestNewGraphAt (worldPos); };
    nodeEditor->onRequestImportGraph = [this] (juce::Point<float> worldPos) { requestImportGraphAt (worldPos); };
    nodeEditor->onError = [this] (const juce::String& title, const juce::String& message) { showError (title, message); };
    nodeEditor->onRequestAddEffectAt = [this] (int effectIndex, juce::Point<float> worldPos) { addEffectAt (effectIndex, worldPos); };
    nodeEditor->onRequestAddEffectToChain = [this] (int effectIndex) { addEffectToChain (effectIndex, -1); };

    macroToolbar = std::make_unique<MacroToolbar> (graph, nodeEditor->getLinkController(),
                                                   isInSubgraph() ? nullptr : &macroParameterPool);

    // A macro's colour (or removal) changed something a port dot's own
    // paint() -- and every MacroLinkableSlider's own overlay -- reads, so
    // repaint so that's reflected immediately. Adding/removing one inside
    // a subgraph also changes its node's knobs, hence the edit check.
    macroToolbar->onMacrosChanged = [this]
    {
        if (nodeEditor != nullptr)
            nodeEditor->repaint();
        handleGraphEdited();
    };
    macroToolbar->onPreferredHeightChanged = [this] { resized(); };
    nodeEditor->getLinkController().addMacro = [this] { return macroToolbar != nullptr ? macroToolbar->addMacro() : nullptr; };
    nodeEditor->getLinkController().isFull = [this] { return macroToolbar == nullptr || macroToolbar->isFull(); };
    macroToolbar->onRequestDeleteConfirmation = [this] (const juce::String& macroId, const juce::String& macroName)
    {
        requestDeleteMacro (macroId, macroName);
    };

    if (isInSubgraph())
    {
        // A subgraph macro's value lives on its Subgraph node's matching
        // socket -- turning the knob here sets that (when it's a plain
        // value; a wired/MIDI/macro-driven socket wins).
        macroToolbar->onSetValue = [this] (gallium::Macro& macro, float value)
        {
            if (auto* node = project.resolveNode (currentPath))
                for (int i = 0; i < (int) node->inputs.size(); ++i)
                    if (node->getInputKey (i) == "macro:" + macro.id)
                        if (node->inputs[(size_t) i]->mode.load() == gallium::InputSourceMode::constant)
                        {
                            node->inputs[(size_t) i]->constantValue = value;
                            macro.value = value; // shown immediately, even before the next audio block
                        }
        };
    }

    addAndMakeVisible (*macroToolbar);
    addAndMakeVisible (*nodeEditor);

    // Back where you left this graph, or -- the first time it's shown --
    // with all of it in view.
    if (auto it = viewStates.find (currentPath.joinIntoString ("/")); it != viewStates.end())
        nodeEditor->setViewState (it->second);
    else
        nodeEditor->fitWhenShown();

    breadcrumb->update();
    explorer.setCurrentPath (currentPath);
    setStatus ({});

    // The new canvas goes in on top: put open overlays back over it (the
    // patch browser stays open while you load patch after patch from it).
    if (keepPanel.isVisible())
        keepPanel.toFront (false);
    if (settingsPanel.isVisible())
        settingsPanel.toFront (false);
    if (patchBrowser.isVisible())
        patchBrowser.toFront (true); // keeps the arrow keys working
    if (effectBrowser.isVisible())
        effectBrowser.toFront (true);
    confirmOverlay.toFront (false);
    applyView();
    resized();
}

void GraphEditorPanel::resampleSound (const gallium::resample::Sound& sound)
{
    auto& graph = currentGraph();
    const bool allInView = nodeEditor != nullptr && nodeEditor->isShowingEverything();
    auto& sampler = gallium::resample::insertSampler (graph, sound, getLastKey ? getLastKey() : -1);

    // Made before anything hears it, so there's no gap: what was playing
    // goes on until this can take over.
    if (makeRecordings)
        makeRecordings();
    gallium::resample::playInstead (sound, sampler);

    const auto note = noteName (sampler.rootNote.load());
    const bool byKey = sampler.midiInput.mode.load() == gallium::InputSourceMode::connection;
    if (nodeEditor != nullptr)
    {
        nodeEditor->refreshFromGraph();
        nodeEditor->showNewNode (sampler.id, allInView);
    }
    handleGraphEdited();
    setStatus (byKey ? "Recorded at " + note : juce::String ("Recorded"));
}

void GraphEditorPanel::addKept (const KeepPanel::Take::Audio& sound, int key)
{
    // It goes in the main graph, whatever's showing.
    if (view != ModeToggle::View::graph)
        setView (ModeToggle::View::graph, true);
    if (isInSubgraph())
        showGraph ({});
    const bool allInView = nodeEditor != nullptr && nodeEditor->isShowingEverything();

    auto* sampler = gallium::resample::insertKept (project, project.getRoot(), sound, key);
    if (sampler == nullptr)
    {
        showError ("Couldn't keep that", "The sound couldn't be stored in the patch.");
        return;
    }

    const auto id = sampler->id;
    const bool wired = std::any_of (project.getRoot().getNodes().begin(), project.getRoot().getNodes().end(), [sampler] (const auto& n)
    {
        return std::any_of (n->inputs.begin(), n->inputs.end(), [sampler] (const auto& in) { return in->mode.load() == gallium::InputSourceMode::connection && in->sourceNode.load() == sampler; });
    });

    if (nodeEditor != nullptr)
    {
        nodeEditor->refreshFromGraph();
        nodeEditor->showNewNode (id, allInView);
    }
    handleGraphEdited();
    setStatus (wired ? "Made a Sampler" : "Made a Sampler. Wire it to what you like");
}

void GraphEditorPanel::refreshFromGraph()
{
    viewStates.clear();
    showGraph (currentPath);
    if (board.isVisible())
        board.refresh();
}

void GraphEditorPanel::tellAboutMissingSounds()
{
    const auto missing = project.getMissingSounds();
    if (missing == std::exchange (project.toldMissing, missing) || missing.isEmpty())
        return;

    const bool one = missing.size() == 1;
    auto names = missing;
    if (names.size() > 8)
    {
        names.removeRange (7, names.size());
        names.add ("and " + juce::String (missing.size() - 7) + " more");
    }
    showError (one ? "A sound is missing" : juce::String (missing.size()) + " sounds are missing",
               names.joinIntoString ("\n") + "\n\n" + (one ? "Gallium can't play it, so the node it's for is silent." : "Gallium can't play them, so the nodes they're for are silent.")
                   + " Click where it's missing, on the Sampler or the Oscillator, to choose the file. Until then " + (one ? "its name stays" : "their names stay") + " in the patch, so nothing is lost.");
}

void GraphEditorPanel::refreshAfterUndo (const juce::String& status)
{
    showGraph (currentPath); // saves this graph's view first, then puts it back
    if (nodeEditor != nullptr)
        nodeEditor->fitIfOutOfView();
    breadcrumb->update();
    explorer.refresh();
    resized();
    setStatus (status);

    // The browser's "Loaded" mark stays only while that patch is the one here.
    const auto it = loadedKeysByName.find (project.getRootName());
    patchBrowser.setLoadedKey (it != loadedKeysByName.end() ? it->second : juce::String());
}

bool GraphEditorPanel::isShowingOverlayOrText() const
{
    return confirmOverlay.isVisible() || settingsPanel.isVisible() || textEditor.isVisible() || effectBrowser.isVisible();
}

// -- Edits ----------------------------------------------------------------------

void GraphEditorPanel::handleGraphEdited()
{
    const auto check = project.detectEdits (currentPath);

    if (notifyEngine)
        notifyEngine();

    afterEditCheck (check);
}

void GraphEditorPanel::afterEditCheck (const gallium::Project::EditCheck& check)
{
    // Only ever nodes *above* the graph on screen get replaced or forked,
    // so the canvas itself never needs rebuilding here -- which matters,
    // since this can run in the middle of a drag on it.
    if (check.forked || check.rebuilt || check.renamed)
    {
        breadcrumb->update();
        explorer.refresh();
        resized();
    }
}

void GraphEditorPanel::timerCallback()
{
    if (nodeEditor != nullptr && getTrouble)
        nodeEditor->setTrouble (getTrouble());

    if (! isInSubgraph())
        return;

    // Edits that don't announce themselves: a knob turned, a value typed,
    // a Graph Input renamed.
    const auto check = project.detectEdits (currentPath);

    if (check.rebuilt && notifyEngine)
        notifyEngine();

    afterEditCheck (check);
}

void GraphEditorPanel::setStatus (const juce::String& text, bool lasting)
{
    // What just happened ("Loaded Nylon Pluck", "Undo: Moved Filter") shows
    // for a few seconds; a problem that's still there (a skin's) stays.
    statusLabel.setText (text, juce::dontSendNotification);
    const auto shown = ++statusNumber;
    if (! lasting && text.isNotEmpty())
        juce::Timer::callAfterDelay (5000, [safe = juce::Component::SafePointer<GraphEditorPanel> (this), shown]
        {
            if (safe != nullptr && safe->statusNumber == shown)
                safe->statusLabel.setText ({}, juce::dontSendNotification);
        });
}

// -- Skins ----------------------------------------------------------------------

void GraphEditorPanel::skinChanged()
{
    const auto& active = skins->getActive();
    const auto mono = active.font.mono.isNotEmpty() ? active.font.mono : juce::Font::getDefaultMonospacedFontName();
    textEditor.applyFontToAllText (juce::Font (juce::FontOptions (mono, 13.0f, juce::Font::plain)));

    // Problems reading the skin go in the status line (all of them in its tooltip).
    const auto& warnings = skins->getWarnings();
    if (! warnings.isEmpty())
    {
        setStatus ("Skin: " + warnings[0] + (warnings.size() > 1 ? " (+" + juce::String (warnings.size() - 1) + " more)" : juce::String()), true);
        statusLabel.setTooltip (warnings.joinIntoString ("\n"));
        showingSkinWarning = true;
    }
    else if (showingSkinWarning)
    {
        setStatus ({});
        statusLabel.setTooltip ({});
        showingSkinWarning = false;
    }
}

void GraphEditorPanel::requestNewSkin()
{
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    confirmOverlay.showTextPrompt (
        "New skin",
        "Saves the current skin, with every setting written out, as a new file in your skins folder. "
        "Edit it in any text editor: Gallium updates each time you save the file.",
        skins->getActive().name + " Copy", "Create",
        [safeThis] (bool confirmed, const juce::String& name)
        {
            if (safeThis == nullptr || ! confirmed)
                return;

            if (const auto result = safeThis->skins->createFromActive (name); result.failed())
            {
                safeThis->showError ("Couldn't create the skin", result.getErrorMessage());
                return;
            }

            const auto file = safeThis->skins->getActiveFile();
            safeThis->confirmOverlay.show (
                "Skin created",
                "Saved as " + file.getFullPathName() + ". Open it in your text editor now?",
                "Open file",
                [file] (bool open) { if (open) file.startAsProcess(); });
        });
}

void GraphEditorPanel::showInstallSkinChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Install a skin...", juce::File(), "*.json");
    const int chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled

        if (const auto result = safeThis->skins->install (file); result.failed())
            safeThis->showError ("Couldn't install the skin", result.getErrorMessage());
    });
}

void GraphEditorPanel::showError (const juce::String& title, const juce::String& message)
{
    confirmOverlay.showMessage (title, message, "OK", nullptr);
}

// -- Layout ---------------------------------------------------------------------

void GraphEditorPanel::layoutToolbar (juce::Rectangle<int> row)
{
    // Every control is 26px tall, centred in the bar.
    row = row.withSizeKeepingCentre (row.getWidth(), 26);

    // In a narrow window the meter makes way first; narrower still, and the
    // buttons are only their icons (which leaves room for the meter again).
    constexpr int meterWidth = OutputMeter::preferredWidth + 14;
    constexpr int withLabels = 948, withIcons = 608; // everything else, and 90px of the patch's name
    const bool labels = row.getWidth() >= withLabels;
    const auto buttonWidth = [labels] (int full) { return labels ? full : 30; };

    modeToggle.setBounds (row.removeFromRight (186));
    row.removeFromRight (10);
    settingsButton.setBounds (row.removeFromRight (buttonWidth (92)));
    row.removeFromRight (2);
    keepButton.setBounds (row.removeFromRight (buttonWidth (96)));
    row.removeFromRight (14);
    outputMeter.setVisible (getWidth() - 2 * margin >= (labels ? withLabels : withIcons) + meterWidth);
    if (outputMeter.isVisible())
        outputMeter.setBounds (row.removeFromRight (meterWidth).withTrimmedRight (14));

    // The logo, while the window is wide enough to spare the room.
    logoButton.setVisible (row.getWidth() >= 640);
    if (logoButton.isVisible())
    {
        logoButton.setBounds (row.removeFromLeft (28));
        row.removeFromLeft (8);
    }

    explorerButton.setBounds (row.removeFromLeft (buttonWidth (84)));
    row.removeFromLeft (2);
    patchesButton.setBounds (row.removeFromLeft (buttonWidth (84)));
    row.removeFromLeft (8);
    newButton.setBounds (row.removeFromLeft (buttonWidth (64)));
    row.removeFromLeft (2);
    loadFileButton.setBounds (row.removeFromLeft (buttonWidth (66)));
    row.removeFromLeft (2);
    saveFileButton.setBounds (row.removeFromLeft (buttonWidth (64)));
    row.removeFromLeft (8);
    undoButton.setBounds (row.removeFromLeft (30));
    redoButton.setBounds (row.removeFromLeft (30));
    row.removeFromLeft (14);

    // What just happened, if there's room to say it: the patch's name comes first.
    statusLabel.setBounds (row.removeFromRight (row.getWidth() >= 270 ? juce::jmin (260, row.getWidth() / 3) : 0).withTrimmedRight (8));
    breadcrumb->setBounds (row);
}

void GraphEditorPanel::resized()
{
    confirmOverlay.setBounds (getLocalBounds());
    settingsPanel.setBounds (getLocalBounds());
    patchBrowser.setBounds (getLocalBounds());
    effectBrowser.setBounds (getLocalBounds());

    auto area = getLocalBounds().reduced (margin);
    keepPanel.setBounds (area.withTrimmedTop (34).withHeight (KeepPanel::cardHeight + KeepPanel::shadow).expanded (KeepPanel::shadow, 0));
    layoutToolbar (area.removeFromTop (30));
    area.removeFromTop (8);

    if (explorerVisible)
    {
        explorer.setBounds (area.removeFromLeft (explorerWidth));
        area.removeFromLeft (8);
    }

    // A full row of knobs (100px: MacroWidget has about 60px of fixed
    // chrome before its knob gets any room), or a slim bar while there
    // are no macros -- see MacroToolbar::getPreferredHeight().
    if (macroToolbar != nullptr)
        macroToolbar->setBounds (area.removeFromTop (macroToolbar->getPreferredHeight()));
    area.removeFromTop (8);

    if (nodeEditor != nullptr)
        nodeEditor->setBounds (area);
    board.setBounds (area);

    auto errorRow = area.removeFromBottom (44);
    errorLabel.setBounds (errorRow);
    area.removeFromBottom (4);

    auto saveRow = area.removeFromBottom (32);
    saveButton.setBounds (saveRow.removeFromRight (150));
    area.removeFromBottom (8);

    textEditor.setBounds (area);
}

// -- Undo / redo buttons ---------------------------------------------------------

void GraphEditorPanel::setUndoState (const juce::String& undoWhat, bool canUndo, const juce::String& redoWhat, bool canRedo)
{
   #if JUCE_MAC
    const juce::String undoKey = "Cmd+Z", redoKey = "Cmd+Shift+Z";
   #else
    const juce::String undoKey = "Ctrl+Z", redoKey = "Ctrl+Shift+Z";
   #endif

    undoButton.setEnabled (canUndo);
    redoButton.setEnabled (canRedo);
    undoButton.setTooltip (canUndo ? "Undo: " + undoWhat + " (" + undoKey + ")" : "Nothing to undo");
    redoButton.setTooltip (canRedo ? "Redo: " + redoWhat + " (" + redoKey + ")" : "Nothing to redo");
}

// -- Deleting -----------------------------------------------------------------

void GraphEditorPanel::requestDeleteMacro (const juce::String& macroId, const juce::String& macroName)
{
    pendingMacroDeleteId = macroId;

    auto deleteIt = [this] (bool confirmed)
    {
        if (confirmed && macroToolbar != nullptr)
            macroToolbar->deleteMacroConfirmed (pendingMacroDeleteId);
        pendingMacroDeleteId.clear();
    };

    if (! gallium::settings::get().confirmDeletes)
    {
        deleteIt (true);
        return;
    }

    confirmOverlay.show (
        "Delete macro \"" + macroName + "\"?",
        isInSubgraph()
            ? "Every parameter it turns keeps the value it has now, and its knob disappears from this graph's Subgraph node (along with anything wired into it). " + undoHint
            : "Every parameter it turns keeps the value it has now. " + undoHint,
        "Delete",
        deleteIt);
}

void GraphEditorPanel::requestDeleteNode (const juce::String& nodeId, const juce::String& nodeName)
{
    pendingNodeDeleteIds = juce::StringArray { nodeId };

    juce::String title = nodeName;
    juce::String detail = "Every connection to or from this node is removed along with it. " + undoHint;

    if (auto* sub = dynamic_cast<gallium::SubgraphNode*> (currentGraph().findNode (nodeId)))
    {
        title = project.getDisplayName ([&] { auto p = currentPath; p.add (sub->id); return p; }());
        const auto* def = project.getLibrary().find (sub->getDefinitionId());
        if (def != nullptr && def->draft)
            detail = "This graph isn't saved, so its contents are deleted along with the node. Every connection to or from it is removed too. " + undoHint;
        else
            detail = "The saved graph stays in the project (Saved Graphs in the explorer); only this node and its connections are removed.";
    }
    else if (auto* arp = dynamic_cast<gallium::ArpeggiatorNode*> (currentGraph().findNode (nodeId));
             arp != nullptr && arp->midiInput.mode.load() == gallium::InputSourceMode::connection)
    {
        // See NodeGraph::takeOutArpeggiator().
        detail = "Whatever it plays is connected to the notes going into it instead. " + undoHint;
    }

    auto deleteIt = [this] (bool confirmed)
    {
        if (confirmed && nodeEditor != nullptr)
        {
            nodeEditor->deleteNodesConfirmed (pendingNodeDeleteIds);
            project.removeOrphanedDrafts();
            explorer.refresh();
        }
        pendingNodeDeleteIds.clear();
    };

    if (! gallium::settings::get().confirmDeletes)
    {
        deleteIt (true);
        return;
    }

    confirmOverlay.show ("Delete \"" + title + "\"?", detail, "Delete", deleteIt);
}

void GraphEditorPanel::requestDeleteNodes (const juce::StringArray& nodeIds)
{
    if (nodeIds.isEmpty() || nodeEditor == nullptr)
        return;

    if (nodeIds.size() == 1)
    {
        requestDeleteNode (nodeIds[0], nodeEditor->getNodeName (nodeIds[0]));
        return;
    }

    pendingNodeDeleteIds = nodeIds;

    auto deleteThem = [this] (bool confirmed)
    {
        if (confirmed && nodeEditor != nullptr)
        {
            nodeEditor->deleteNodesConfirmed (pendingNodeDeleteIds);
            project.removeOrphanedDrafts();
            explorer.refresh();
        }
        pendingNodeDeleteIds.clear();
    };

    if (! gallium::settings::get().confirmDeletes)
    {
        deleteThem (true);
        return;
    }

    confirmOverlay.show ("Delete " + juce::String (nodeIds.size()) + " nodes?",
                         "Every connection to or from them is removed along with them. " + undoHint,
                         "Delete", deleteThem);
}

// -- Effects and the chain before Audio Out ------------------------------------

juce::String GraphEditorPanel::importEffect (int effectIndex)
{
    const auto& list = gallium::effects::builtIn();
    if (! juce::isPositiveAndBelow (effectIndex, (int) list.size()))
        return {};

    juce::String definitionId, error;
    if (! project.importGraphText (list[(size_t) effectIndex].text, definitionId, error))
    {
        showError ("Couldn't add " + list[(size_t) effectIndex].name, error);
        return {};
    }
    return definitionId;
}

void GraphEditorPanel::addEffectAt (int effectIndex, juce::Point<float> worldPos)
{
    const auto definitionId = importEffect (effectIndex);
    if (definitionId.isEmpty() || nodeEditor == nullptr)
        return;

    nodeEditor->addLinkedSubgraphAt (definitionId, worldPos); // reports the edit itself
    explorer.refresh();
}

void GraphEditorPanel::addEffectToChain (int effectIndex, int chainIndex)
{
    const auto& list = gallium::effects::builtIn();
    if (! juce::isPositiveAndBelow (effectIndex, (int) list.size()))
        return;

    auto& root = project.getRoot();
    if (gallium::chain::find (root).output == nullptr)
    {
        showError ("There's no Audio Out", "An effect goes just before the Audio Out, and this patch doesn't have one. "
                                            "Add one from the right-click menu (In & out > Audio Out) first.");
        return;
    }

    const auto definitionId = importEffect (effectIndex);
    if (definitionId.isEmpty())
        return;

    juce::String error;
    auto node = project.addLinkedNode (root, definitionId, {}, error);
    if (node == nullptr)
    {
        showError ("Couldn't add " + list[(size_t) effectIndex].name, error);
        return;
    }

    // The audio engine prepares the new node (sizes its buffers) before
    // anything playing is wired to it: the Audio Out reads whatever its
    // inputs point at from the very next block.
    if (notifyEngine)
        notifyEngine();

    if (! gallium::chain::insert (root, *node, chainIndex))
    {
        // Only an effect without two inputs and two outputs can get here.
        root.removeNode (node->id);
        showError ("Couldn't add " + list[(size_t) effectIndex].name,
                   "It needs Left and Right inputs and outputs to go in the chain.");
        return;
    }

    afterChainEdit();
    board.reveal (gallium::chain::find (root).indexOf (node.get()));
    setStatus ("Added " + list[(size_t) effectIndex].name);
}

void GraphEditorPanel::requestAddEffectToChain (int chainIndex)
{
    pendingChainIndex = chainIndex;

    const auto c = gallium::chain::find (project.getRoot());
    const auto nameAt = [this, &c] (int i) { return project.getDisplayName (gallium::GraphPath { c.pedals[(size_t) i]->id }); };

    juce::String where;
    if (c.pedals.empty())
        where = "It goes just before Audio Out.";
    else if (chainIndex < 0 || chainIndex >= (int) c.pedals.size())
        where = "It goes after " + nameAt ((int) c.pedals.size() - 1) + ", just before Audio Out.";
    else if (chainIndex == 0)
        where = "It goes first, before " + nameAt (0) + ".";
    else
        where = "It goes between " + nameAt (chainIndex - 1) + " and " + nameAt (chainIndex) + ".";

    effectBrowser.show (where);
}

void GraphEditorPanel::requestRemovePedal (const juce::String& nodeId)
{
    auto removeIt = [this, nodeId] (bool confirmed)
    {
        if (! confirmed)
            return;

        auto& root = project.getRoot();
        auto* sub = dynamic_cast<gallium::SubgraphNode*> (root.findNode (nodeId));
        if (sub == nullptr)
            return;

        // Kept alive until everything showing it has been rebuilt.
        std::shared_ptr<gallium::Node> keep;
        for (auto& n : root.getNodes())
            if (n->id == nodeId)
                keep = n;

        const auto name = project.getDisplayName (gallium::GraphPath { nodeId });
        gallium::chain::detach (root, *sub);
        root.removeNode (nodeId);
        project.removeOrphanedDrafts();
        afterChainEdit();
        setStatus ("Removed " + name);
    };

    if (! gallium::settings::get().confirmDeletes)
    {
        removeIt (true);
        return;
    }

    confirmOverlay.show ("Remove \"" + project.getDisplayName (gallium::GraphPath { nodeId }) + "\"?",
                         "It comes out of the chain, and what fed it goes straight on to what comes after. " + undoHint,
                         "Remove", removeIt);
}

void GraphEditorPanel::movePedal (const juce::String& nodeId, int newIndex)
{
    auto& root = project.getRoot();
    if (auto* sub = dynamic_cast<gallium::SubgraphNode*> (root.findNode (nodeId)))
        if (gallium::chain::move (root, *sub, newIndex))
            afterChainEdit();
}

void GraphEditorPanel::pinKnob (const juce::String& nodeId, int inputIndex)
{
    auto& root = project.getRoot();
    auto* sub = dynamic_cast<gallium::SubgraphNode*> (root.findNode (nodeId));
    if (sub == nullptr || ! juce::isPositiveAndBelow (inputIndex, (int) sub->inputs.size()))
        return;

    if (macroParameterPool.isFull (root))
    {
        showError ("The macro bar is full", "Delete a macro from the macro bar to make room for this knob.");
        return;
    }

    auto& port = *sub->inputs[(size_t) inputIndex];
    const auto pedalName = project.getDisplayName (gallium::GraphPath { nodeId });

    // A main-graph macro that turns this knob over its whole range, in the
    // knob's own colour, starting where the knob is.
    auto macro = std::make_shared<gallium::Macro>();
    macro->id = root.generateUniqueMacroId();
    macro->name = pedalName + " " + port.name;
    if (auto* inner = sub->getMacroForInput (inputIndex))
        macro->colour = inner->colour;
    macro->value = port.constantValue.load();
    root.addMacro (macro);
    macroParameterPool.reconcileSlots (root);

    port.macroSource = macro.get();
    port.macroRangeMin = 0.0f;
    port.macroRangeMax = 1.0f;
    port.mode = gallium::InputSourceMode::macro;

    handleGraphEdited();
    showGraph (currentPath); // the macro bar, with the new macro in it
    setStatus ("Added " + macro->name + " to the macro bar");
}

void GraphEditorPanel::afterChainEdit()
{
    handleGraphEdited();

    // The canvas may be hidden behind the board, but it still shows the
    // main graph, so it's rebuilt now rather than left pointing at nodes
    // that have moved or gone.
    if (nodeEditor != nullptr && ! isInSubgraph())
        nodeEditor->refreshFromGraph();

    explorer.refresh();
    breadcrumb->update();
    if (board.isVisible())
        board.refresh();

    // Added to or taken from while the Graph view wasn't showing: that opens
    // with all of it in view, not framed for how it was.
    if (view == ModeToggle::View::board && nodeEditor != nullptr)
        nodeEditor->fitToContent();
}

// -- Text mode ----------------------------------------------------------------

void GraphEditorPanel::switchToTextMode()
{
    regenerateTextFromGraph();
    setView (ModeToggle::View::text, true);
}

void GraphEditorPanel::leaveText (std::function<void()> then)
{
    if (view != ModeToggle::View::text || textEditor.getText() == textAsShown)
    {
        then();
        return;
    }

    confirmOverlay.show ("Leave without applying?",
        "You've changed the text, but not the patch: that takes Save and apply.",
        "Leave",
        [this, then = std::move (then)] (bool confirmed)
        {
            if (confirmed)
                then();
            else
                modeToggle.setView (view, false); // still here
        },
        "Stay");
}

// -- Views ----------------------------------------------------------------------

void GraphEditorPanel::showView (ModeToggle::View newView)
{
    if (newView == ModeToggle::View::text)
    {
        switchToTextMode();
        return;
    }

    if (newView == ModeToggle::View::board && isInSubgraph())
        showGraph ({}); // the board shows the main graph's chain

    // Back to the graph from the board: the canvas was hidden while the
    // board changed the graph, so it's rebuilt (keeping its view).
    if (newView == ModeToggle::View::graph && view == ModeToggle::View::board)
    {
        setView (newView, true);
        showGraph (currentPath);
        return;
    }

    setView (newView, true);
}

void GraphEditorPanel::requestView (ModeToggle::View requested)
{
    if (requested != view)
        leaveText ([this, requested] { showView (requested); });
}

void GraphEditorPanel::setView (ModeToggle::View newView, bool animate)
{
    const bool changed = newView != view;
    view = newView;
    modeToggle.setView (newView, animate);
    applyView();

    if (changed && onViewChanged)
        onViewChanged (newView);
}

void GraphEditorPanel::applyView()
{
    const bool text = view == ModeToggle::View::text;

    if (nodeEditor != nullptr)
        nodeEditor->setVisible (view == ModeToggle::View::graph);
    board.setVisible (view == ModeToggle::View::board);
    textEditor.setVisible (text);
    saveButton.setVisible (text);
    if (! text)
        errorLabel.setVisible (false);
}

void GraphEditorPanel::regenerateTextFromGraph()
{
    auto graph = gallium::serializeGraphToRead (currentGraph());
    soundsInText = gallium::sounds::makeReadable (graph);
    textAsShown = gallium::toReadableText (graph);
    textEditor.setText (textAsShown, juce::dontSendNotification);
    textAsShown = textEditor.getText(); // as the editor gives it back
}

void GraphEditorPanel::applyText()
{
    // Drafts' stored content must match their live instances before the
    // text is re-parsed: a Subgraph node in the text is rebuilt from the
    // library, not from the node it replaces.
    project.syncDrafts();

    const auto text = textEditor.getText();
    std::vector<gallium::sounds::Held> sounds; // until the Samplers that play them are here
    gallium::ParsedGraphResult parsed;
    juce::var graph;
    const auto read = juce::JSON::parse (text, graph);
    if (read.wasOk())
    {
        gallium::useNewSocketNames (graph);
        gallium::sounds::resolve (graph, lastProjectFile != juce::File() ? lastProjectFile.getParentDirectory() : juce::File(), sounds, soundsInText);
        parsed = gallium::parseGraphFromVar (graph, project.makeParseContext());
    }
    else
        parsed = gallium::parseGraphFromText (text, project.makeParseContext()); // which says what's wrong with it

    if (! parsed.success)
    {
        errorLabel.setText (parsed.error, juce::dontSendNotification);
        errorLabel.setVisible (true);
        if (read.failed())
        {
            // To the line that's wrong ("line:column: error: ...").
            int start = 0;
            for (int line = 1; line < read.getErrorMessage().getIntValue() && start < text.length(); ++line)
                start = text.indexOfChar (start, '\n') + 1;
            const int end = text.indexOfChar (start, '\n');
            textEditor.setHighlightedRegion ({ start, end < 0 ? text.length() : end });
            textEditor.grabKeyboardFocus();
        }
        return; // graph is untouched -- parseGraphFromText never mutates it
    }

    if (isInSubgraph())
    {
        for (auto& n : parsed.graph->getNodes())
        {
            if (dynamic_cast<gallium::AudioOutputNode*> (n.get()) != nullptr)
            {
                errorLabel.setText ("An Audio Out can't go inside a subgraph: only the top-level graph's reaches your DAW. Use Graph Output nodes instead.",
                                    juce::dontSendNotification);
                errorLabel.setVisible (true);
                return;
            }
        }
    }

    errorLabel.setVisible (false);

    // Nodes that were there stay where they were.
    gallium::arrangeAsBefore (*parsed.graph, currentGraph());
    gallium::fitVoiceBoxes (*parsed.graph, juce::JSON::parse (text));

    // Nor do macros change places in the DAW's list of parameters.
    for (auto& m : parsed.graph->getMacros())
        if (const auto* before = currentGraph().findMacro (m->id))
            m->hostSlot = before->hostSlot;

    replaceGraphContents (currentGraph(), *parsed.graph, ! isInSubgraph());
    project.ensureDraftsHaveSingleOwner();
    project.removeOrphanedDrafts();

    handleGraphEdited();
    showGraph (currentPath);
    setStatus ("Applied the text. " + undoHint);
}

void GraphEditorPanel::replaceGraphContents (gallium::NodeGraph& target, const gallium::NodeGraph& parsedGraph, bool isRoot)
{
    // Before target.clear() below destroys the current macros: clears
    // every slot in the pool first, so the audio thread's own
    // syncFromHost() can never dereference one of them after they're
    // gone -- see MacroParameterPool::clearAllSlots()'s own comment.
    if (isRoot)
        macroParameterPool.clearAllSlots();

    target.clear();
    for (auto& n : parsedGraph.getNodes())
        target.addNode (n);
    for (auto& m : parsedGraph.getMacros())
    {
        if (! isRoot)
            m->hostSlot = -1;
        target.addMacro (m);
    }

    target.voiceBoxes = parsedGraph.voiceBoxes;
    target.latency = parsedGraph.latency;

    // Assigns a fresh hostSlot to any macro that came in without one
    // (parseGraphFromText()'s own schema doesn't carry it at all -- see
    // Macro::hostSlot's own comment for why) or with one that's missing/
    // out of range/collided with another macro's, and republishes the
    // pool's slot map to match.
    if (isRoot)
        macroParameterPool.reconcileSlots (target);
}

// -- New / Load -----------------------------------------------------------------

void GraphEditorPanel::requestNew()
{
    confirmOverlay.show (
        "Start a new project?",
        "This replaces the entire project (every graph in it) with " + describeStartingPatch()
            + " (Settings > Editing). " + undoHint.upToFirstOccurrenceOf (" ", false, false) + " brings this one back.",
        "New",
        [this] (bool confirmed)
        {
            if (confirmed)
                performNew();
        });
}

void GraphEditorPanel::performNew()
{
    // The canvas shows nodes that are about to be destroyed -- tear it
    // down first.
    macroToolbar.reset();
    nodeEditor.reset();

    // What new patches start with (Settings > Editing): built straight
    // into the root graph, or a patch file's, loaded as Load would -- but
    // not remembered as the file Save writes to, so the patch you start
    // from stays as it is.
    macroParameterPool.clearAllSlots();
    juce::String problem;
    if (auto loaded = buildStartingPatch (project.getRoot(), problem))
    {
        replaceGraphContents (project.getRoot(), *loaded->root, true);
        project.adopt (*loaded);
    }
    else
    {
        project.clearForNew();
    }
    lastProjectFile = juce::File();

    if (notifyEngine)
        notifyEngine();

    viewStates.clear();
    currentPath.clear();
    showGraph ({});
    markLoaded ({});

    if (problem.isNotEmpty())
        showError ("Couldn't start with your patch", problem);
}

void GraphEditorPanel::requestLoad()
{
    confirmOverlay.show (
        "Load a different project?",
        "This replaces the entire project with whatever's in the file you pick: a project file, a project folder's project.json, a single graph, or an older patch. " + undoHint.upToFirstOccurrenceOf (" ", false, false) + " brings this one back.\n\nA pack only adds its patches to the patch browser.",
        "Load",
        [this] (bool confirmed)
        {
            if (confirmed)
                showLoadFileChooser();
        });
}

void GraphEditorPanel::showLoadFileChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Load project...", lastProjectFile, "*.json;*" + gallium::packs::fileExtension + ";*.zip");
    const int chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    // A named local, not `this` captured directly inside the async
    // callback's own init-capture -- see Editor/SamplerNodeComponent.cpp's
    // own comment on the specific shape that reliably breaks MSVC.
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled

        if (gallium::packs::mightHoldPacks (file))
            safeThis->addPacks ({ file });
        else
            safeThis->performLoad (file);
    });
}

void GraphEditorPanel::performLoad (const juce::File& file, bool saveBackThere)
{
    auto loaded = gallium::Project::loadFile (file);

    if (! loaded.success)
    {
        showError ("Couldn't load", "\"" + file.getFileName() + "\" couldn't be loaded:\n" + loaded.error);
        return;
    }

    macroToolbar.reset();
    nodeEditor.reset();

    replaceGraphContents (project.getRoot(), *loaded.root, true);
    project.adopt (loaded);
    lastProjectFile = saveBackThere ? file : juce::File();

    if (notifyEngine)
        notifyEngine();

    viewStates.clear();
    currentPath.clear();
    showGraph ({});
    setStatus ("Loaded " + (saveBackThere ? file.getFileName() : file.getFileNameWithoutExtension()));
    markLoaded ("file:" + file.getFullPathName());
    tellAboutMissingSounds();
}

void GraphEditorPanel::performLoadText (const juce::String& name, const juce::String& text)
{
    auto loaded = gallium::Project::load (text, juce::File());

    if (! loaded.success)
    {
        showError ("Couldn't load", "\"" + name + "\" couldn't be loaded:\n" + loaded.error);
        return;
    }

    macroToolbar.reset();
    nodeEditor.reset();

    replaceGraphContents (project.getRoot(), *loaded.root, true);
    project.adopt (loaded);
    lastProjectFile = juce::File(); // a demo: Save starts a new file in your patches folder

    if (notifyEngine)
        notifyEngine();

    viewStates.clear();
    currentPath.clear();
    showGraph ({});
    setStatus ("Loaded " + name);
}

void GraphEditorPanel::markLoaded (const juce::String& key)
{
    if (key.isNotEmpty())
        loadedKeysByName[project.getRootName()] = key;
    patchBrowser.setLoadedKey (key);
}

// -- Packs ------------------------------------------------------------------------

bool GraphEditorPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (confirmOverlay.isVisible())
        return false; // it's waiting for an answer
    return std::any_of (files.begin(), files.end(), [] (const juce::String& f) { return gallium::packs::mightHoldPacks (juce::File (f)); });
}

void GraphEditorPanel::fileDragEnter (const juce::StringArray&, int, int)
{
    packOverWindow = true;
    repaint();
}

void GraphEditorPanel::fileDragExit (const juce::StringArray&)
{
    packOverWindow = false;
    repaint();
}

void GraphEditorPanel::filesDropped (const juce::StringArray& files, int, int)
{
    packOverWindow = false;
    repaint();

    juce::Array<juce::File> packFiles;
    for (const auto& f : files)
        if (gallium::packs::mightHoldPacks (juce::File (f)))
            packFiles.add (juce::File (f));

    // Once the drop itself is over: some systems wait for it to return.
    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), packFiles]
    {
        if (safeThis != nullptr)
            safeThis->addPacks (packFiles);
    });
}

void GraphEditorPanel::paintOverChildren (juce::Graphics& g)
{
    if (! packOverWindow)
        return;

    const auto& s = gallium::skin::get();
    g.setColour (s.colours.overlay);
    g.fillRect (getLocalBounds());

    const auto card = getLocalBounds().withSizeKeepingCentre (juce::jmin (380, getWidth() - 40), 110).toFloat();
    const float corner = juce::jmax (s.shape.controlCorner, s.shape.nodeCorner);
    g.setColour (s.colours.dialog);
    g.fillRoundedRectangle (card, corner);
    g.setColour (s.colours.accent);
    g.drawRoundedRectangle (card.reduced (1.0f), corner, 2.0f);
    g.setColour (s.colours.text);
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.drawText ("Drop to add this pack", card, juce::Justification::centred);
}

void GraphEditorPanel::showAddPackChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Add a pack...", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads"),
                                                       "*" + gallium::packs::fileExtension + ";*.zip");
    const int chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                               | juce::FileBrowserComponent::canSelectMultipleItems;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis != nullptr && ! fc.getResults().isEmpty())
            safeThis->addPacks (fc.getResults());
    });
}

void GraphEditorPanel::addWaitingPacks()
{
    if (confirmOverlay.isVisible())
        return; // it's waiting for an answer
    if (const auto files = gallium::packs::waiting(); ! files.isEmpty())
        addPacks (files);
}

void GraphEditorPanel::addPacks (const juce::Array<juce::File>& files)
{
    // Unpack everything first; it's moved into place once we know what to
    // do about packs that are already there.
    struct Found { std::shared_ptr<gallium::packs::Unpacked> from; size_t index; };
    std::vector<Found> found;
    juce::StringArray problems, toReplace, unchanged, tables;

    juce::MouseCursor::showWaitCursor();
    for (const auto& file : files)
    {
        auto unpacked = std::make_shared<gallium::packs::Unpacked> (file);
        if (unpacked->getPacks().empty() && gallium::packs::holdsWavetables (file))
        {
            juce::String name;
            int count = 0;
            const auto result = gallium::packs::addWavetables (file, name, count);
            if (count > 0)
                tables.add (name + ": " + gallium::packs::describeContents (0, count));
            if (result.failed())
                problems.add (result.getErrorMessage());
            gallium::packs::putAway (file, result.wasOk());
            continue;
        }
        if (files.size() == 1 && unpacked->getPacks().size() == 1 && unpacked->getPacks()[0].isOnePatch)
        {
            juce::MouseCursor::hideWaitCursor();
            openShared (unpacked, unpacked->getPacks()[0]);
            return;
        }
        if (unpacked->getError().isNotEmpty())
            problems.addIfNotAlreadyThere (unpacked->getError());
        for (size_t i = 0; i < unpacked->getPacks().size(); ++i)
        {
            const auto& pack = unpacked->getPacks()[i];
            if (unpacked->isInstalled (i))
            {
                unchanged.addIfNotAlreadyThere (pack.name);
                continue;
            }
            found.push_back ({ unpacked, i });
            if (const auto old = unpacked->installedVersionOf (i))
            {
                const auto was = old->describe(), is = pack.describe();
                toReplace.addIfNotAlreadyThere (was == is ? was : was + " (the new one is " + is + ")");
            }
        }
        gallium::packs::putAway (file, unpacked->getError().isEmpty());
    }
    juce::MouseCursor::hideWaitCursor();

    auto add = [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), found, problems, unchanged, tables] (bool replaceOld) mutable
    {
        if (safeThis == nullptr)
            return;

        juce::StringArray added;
        int numPatches = 0, numWavetables = 0;
        for (const auto& f : found)
        {
            const auto& pack = f.from->getPacks()[f.index];
            if (added.contains (pack.name) || (! replaceOld && f.from->installedVersionOf (f.index).has_value()))
                continue;
            if (const auto result = f.from->install (f.index); result.failed())
            {
                problems.add (result.getErrorMessage());
                continue;
            }
            added.add (pack.name);
            numPatches += (int) pack.patches.size();
            numWavetables += pack.numWavetables;
        }

        juce::StringArray message;
        if (! added.isEmpty())
            message.add ("Added " + added.joinIntoString (", ") + ": " + gallium::packs::describeContents (numPatches, numWavetables) + ".");
        if (! unchanged.isEmpty())
            message.add ((added.isEmpty() ? "You already have " : "You already had ") + unchanged.joinIntoString (", ") + ".");
        if (! message.isEmpty())
            safeThis->patchBrowser.showPack ((added.isEmpty() ? unchanged : added)[0], message.joinIntoString (" "));
        if (! problems.isEmpty())
            safeThis->showError (message.isEmpty() && tables.isEmpty() ? "Couldn't add it" : "Couldn't add everything", problems.joinIntoString ("\n\n"));
        else if (! tables.isEmpty())
            safeThis->showError ("Added to your wavetables", tables.joinIntoString ("\n") + "\n\nTo play one, set an Oscillator to Wavetable and click the name below that.");
    };

    if (toReplace.isEmpty())
    {
        add (true);
        return;
    }

    const bool one = toReplace.size() == 1;
    confirmOverlay.show (
        one ? "You already have this pack" : "You already have these packs",
        toReplace.joinIntoString ("\n") + "\n\n" + (one ? "This one is" : "These are") + " different from yours. Replace yours? What you have now goes to the "
            + gallium::packs::trashName + ", along with any changes you've made to " + (one ? "its" : "their") + " patches.",
        "Replace",
        [add] (bool replaceOld) mutable { add (replaceOld); },
        one ? "Keep mine" : "Keep what I have");
}

void GraphEditorPanel::openShared (std::shared_ptr<gallium::packs::Unpacked> from, const gallium::packs::Pack& pack)
{
    confirmOverlay.show (
        "Open " + pack.name + "?",
        "This replaces the entire project with it. " + undoHint.upToFirstOccurrenceOf (" ", false, false) + " brings this one back.",
        "Open",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), from, file = pack.patches[0].file] (bool confirmed)
        {
            if (safeThis == nullptr || ! confirmed)
                return;
            // It isn't anywhere yet but in the project: Save puts it in your
            // patches, and its sounds with your sounds. What it was unpacked
            // to is deleted when `from` goes.
            const auto held = gallium::sounds::keepBigOnes (file.getParentDirectory());
            safeThis->performLoad (file, false);
            safeThis->loadedKeysByName.erase (safeThis->project.getRootName());
            safeThis->markLoaded ({});
        });
}

void GraphEditorPanel::requestSavePackFile (const gallium::packs::Pack& pack)
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Save the pack as...",
        juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (pack.name + gallium::packs::fileExtension),
        "*" + gallium::packs::fileExtension);
    const int chooserFlags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::warnAboutOverwriting;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis, pack] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (safeThis == nullptr || file == juce::File())
            return; // dialog cancelled

        if (! file.hasFileExtension (gallium::packs::fileExtension))
            file = file.getSiblingFile (file.getFileName() + gallium::packs::fileExtension);

        juce::StringArray missing;
        if (const auto result = gallium::packs::exportTo (pack, file, missing); result.failed())
            safeThis->showError ("Couldn't save the pack", result.getErrorMessage());
        else
            safeThis->patchBrowser.refresh ("Saved " + file.getFileName() + ".");
        if (! missing.isEmpty())
            safeThis->showError ("The pack is missing sounds", "Its patches play these, but they aren't in the pack or in your Sounds folder:\n\n" + missing.joinIntoString ("\n"));
    });
}

void GraphEditorPanel::requestRemovePack (const gallium::packs::Pack& pack)
{
    confirmOverlay.show (
        "Remove " + pack.name + "?",
        "Its folder goes to the " + gallium::packs::trashName + ", with everything in it. Projects in your DAW keep working. Patches you've saved "
        "from it do too, except for any samples and wavetables that came with the pack.",
        "Remove",
        [this, pack] (bool confirmed)
        {
            if (! confirmed)
                return;
            if (const auto result = gallium::packs::remove (pack); result.failed())
                showError ("Couldn't remove " + pack.name, result.getErrorMessage());
            else
                patchBrowser.refresh ("Removed " + pack.name + ".");
        });
}

// -- Save menu & graph actions --------------------------------------------------

void GraphEditorPanel::showSaveMenu()
{
    const auto status = project.getStatus (currentPath);

    juce::PopupMenu menu;
    menu.addItem (1, "Save project...");
    menu.addItem (7, "Save one file to share...");
    menu.addSeparator();
    menu.addSectionHeader ("This graph: " + project.getDisplayName (currentPath));

    juce::String saveGraphLabel = "Save graph...";
    if (status == gallium::Project::Status::modified)      saveGraphLabel = "Save changes as a new graph...";
    else if (status == gallium::Project::Status::saved)    saveGraphLabel = "Save a copy as a new graph...";

    menu.addItem (2, saveGraphLabel, isInSubgraph());
    menu.addItem (3, "Revert to saved graph", status == gallium::Project::Status::modified);
    menu.addItem (4, "Export this graph to a file...");
    menu.addItem (5, "Rename this graph...");

    const auto original = originalStillInUse (currentPath);
    if (original.isNotEmpty())
        menu.addItem (6, "Use this graph everywhere \"" + project.getLibrary().find (original)->name + "\" is used...");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&saveFileButton),
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), path = currentPath, original] (int result)
        {
            if (safeThis == nullptr)
                return;

            switch (result)
            {
                case 1: safeThis->requestSaveProject(); break;
                case 7: safeThis->requestSaveToShare(); break;
                case 2: safeThis->requestSaveGraph (path); break;
                case 3: safeThis->requestRevert (path); break;
                case 4: safeThis->requestExportGraph (path); break;
                case 5: safeThis->requestRenameGraph (path); break;
                case 6:
                    if (auto* node = safeThis->project.resolveNode (path))
                        safeThis->requestReplaceEverywhere (original, node->getDefinitionId());
                    break;
                default: break;
            }
        });
}

void GraphEditorPanel::showGraphMenu (const gallium::GraphPath& path, juce::Point<int> screenPos)
{
    const auto status = project.getStatus (path);

    juce::PopupMenu menu;
    menu.addItem (1, "Open");
    menu.addItem (5, "Rename...");
    if (! path.isEmpty())
    {
        menu.addItem (2, status == gallium::Project::Status::modified ? "Save changes as a new graph..."
                       : status == gallium::Project::Status::saved   ? "Save a copy as a new graph..."
                                                                     : "Save graph...");
        menu.addItem (3, "Revert to saved graph", status == gallium::Project::Status::modified);
    }
    menu.addItem (4, "Export to a file...");

    const auto original = originalStillInUse (path);
    if (original.isNotEmpty())
        menu.addItem (6, "Use this graph everywhere \"" + project.getLibrary().find (original)->name + "\" is used...");

    menu.showMenuAsync (gallium::editor::menuAt (*this, screenPos),
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), path, original] (int result)
        {
            if (safeThis == nullptr)
                return;

            switch (result)
            {
                case 1: safeThis->leaveText ([safeThis, path] { safeThis->showGraph (path); }); break;
                case 2: safeThis->requestSaveGraph (path); break;
                case 3: safeThis->requestRevert (path); break;
                case 4: safeThis->requestExportGraph (path); break;
                case 5: safeThis->requestRenameGraph (path); break;
                case 6:
                    if (auto* node = safeThis->project.resolveNode (path))
                        safeThis->requestReplaceEverywhere (original, node->getDefinitionId());
                    break;
                default: break;
            }
        });
}

void GraphEditorPanel::showSavedGraphMenu (const juce::String& definitionId, juce::Point<int> screenPos)
{
    const bool unused = project.countInstances (definitionId) == 0;

    juce::PopupMenu menu;
    menu.addItem (1, "Rename...");
    menu.addItem (2, unused ? "Delete" : "Delete (still in use)", unused);

    // "Replace every use of this with ▸ <another saved graph>"
    juce::PopupMenu replaceWith;
    std::vector<juce::String> others;
    for (auto* def : project.getLibrary().getSavedSortedByName())
    {
        if (def->id == definitionId)
            continue;
        replaceWith.addItem (100 + (int) others.size(), def->name);
        others.push_back (def->id);
    }
    menu.addSubMenu ("Replace every use with", replaceWith, ! unused && ! others.empty());

    menu.showMenuAsync (gallium::editor::menuAt (*this, screenPos),
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), definitionId, others] (int result)
        {
            if (safeThis == nullptr)
                return;

            if (result == 1)
                safeThis->requestRenameSavedGraph (definitionId);
            else if (result == 2)
                safeThis->requestDeleteSavedGraph (definitionId);
            else if (result >= 100 && result < 100 + (int) others.size())
                safeThis->requestReplaceEverywhere (definitionId, others[(size_t) (result - 100)]);
        });
}

void GraphEditorPanel::requestSaveProject()
{
    auto start = lastProjectFile;
    if (start == juce::File())
        start = gallium::patches::userFolder().getChildFile (juce::File::createLegalFileName (project.getRootName()) + ".json");

    fileChooser = std::make_unique<juce::FileChooser> ("Save project as...", start, "*.json");
    const int chooserFlags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::warnAboutOverwriting;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        auto file = fc.getResult();
        if (file == juce::File())
            return; // dialog cancelled

        if (file.getFileExtension().isEmpty())
            file = file.withFileExtension ("json");

        // A patch goes by the name it's saved under.
        const auto name = file.getFileNameWithoutExtension(), before = safeThis->project.getRootName();
        if (name != juce::File::createLegalFileName (before))
            safeThis->project.setRootName (name);

        juce::String error;
        juce::StringArray problems;
        if (! safeThis->project.saveProject (file, error, problems))
        {
            safeThis->project.setRootName (before);
            safeThis->showError ("Couldn't save the project", error);
            return;
        }

        safeThis->lastProjectFile = file;
        safeThis->explorer.refresh();
        safeThis->breadcrumb->update();
        safeThis->setStatus ("Saved " + name);
        if (! problems.isEmpty())
            safeThis->showError ("Saved, but not its sounds", problems.joinIntoString ("\n\n"));
    });
}

void GraphEditorPanel::requestSaveToShare()
{
    const auto name = juce::File::createLegalFileName (project.getRootName());
    fileChooser = std::make_unique<juce::FileChooser> (
        "Save the patch and its sounds in one file...",
        juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (name + gallium::packs::fileExtension),
        "*" + gallium::packs::fileExtension);
    const int chooserFlags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::warnAboutOverwriting;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        auto file = fc.getResult();
        if (safeThis == nullptr || file == juce::File())
            return; // dialog cancelled

        if (! file.hasFileExtension (gallium::packs::fileExtension))
            file = file.getSiblingFile (file.getFileName() + gallium::packs::fileExtension);

        juce::String error;
        juce::StringArray missing;
        if (! safeThis->project.saveToShare (file, error, missing))
        {
            safeThis->showError ("Couldn't save the file", error);
            return;
        }
        safeThis->setStatus ("Saved " + file.getFileName());
        if (! missing.isEmpty())
            safeThis->showError ("The file is missing sounds", "This patch plays these, but Gallium can't find them, so they aren't in the file:\n\n" + missing.joinIntoString ("\n"));
    });
}

void GraphEditorPanel::requestSaveGraph (const gallium::GraphPath& path)
{
    if (path.isEmpty())
    {
        requestSaveProject();
        return;
    }

    const auto status = project.getStatus (path);
    const auto current = project.getDisplayName (path);
    const auto suggestion = status == gallium::Project::Status::unsaved ? project.getLibrary().makeUniqueSavedName (current)
                                                                        : project.getLibrary().makeUniqueSavedName (current + " 2");

    const juce::String message = status == gallium::Project::Status::unsaved
        ? "Saves this graph so you can place it again from Subgraphs > Existing graph. Every node placed from it stays linked to it."
        : "A saved graph never changes, so these edits are saved as a new graph with its own name. This node is linked to the new graph afterwards; nodes using the original keep it.";

    confirmOverlay.showTextPrompt ("Save graph", message, suggestion, "Save",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), path] (bool confirmed, const juce::String& name)
        {
            if (safeThis == nullptr || ! confirmed)
                return;

            juce::String error;
            if (! safeThis->project.saveAsNewGraph (path, name, error))
            {
                safeThis->showError ("Couldn't save the graph", error);
                return;
            }

            safeThis->afterEditCheck ({ false, false, true });
            safeThis->setStatus ("Saved graph \"" + name + "\"");
        });
}

void GraphEditorPanel::requestRevert (const gallium::GraphPath& path)
{
    confirmOverlay.show ("Revert to the saved graph?",
        "Every change made to this copy of \"" + project.getDisplayName (path) + "\" is thrown away, and the node is linked to the saved graph again. " + undoHint,
        "Revert",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), path] (bool confirmed)
        {
            if (safeThis == nullptr || ! confirmed)
                return;

            // The graph being reverted -- or one inside it -- may be on screen.
            safeThis->macroToolbar.reset();
            safeThis->nodeEditor.reset();

            juce::String error;
            const bool ok = safeThis->project.revertToSaved (path, error);

            if (safeThis->notifyEngine)
                safeThis->notifyEngine();

            safeThis->showGraph (safeThis->currentPath);

            if (! ok)
                safeThis->showError ("Couldn't revert", error);
        });
}

void GraphEditorPanel::requestExportGraph (const gallium::GraphPath& path)
{
    auto start = (lastProjectFile != juce::File() ? lastProjectFile.getParentDirectory()
                                                  : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory))
                     .getChildFile (gallium::GraphLibrary::slugify (project.getDisplayName (path)) + ".json");

    fileChooser = std::make_unique<juce::FileChooser> ("Export graph as...", start, "*.json");
    const int chooserFlags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::warnAboutOverwriting;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis, path] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        auto file = fc.getResult();
        if (file == juce::File())
            return;

        if (file.getFileExtension().isEmpty())
            file = file.withFileExtension ("json");

        juce::String error;
        juce::StringArray problems;
        if (! safeThis->project.exportGraph (path, file, error, problems))
        {
            safeThis->showError ("Couldn't export the graph", error);
            return;
        }

        safeThis->setStatus ("Exported " + file.getFileName());
        if (! problems.isEmpty())
            safeThis->showError ("Exported, but not its sounds", problems.joinIntoString ("\n\n"));
    });
}

void GraphEditorPanel::requestRenameGraph (const gallium::GraphPath& path)
{
    if (path.isEmpty())
    {
        confirmOverlay.showTextPrompt ("Rename project", "The name of the top-level graph (and of the project).",
            project.getRootName(), "Rename",
            [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this)] (bool confirmed, const juce::String& name)
            {
                if (safeThis == nullptr || ! confirmed)
                    return;
                safeThis->project.setRootName (name);
                safeThis->afterEditCheck ({ false, true, false });
            });
        return;
    }

    if (auto* node = project.resolveNode (path))
        requestRenameSavedGraph (node->getDefinitionId());
}

void GraphEditorPanel::requestRenameSavedGraph (const juce::String& definitionId)
{
    const auto* def = project.getLibrary().find (definitionId);
    if (def == nullptr)
        return;

    const int uses = project.countInstances (definitionId);
    const juce::String message = (! def->draft && uses > 1)
        ? "Renames it everywhere: all " + juce::String (uses) + " nodes linked to it show the new name. (Renaming doesn't change the graph itself.)"
        : juce::String ("Renaming doesn't change the graph itself.");

    confirmOverlay.showTextPrompt ("Rename graph", message, def->name, "Rename",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), definitionId] (bool confirmed, const juce::String& name)
        {
            if (safeThis == nullptr || ! confirmed)
                return;

            juce::String error;
            if (! safeThis->project.renameDefinition (definitionId, name, error))
            {
                safeThis->showError ("Couldn't rename", error);
                return;
            }

            safeThis->afterEditCheck ({ false, true, false });
            if (safeThis->nodeEditor != nullptr)
                safeThis->nodeEditor->repaint();
        });
}

void GraphEditorPanel::requestDeleteSavedGraph (const juce::String& definitionId)
{
    const auto* def = project.getLibrary().find (definitionId);
    if (def == nullptr)
        return;

    confirmOverlay.show ("Delete saved graph \"" + def->name + "\"?",
        "It's removed from this project's saved graphs. Nothing uses it, so no node changes. " + undoHint,
        "Delete",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), definitionId] (bool confirmed)
        {
            if (safeThis == nullptr || ! confirmed)
                return;

            juce::String error;
            if (! safeThis->project.deleteUnusedDefinition (definitionId, error))
                safeThis->showError ("Couldn't delete", error);

            safeThis->explorer.refresh();
        });
}

juce::String GraphEditorPanel::originalStillInUse (const gallium::GraphPath& path) const
{
    auto* node = project.resolveNode (path);
    const auto* def = node != nullptr ? project.getLibrary().find (node->getDefinitionId()) : nullptr;
    if (def == nullptr || def->draft || def->derivedFrom.isEmpty())
        return {};

    const auto* original = project.getLibrary().find (def->derivedFrom);
    if (original == nullptr || original->draft || project.countInstances (original->id) == 0)
        return {};

    return original->id;
}

void GraphEditorPanel::requestReplaceEverywhere (const juce::String& fromId, const juce::String& toId)
{
    const auto* from = project.getLibrary().find (fromId);
    const auto* to = project.getLibrary().find (toId);
    if (from == nullptr || to == nullptr)
        return;

    const int uses = project.countInstances (fromId);

    confirmOverlay.show ("Use \"" + to->name + "\" everywhere?",
        "Every node using \"" + from->name + "\" (" + juce::String (uses) + ") switches to \"" + to->name
            + "\", keeping its knob settings and cables wherever the two graphs have the same sockets. \""
            + from->name + "\" itself stays in Saved Graphs. Nodes inside another saved graph are left alone.",
        "Switch",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), fromId, toId] (bool confirmed)
        {
            if (safeThis == nullptr || ! confirmed)
                return;

            // Nodes on screen may be replaced.
            safeThis->macroToolbar.reset();
            safeThis->nodeEditor.reset();

            int skipped = 0;
            juce::String error;
            const int switched = safeThis->project.replaceEverywhere (fromId, toId, skipped, error);

            if (safeThis->notifyEngine)
                safeThis->notifyEngine();

            safeThis->showGraph (safeThis->currentPath);

            if (error.isNotEmpty())
                safeThis->showError ("Couldn't switch every node", error);
            else
                safeThis->setStatus ("Switched " + juce::String (switched) + " node" + (switched == 1 ? "" : "s")
                                     + (skipped > 0 ? " (" + juce::String (skipped) + " inside saved graphs left alone)" : juce::String()));
        });
}

void GraphEditorPanel::requestNewGraphAt (juce::Point<float> worldPos)
{
    confirmOverlay.showTextPrompt ("New graph",
        "A new, empty graph (just a Graph Input wired to a Graph Output), placed here as a Subgraph node. Open it to build it, and save it to reuse it.",
        "New Graph", "Create",
        [safeThis = juce::Component::SafePointer<GraphEditorPanel> (this), worldPos] (bool confirmed, const juce::String& name)
        {
            if (safeThis == nullptr || ! confirmed || safeThis->nodeEditor == nullptr)
                return;

            safeThis->nodeEditor->addNewSubgraphAt (name.isEmpty() ? juce::String ("New Graph") : name, worldPos);
            safeThis->explorer.refresh();
        });
}

void GraphEditorPanel::requestImportGraphAt (juce::Point<float> worldPos)
{
    fileChooser = std::make_unique<juce::FileChooser> ("Use a graph from a file...", lastProjectFile, "*.json");
    const int chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    const juce::Component::SafePointer<GraphEditorPanel> safeThis (this);

    fileChooser->launchAsync (chooserFlags, [safeThis, worldPos] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file == juce::File())
            return;

        juce::String definitionId, error;
        if (! safeThis->project.importGraphFile (file, definitionId, error))
        {
            safeThis->showError ("Couldn't use that file", "\"" + file.getFileName() + "\" couldn't be loaded as a graph:\n" + error);
            return;
        }

        if (safeThis->nodeEditor != nullptr)
            safeThis->nodeEditor->addLinkedSubgraphAt (definitionId, worldPos);

        safeThis->explorer.refresh();
    });
}

} // namespace gallium::editor
