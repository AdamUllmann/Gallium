#pragma once

#include <juce_core/juce_core.h>

#include <memory>
#include <vector>

namespace gallium
{

/**
    Undo and redo for the whole project, as snapshots: each step is the
    project's full text (Project::toUndoSnapshotText()) from before an
    edit. Owned by the processor, so it survives the editor window being
    closed and reopened. Message thread only.

    Nothing has to announce an edit. The editor calls observe() a few
    times a second with the project's current snapshot, and anything
    that changed since the last step -- a cable, a knob, a node moved, a
    waveform drawn, a subgraph edited -- becomes one undo step, once it
    has settled:

      - The editor doesn't call observe() while a mouse button is down,
        so a whole drag (a knob turned, a node moved, an envelope point
        dragged) is one step, not dozens.
      - A change is only recorded once two observe() calls in a row see
        the same patch, so a mouse-wheel spin or a burst of typing is one
        step too.

    Macro values are the one part of a patch the host can change by
    itself, through automation. A change to nothing but macro values is
    recorded only if the user clicked in the editor since the last
    observe() (they turned a macro knob); otherwise it's taken as
    automation and silently becomes part of the current state, so playing
    back automation never fills the history or wipes out redo.
*/
class UndoHistory
{
public:
    /** Starts over from `snapshot`: no undo, no redo. For a new or loaded patch. */
    void reset (const juce::String& snapshot);

    /** Records what changed since the last step, as above. `userClicked`: the
        user pressed a mouse button in the editor since the last call.
        `settleNow` records a change straight away instead of waiting for it
        to settle -- before an undo, so the edit just made is what gets undone. */
    void observe (const juce::String& snapshot, bool userClicked, bool settleNow = false);

    bool canUndo() const noexcept { return ! undoStack.empty(); }
    bool canRedo() const noexcept { return ! redoStack.empty(); }

    /** What undo() or redo() would change, for the status line: "Moved Filter". */
    juce::String describeUndo() const;
    juce::String describeRedo() const;

    /** One step back or forward: returns the snapshot to restore, or an empty
        string if there's none. The caller restores it and then calls restored(). */
    juce::String undo();
    juce::String redo();

    /** After restoring: `snapshot` is the project as it now is. Taken fresh rather
        than assumed, so any difference in how the restored project re-saves
        itself never looks like a new edit (which would wipe out redo). */
    void restored (const juce::String& snapshot);

    /** The project as of the last step -- what an undo goes back from (take
        a copy first: undo() and redo() move it on). */
    const juce::String& getCurrent() const noexcept { return current.text; }

    /** A short description of the change from `before` to `after`. */
    static juce::String describeChange (const juce::String& before, const juce::String& after);

    /** The snapshot without its macro values (and host slots), which are what
        host automation changes. Two snapshots with the same signature differ
        only in macro values. */
    static juce::String signatureOf (const juce::String& snapshot);

    // Old steps are dropped past either limit.
    static constexpr int maxSteps = 200;
    static constexpr size_t maxTotalChars = 64u * 1024u * 1024u;

private:
    /** A snapshot, and the sounds it refers to (Sounds.h, Recordings.h): held on
        to here, so undo can bring back a Sampler whose sound was only in it. */
    struct Step
    {
        Step() = default;
        explicit Step (const juce::String& snapshot);
        juce::String text;
        std::vector<std::shared_ptr<const void>> recordings, sounds;
    };

    static size_t totalChars (const std::vector<Step>& stack);
    void push (std::vector<Step>& stack, const Step& step);
    void commit (const juce::String& snapshot, const juce::String& signature);

    Step current;
    juce::String currentSignature;
    juce::String pendingSignature; // seen once, waiting to settle
    std::vector<Step> undoStack, redoStack;
};

} // namespace gallium
