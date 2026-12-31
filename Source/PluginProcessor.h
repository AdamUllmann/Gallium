#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <optional>
#include "Editor/UpdateChecker.h"
#include "Graph/UndoHistory.h"

#include "Graph/GraphEngine.h"
#include "Graph/LiveRecordings.h"
#include "Graph/TailLength.h"
#include "Graph/NodeGraph.h"
#include "Graph/Project.h"
#include "Graph/TransportState.h"
#include "Nodes/AudioOutputNode.h"
#include "HeardLately.h"
#include "MacroParameterPool.h"

/**
    Gallium's AudioProcessor: the bridge between the DAW and the node graph.

    Declares both an input and an output stereo bus (so an Audio Input node
    can read from the host, see Nodes/AudioInputNode.h) plus MIDI input (so
    generator nodes can be MIDI-driven). Whether Gallium registers itself as
    an Instrument or a plain Effect with the host is a *build-time* choice
    -- see GALLIUM_BUILD_AS_INSTRUMENT in the top-level CMakeLists.txt and
    the "Getting audio in" section of docs/dev/NOTES_BY_CLAUDE.md -- not something decided here;
    this class's own bus declaration and behaviour is identical either way.
    isBusesLayoutSupported() below tolerates the input bus being disabled
    (falls back to silence on that input rather than refusing to load),
    since not every host offers one for every plugin/track combination.

    Also declares a fixed pool of Macro::maxMacroSlots host-automatable
    parameters (see MacroParameterPool.h) -- the graph itself has no fixed
    parameter list a host's automation lanes could show, since nodes and
    macros come and go at runtime as the user edits a patch, so this is
    the one part of a Gallium patch a DAW can actually automate/record.
*/
class GalliumAudioProcessor : public juce::AudioProcessor,
                              private juce::Timer
{
public:
    GalliumAudioProcessor();
    ~GalliumAudioProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    /** Worked out from the patch whenever it changes (see Graph/TailLength.h).
        A patch that plays without input has an unlimited tail: VST3 has a
        way to say so (JUCE turns infinity into kInfiniteTail); other formats
        get the longest finite tail instead. */
    /** How many blocks have been silenced because a feedback loop had run away (see processBlock()). Any thread. */
    /** Why nothing plays, if the patch can't be (GraphEngine::getLastError()). */
    juce::String getWhySilent() const { return engine.getLastError(); }

    int getRunaways() const noexcept { return runaways.load (std::memory_order_relaxed); }

    /** For the editor's output meter: the loudest output sample on a side (0 left, 1 right) since the last call, which starts it again. Any thread. */
    float takeOutputPeak (int channel) noexcept
    {
        return outputPeaks[(size_t) juce::jlimit (0, 1, channel)].exchange (0.0f, std::memory_order_relaxed);
    }

    /** For the editor: how much of each block's time processBlock() takes, 0..1 (smoothed). */
    double getCpuLoad() const { return loadMeasurer.getLoadAsProportion(); }

    double getTailLengthSeconds() const override
    {
        const double t = getEstimatedTailSeconds();
        return std::isinf (t) && wrapperType != wrapperType_VST3 ? gallium::maxTailSeconds : t;
    }
    /** The estimate itself: infinity for a patch that plays without input. */
    double getEstimatedTailSeconds() const noexcept { return tailSeconds.load (std::memory_order_relaxed); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Kept as a raw pointer to the default patch's own Audio Out node for
    // convenience (e.g. tests, or a future "reset to default patch"
    // action). The editor itself no longer needs this -- every
    // NodeComponent binds directly to whichever gallium::Node it's given,
    // so this works uniformly whether it's this one default node or
    // anything spawned later.
    gallium::NodeGraph graph;
    gallium::AudioOutputNode* defaultAudioOutput = nullptr;

    // Everything about the patch beyond the live root graph: the library
    // of graphs its Subgraph nodes are made from, the project name, and
    // project-file reading/writing -- see Graph/Project.h. Declared after
    // `graph`, which it refers to.
    gallium::Project project { graph };

    // The fixed pool of host-automatable macro parameters -- see
    // MacroParameterPool.h's own comment for the design. Constructed in
    // this class's own constructor from Macro::maxMacroSlots
    // AudioParameterFloats, added via addParameter() there (so the host
    // sees a stable, fixed parameter list from construction on, the way
    // every plugin format expects), which is why this can't just be a
    // default-constructed member -- see the constructor's own comment.
    // Public for the same reason `graph` is: GalliumAudioProcessorEditor
    // threads a reference to this down into GraphEditorPanel/MacroToolbar,
    // which are what actually create macros and route their own UI knobs
    // through it.
    gallium::MacroParameterPool macroParameterPool;

    /** Called from the UI (message thread) after it adds a node or changes
        a connection, so the audio engine republishes a fresh RenderSequence
        reflecting the edit. See GraphEngine's class comment for why this is
        safe to call concurrently with audio processing. */
    void notifyGraphChanged();

    /** What Resample has recorded, kept up to date with the patch. */
    gallium::LiveRecordings& getRecordings() noexcept { return liveRecordings; }

    /** What it has played lately, once its window has been opened, for Keep that; and what plays that back. */
    gallium::HeardLately& getHeard() noexcept { return heard; }
    gallium::TakePlayer& getTakePlayer() noexcept { return takePlayer; }

    /** The last key played, or -1 before there is one: what a new recording is made at. Any thread. */
    int getLastNotePlayed() const noexcept { return lastNotePlayed.load (std::memory_order_relaxed); }

    /** Lets go of every key that's pressed on a MIDI In itself: there's no window to do it from any more. Message thread. */
    void releaseKeysPressedByHand();

    /** Undo and redo for the patch -- see Graph/UndoHistory.h. Kept here, not
        in the editor, so closing and reopening the window keeps it. */
    gallium::UndoHistory undoHistory;

    /** The view the editor was last on (editor::ModeToggle::View: 0 Board,
        1 Graph, 2 Text), so closing and reopening the window comes back
        to it. -1 until the window is first opened: then Gallium FX opens
        on the board and Gallium on the graph. Not saved with the project. */
    int editorView = -1;

    /** Puts the project back to `snapshot` (from Project::toUndoSnapshotText()),
        for undo and redo. When only node settings, positions and macro values
        differ from `currentSnapshot` -- most edits -- they're changed in
        place, so notes keep ringing; anything bigger reloads the whole
        project. Doesn't touch the editor: the caller refreshes it. */
    bool restoreUndoSnapshot (const juce::String& currentSnapshot, const juce::String& snapshot);

    /** A window has opened: now and then, that's when to see whether there's a newer Gallium (Editor/UpdateChecker.h). */
    void lookForUpdates();

    /** Why the patch saved in the host's project couldn't be opened (made
        with a newer Gallium, say), or empty when it was. While it's set,
        that patch is kept, untouched, and saved back into the project as it
        was -- see setStateInformation(). The editor shows this. */
    juce::String getUnopenedStateReason() const;

private:
    void buildDefaultPatch();

    // Kept here from the first window on, not by the window: closing one never has to wait for an answer.
    std::optional<juce::SharedResourcePointer<gallium::updates::Checker>> updateChecker;

    // The tail reported to the host (getTailLengthSeconds()): worked out on
    // the message thread when the graph changes, and twice a second for
    // what changes without a rebuild (a sample finishing loading, a macro's
    // range being edited).
    std::atomic<double> tailSeconds { 0.0 };
    void updateTailLength();
    void updateLatency();
    void timerCallback() override;

    /** Replaces the whole project with one loaded from `json`. False (and nothing changed) if it can't be read; `error` says why. */
    bool loadProjectText (const juce::String& json, juce::String* error = nullptr);
    void keepUnopenedState (const juce::String& json, const juce::String& error);
    void adoptLoadedProject (gallium::Project::LoadResult& loaded);

    // A patch from the host that couldn't be opened, kept exactly as it came
    // (see setStateInformation()), with the reason, and the project as it
    // was just after: until the project differs from that -- a new patch
    // started, loaded or built -- getStateInformation() returns the kept
    // patch, so saving the host's project doesn't lose it.
    juce::String unopenedState, unopenedReason, projectWhileUnopened;
    juce::CriticalSection unopenedLock;
    bool applyInPlace (const juce::var& from, const juce::var& to);
    void updateTransport();

    gallium::GraphEngine engine;
    gallium::TransportState transport;
    gallium::LiveRecordings liveRecordings { graph, project, engine };
    std::atomic<int> lastNotePlayed { -1 };
    juce::MidiBuffer playedByHand; // on the MIDI Ins themselves, in this block
    gallium::HeardLately heard;
    gallium::TakePlayer takePlayer;

    // A genuine copy of the host's input bus, not an aliasing view into
    // the same buffer used for output -- see processBlock()'s own comment
    // for why. Sized once in prepareToPlay(); makeCopyOf(..., true) in
    // processBlock() then never reallocates in the steady state, so this
    // stays real-time safe.
    juce::AudioBuffer<float> inputCopy;

    // Read by the editor's meter (takeOutputPeak(), getCpuLoad()); written
    // with atomics and a try-lock only, so the audio thread never waits.
    std::array<std::atomic<float>, 2> outputPeaks {};
    std::atomic<int> runaways { 0 };
    juce::AudioProcessLoadMeasurer loadMeasurer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalliumAudioProcessor)
};
