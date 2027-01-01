#pragma once

#include <JuceHeader.h>
#include "BlockContext.h"
#include "MidiState.h"
#include "Macro.h"

#include <atomic>
#include <limits>
#include <memory>
#include <vector>

namespace gallium
{

class Node;

/** Where an InputPort currently gets its per-block signal from. */
enum class InputSourceMode : int
{
    constant   = 0, // a fixed, user-set value (or, later, a constant expression)
    connection = 1, // wired to another node's output
    midi       = 2, // driven live by MIDI (note pitch, velocity, CC, ...)
    macro      = 3  // driven by a Macro's own knob value, mapped through this port's own [min, max] -- see Macro.h
};

/** Which MIDI-derived value drives an input when its mode is `midi`. */
enum class MidiSourceType : int
{
    noteFrequencyHz    = 0,
    noteNumber         = 1,
    velocity           = 2,
    pitchBendSemitones = 3,
    modWheel           = 4,
    channelPressure    = 5,
    controller         = 6 // uses InputPort::midiControllerNumber
};

/**
    One input socket on a node.

    Per the Dawdle spec, a node's inputs can only have one connection each,
    and any input can instead be a user constant -- and now, live MIDI. All
    three modes resolve down to a plain per-sample float array each block via
    resolve(), so Node subclasses never branch on where their data is coming
    from; they just call resolve() and get numSamples floats back.

    THREADING: the fields below are written from the message thread (a knob
    move in the UI, a cable being dragged, host automation) and read from the
    audio thread every block. Rather than block the audio thread with a lock
    for what is normally a single scalar update, each field is atomic and
    there is deliberately no synchronisation beyond that between the two
    threads: a UI edit becomes audible on the *next* processed block, and
    that's the full extent of the contract.

    This does mean a connection change (sourceNode + sourceOutputIndex, which
    logically update together) can theoretically be read as a torn pair for
    one block if a rewire happens mid-block. That's fine here: resolve()
    always bounds-checks sourceOutputIndex against whatever sourceNode
    currently points at before dereferencing, so a torn read can only ever
    produce one block of silence/fallback, never an out-of-bounds access.
*/
struct InputPort
{
    juce::String name; // as saved patches have it, so permanent: see docs/dev/COMPATIBILITY.md

    // What else people call it. The node shows both ("Phase (FM)") and text may
    // use either, but it's always saved as `name`. Fixed once the port exists.
    juce::String otherName;

    /** What the node shows. */
    juce::String getLabel() const { return otherName.isEmpty() ? name : name + " (" + otherName + ")"; }

    // A MIDI socket (see Node::addMidiInput()): takes only a cable from a
    // MIDI output (a MIDI In node's, or a MIDI Graph Input's), never a
    // constant, a macro or an ordinary signal. Fixed once the port exists.
    bool acceptsMidi = false;

    // An input for a signal, with no number of its own to set: an Audio In, a
    // Gate (see Node::addSignalInput()). Fixed once the port exists.
    bool signalOnly = false;

    // Takes a recording of what's wired in, made by playing that part of the
    // patch by itself (see Graph/Resample.h), not the signal as it plays. So
    // the audio thread never reads it, nothing waits for what feeds it, and
    // whatever feeds nothing else isn't run. Always signalOnly as well.
    // Fixed once the port exists (see Node::addRecordingInput()).
    bool recorded = false;

    /** For a MIDI socket: the notes it's wired to (the MIDI In's own
        filtered MidiState), or nullptr when nothing is connected -- in
        which case the node doesn't respond to MIDI at all. Audio thread. */
    const MidiState* midiSource() const noexcept;

    std::atomic<InputSourceMode> mode { InputSourceMode::constant };

    // -- connection mode --
    std::atomic<Node*> sourceNode { nullptr };
    std::atomic<int> sourceOutputIndex { -1 };

    // -- constant mode --
    std::atomic<float> constantValue { 0.0f };

    // -- midi mode --
    std::atomic<MidiSourceType> midiType { MidiSourceType::noteFrequencyHz };
    std::atomic<int> midiControllerNumber { 1 };

    // -- macro mode -- macroSource mirrors sourceNode above: a raw pointer
    // into NodeGraph's own std::shared_ptr<Macro> storage, bounds/null-
    // checked before every dereference in resolve() for the same "a torn
    // read during a rewire produces silence, never a crash" reason
    // connection mode's sourceNode does. macroRangeMin/Max are this port's
    // own mapping of the macro's normalised 0..1 value onto whatever range
    // actually makes sense for this specific parameter -- see Macro.h.
    std::atomic<Macro*> macroSource { nullptr };
    std::atomic<float> macroRangeMin { 0.0f };
    std::atomic<float> macroRangeMax { 1.0f };

    /** Takes the input off its macro. It keeps the number the macro gives it
        now, so nothing jumps -- unless it's signalOnly, where nobody would
        see that number or could change it: that's as it was, unwired. Does
        nothing if no macro drives it. */
    void releaseMacro() noexcept;

    void prepare (int maxBlockSize);

    /** Returns a pointer to ctx.numSamples resolved, ready-to-read values. Of a
        stereo cable (OutputPort::sides), the side this input takes, or both
        mixed together if it takes neither. */
    const float* resolve (const BlockContext& ctx);

    // -- stereo --
    // Which side of a stereo cable a socket is for. Left and Right take their
    // own (Audio Out's, an effect's), so one cable into each keeps the two
    // apart. Any other takes both. Worked out from its name (sideCalled())
    // when the port is made. A mono cable is the same everywhere.
    enum class Side { both, left, right };
    std::atomic<Side> side { Side::both }; // changes with the name, while it may be playing
    static Side sideCalled (const juce::String& portName);

    /** Whether what's coming in is different on the left and the right, and this
        input takes both: then resolveSide() has each. Audio thread. */
    bool isStereo() const noexcept;

    /** One side of it (0 is the left, 1 the right). The same as resolve() for
        anything that isn't stereo. */
    const float* resolveSide (const BlockContext& ctx, int whichSide);

    // -- for the editor --
    /** Where the input is now. low and high are apart only while it goes
        back and forth too fast to follow (a cutoff driven by an audio-rate
        oscillator): the ends of that. */
    struct Shown { float now = 0.0f, low = 0.0f, high = 0.0f; };

    /** For drawing what this input is really at: its number, what its macro
        gives it, or what has just come in through its cable (its number,
        until something has). Message thread. */
    Shown getShown() const noexcept;

    /** Notes what's coming in through a cable (or from MIDI), for
        getShown(). `running` is the port that was just read: this one, or a
        voice's copy of it. Called only while an editor is open. Audio thread. */
    void watch (const InputPort& running, int numSamples, juce::uint32 nowMs) noexcept;

private:
    /** The output it's wired to, or nullptr. */
    const struct OutputPort* source() const noexcept;

    /** resolve(), once there's no cable. */
    const float* resolveUnwired (const BlockContext& ctx);

    static constexpr juce::uint32 watchMs = 15; // how much of the signal each Shown covers
    std::atomic<bool> seen { false };
    std::atomic<float> seenNow { 0.0f }, seenLow { 0.0f }, seenHigh { 0.0f };
    bool watching = false; // audio thread's own, for the stretch it's in the middle of
    juce::uint32 watchStart = 0;
    float watchLow = 0.0f, watchHigh = 0.0f;
    float watchLast = 0.0f, watchTravel = 0.0f; // where it was last, and how far it has gone in all, there and back

    /** `value` held for n samples, in scratch: filled in only when it isn't already there. */
    const float* steady (float value, int n) noexcept;

    juce::AudioBuffer<float> scratch; // backs constant/midi modes, and silence fallback
    float steadyValue = 0.0f;         // what scratch holds steadily...
    int steadySamples = 0;            // ...for how many samples (0: nothing steady)
};

/** What an output carries, so the editor's cables know whether to meter it
    like sound or show it as a value (a frequency, a cutoff, a 0 - 1 amount). */
enum class SignalKind
{
    audio,  // sound: metered by loudness
    value,  // a value to set something with, however big
    either, // depends on what's patched in; GraphEngine works it out as it plays
    midi    // notes, for a MIDI socket only (see InputPort::acceptsMidi); its
            // buffer holds 1 while a note is held, 0 otherwise, so its cable lights up
};

/** One output socket on a node. Unlike inputs, an output may feed any number of inputs. */
struct OutputPort
{
    juce::String name;
    juce::AudioBuffer<float> buffer; // mono, sized to the current max block size

    // **Stereo.** A cable can carry a left and a right. They're in `sides`, and
    // `buffer` has the two mixed together (half of each), so whatever only
    // wants one number reads it as it reads any other. An Oscillator with
    // Unison puts it on the cable, and Math, Filter, Shaper, Delay, Feedback
    // and subgraphs pass it on: they do what they do to each side. Until
    // something makes it there's none of it anywhere, and everything runs as it
    // always did.
    //
    // Whoever writes the output says each time which it is: setMono(), or both
    // sides and then mixSides(). An output that never is needs neither.
    juce::AudioBuffer<float> sides;

    /** Whether it's different on the left and the right just now. */
    bool isStereo() const noexcept { return stereo.load (std::memory_order_relaxed); }
    void setMono() noexcept { stereo.store (false, std::memory_order_relaxed); }

    /** Says it's stereo, and works out `buffer` from the two sides. */
    void mixSides (int numSamples) noexcept;

    /** Only says so: for whoever has written `buffer` as well. */
    void setStereo() noexcept { stereo.store (true, std::memory_order_relaxed); }

    /** How loud it is just now: the louder side. */
    float getMagnitude (int numSamples) const noexcept;

    // How much signal this output is carrying, for the editor's cables to
    // light up with: the peak magnitude of recent blocks, decaying over
    // about 150 ms, and when it was last measured (Time::getMillisecondCounter()).
    // Written by GraphEngine on the audio thread after the node runs;
    // read by the editor. If it hasn't been measured lately the audio has
    // stopped, and the editor treats the output as silent.
    std::atomic<float> level { 0.0f };

    // Atomic only because a Graph Input can be switched between a signal
    // and MIDI while the patch plays (see GraphInputNode::setMidi()).
    std::atomic<SignalKind> kind { SignalKind::either };

    // For a MIDI output: the notes it carries, which a MIDI socket wired
    // to it reads (InputPort::midiSource()). Set by the node that owns
    // this output -- once, for a MIDI In; every block, for a MIDI Graph
    // Input passing on what its Subgraph's socket is wired to. Audio thread.
    const MidiState* midiData = nullptr;

    // Whether it's carrying a value rather than sound: always for a value
    // output, never for an audio one, and for an `either` output when it
    // holds steady or goes past +12 dB (louder than sound plausibly gets,
    // like a frequency in Hz). Written by GraphEngine alongside level.
    std::atomic<bool> carriesValue { false };
    std::atomic<juce::uint32> levelTimeMs { 0 };

    // How many editor canvases are open to show any of this. With none,
    // GraphEngine and VoiceGroup don't measure levels at all.
    static inline std::atomic<int> watchers { 0 };

    void prepare (int maxBlockSize);

    /** Puts one value in all of it. */
    void fill (float value) noexcept;

private:
    std::atomic<bool> stereo { false }; // atomic for the editor, which draws the cable
};

/**
    Base class for every node type in the Gallium graph (oscillators, math,
    filters, the mandatory audio-out node, ...).

    Ports are stored as vector<unique_ptr<Port>> rather than vector<Port>
    on purpose: InputPort contains atomics, which are neither copyable nor
    movable, so it cannot live directly in a std::vector (any growth would
    need to move existing elements). The unique_ptr indirection also buys
    pointer stability for OutputPort even though it doesn't strictly need
    it today -- a node that adds several outputs in its constructor would
    otherwise silently invalidate earlier `OutputPort&` references held by
    subclasses whenever the vector reallocates. Getting this wrong is exactly
    the kind of subtle bug worth designing away up front.
*/
class Node
{
public:
    Node (juce::String nodeId, juce::String displayName);
    virtual ~Node() = default;

    /** Called on the message thread whenever sample rate / block size changes. */
    virtual void prepare (double newSampleRate, int newMaxBlockSize);

    // The sample rate most recently passed to prepare() -- read-only
    // access for editor code that needs it for its own, message-thread-
    // side calculations (e.g. FilterNodeComponent's response-curve
    // display) without being able to affect it. Safe to read from the
    // message thread: prepare() itself only ever runs there too (see
    // GraphEngine::rebuild()), never the audio thread, so there's no
    // cross-thread hazard here at all, just an ordinary member read.
    /** Still making sound after its note's key was let go -- an Envelope
        releasing, say. A per-note voice (VoiceGroup) keeps playing while
        any of its nodes says so. Audio thread. */
    virtual bool isStillSounding() const noexcept { return false; }

    /** Takes on what `voice` (a per-note copy of this node -- see
        VoiceGroup) is showing: the editor watches this node, but in a
        voice box only its copies run. Audio thread. */
    virtual void copyDisplayStateFrom (const Node& voice) noexcept { juce::ignoreUnused (voice); }

    double getSampleRate() const noexcept { return sampleRate; }
    int getMaxBlockSize() const noexcept { return maxBlockSize; }

    /** Whether prepare() has been called with these, and so needn't be again:
        the node may be playing. */
    bool isPreparedFor (double rate, int blockSize) const noexcept { return prepared && juce::exactlyEqual (rate, sampleRate) && blockSize == maxBlockSize; }
    bool hasBeenPrepared() const noexcept { return prepared; }

    /** Called on the audio thread once per piece of a block (see
        GraphEngine::process(): a block is split at MIDI events and every
        controlInterval samples), in topological order. A piece can be any
        length from 1 sample up to controlInterval. */
    virtual void process (const BlockContext& ctx) = 0;

    /** Called when playback state resets (e.g. host transport relocate/loop). Optional to override. */
    virtual void reset() {}

    // -- The switch in its title bar --

    /** Turned off, what comes in goes straight out, and a node that makes sound or
        notes of its own is silent. It runs all the same, so once it's on again it's
        as if it had been all along. Any thread. */
    std::atomic<bool> off { false };

    /** Whether it has a switch. */
    virtual bool canBeOff() const noexcept { return true; }

    /** Does that to what it has just put out, after process(), fading from one to
        the other over 10 ms. `inputIsIn`: false after processBeforeInput(), when
        there's nothing yet to let through -- so a Delay that's part of a feedback
        loop is silent while it's off, and the loop with it. Audio thread. */
    void applySwitch (const BlockContext& ctx, bool inputIsIn = true) noexcept
    {
        if (off.load (std::memory_order_relaxed) || offAmount > 0.0f || ! hasRun)
            fadeOff (ctx, inputIsIn);
    }

    /** For a node that starts and ends notes by itself (an Arpeggiator).
        Notes are read once per piece, so GraphEngine cuts a piece at each of
        these, as it does at the host's MIDI events: before a piece runs,
        samplesToNextNote() says how many samples after its start the next
        one is, or 0 if one is due as it starts. `transport` is as it will
        be at the piece's start. Audio thread. */
    virtual bool schedulesNotes() const noexcept { return false; }
    virtual int samplesToNextNote (const TransportState& transport) const noexcept
    {
        juce::ignoreUnused (transport);
        return std::numeric_limits<int>::max();
    }

    /**
        True for nodes whose output this block does not depend on their own
        input this block -- only on state carried over from previous blocks
        (a delay line reading from history it already stored, for example).

        NodeGraph::compile() uses this to let a node like this sit inside
        what would otherwise be an unresolvable feedback loop: if a cycle
        can be resolved by not treating this node's *incoming* connections
        as ordering dependencies, compile() does so -- as a second attempt,
        only after a normal, fully sample-accurate ordering attempt has
        already failed. If there's no cycle in the graph at all, this has
        no effect whatsoever: the node behaves exactly like any other,
        waiting for its input like normal. Doesn't affect this node's own
        *outgoing* edges either -- whatever depends on its output still
        correctly waits for it to have run.

        See Nodes/DelayNode.h for the only current example, and
        NodeGraph::compile() for exactly how this gets used.
    */
    virtual bool breaksCyclesAsDelay() const { return false; }

    /** For a node that breaksCyclesAsDelay(): the one input a feedback loop
        should be allowed to arrive through (a Delay's audio In). Its other
        inputs -- a Delay's Time -- stay ordinary dependencies, so a value
        modulating them is never a piece late. nullptr: any input may. */
    virtual InputPort* cycleBreakingInput() noexcept { return nullptr; }

    /** Used instead of process() when this node closes a feedback loop and so
        runs before the node feeding its cycleBreakingInput() has: produce
        this piece's output from what's already stored, without reading that
        input. GraphEngine then calls finishDeferredInput() once the rest of
        the graph has run and the input holds this piece's samples. Together
        they make the loop exactly as long as the node's own delay (as long
        as that's at least a piece long), at any host block size. */
    virtual void processBeforeInput (const BlockContext& ctx) { process (ctx); }
    virtual void finishDeferredInput (const BlockContext& ctx) { juce::ignoreUnused (ctx); }

    const juce::String id;
    const juce::String displayName;

    std::vector<std::unique_ptr<InputPort>> inputs;
    std::vector<std::unique_ptr<OutputPort>> outputs;

    // Editor bookkeeping only -- position on the (future) node canvas.
    // Never touched by the audio thread.
    juce::Point<float> editorPosition;

    // Editor bookkeeping only, same as editorPosition -- a node's chosen
    // size, for the (currently sole) case of a resizable node type (see
    // Editor/NodeComponent::setEditorSize()). 0.0f means "not customized,
    // use the type's own default/computed size" -- most node types never
    // set this at all. Like editorPosition, this is intentionally *not*
    // round-tripped through the text format (Graph/GraphText.cpp) -- the
    // text format doesn't preserve exact layout/visual details for any
    // node, and there's no reason for a resized height to be the one
    // exception.
    float editorWidth = 0.0f;
    float editorHeight = 0.0f;

    // How big the editor last drew it, if it has: for putting other nodes
    // beside it (Graph/Arrange.h). Never saved.
    float drawnWidth = 0.0f, drawnHeight = 0.0f;

    // Whether the engine leaves this node out, because all it feeds is a
    // recording (InputPort::recorded). For the editor, which draws it faded.
    // Written by GraphEngine::rebuild(). Message thread.
    bool idle = false;

protected:
    /** What goes straight out of its first output while it's off, or nullptr if nothing does. */
    virtual InputPort* inputWhenOff() noexcept { return nullptr; }

    /** Whether process() sees to `off` by itself, with moveSwitch(). */
    virtual bool switchesItself() const noexcept { return false; }

    /** How far off it is, 0 to 1, at the start of a piece and at its end. Once a piece. Audio thread. */
    struct Switching { float from = 0.0f, to = 0.0f; };
    Switching moveSwitch (const BlockContext& ctx) noexcept;

    InputPort& addInput (const juce::String& portName);

    /** Adds an input that's only for a signal: see InputPort::signalOnly. */
    InputPort& addSignalInput (const juce::String& portName);

    /** Adds an input that records what's wired into it: see InputPort::recorded. */
    InputPort& addRecordingInput (const juce::String& portName);

    /** Adds a MIDI socket: an input that only a MIDI output can connect
        to, read with InputPort::midiSource(). Nodes put it first. */
    InputPort& addMidiInput (const juce::String& portName = "MIDI");
    OutputPort& addOutput (const juce::String& portName, SignalKind kind = SignalKind::either);

    double sampleRate = 44100.0;
    int maxBlockSize = BlockContext::longestPiece;

private:
    void fadeOff (const BlockContext& ctx, bool inputIsIn) noexcept;

    bool prepared = false;
    bool hasRun = false;      // the audio thread's: one that starts out off is off at once
    float offAmount = 0.0f;   // the audio thread's: where the fade is
};

// -- Here, not in Node.cpp, because every node asks for its inputs in every
// piece, and in a short loop a piece is only a few samples. --

inline const OutputPort* InputPort::source() const noexcept
{
    if (mode.load (std::memory_order_relaxed) != InputSourceMode::connection)
        return nullptr;
    // Acquire: it may have been plugged in this moment, and then what
    // it was prepared with has to be seen too.
    if (const auto* src = sourceNode.load (std::memory_order_acquire))
    {
        const int outIdx = sourceOutputIndex.load (std::memory_order_relaxed);
        if (juce::isPositiveAndBelow (outIdx, (int) src->outputs.size()))
            return src->outputs[(size_t) outIdx].get();
    }
    return nullptr;
}

inline bool InputPort::isStereo() const noexcept
{
    const auto* from = side.load (std::memory_order_relaxed) == Side::both ? source() : nullptr;
    return from != nullptr && from->isStereo();
}

inline const float* InputPort::resolve (const BlockContext& ctx)
{
    if (const auto* from = source())
    {
        const auto takes = side.load (std::memory_order_relaxed);
        return takes == Side::both || ! from->isStereo() ? from->buffer.getReadPointer (0)
                                                         : from->sides.getReadPointer (takes == Side::left ? 0 : 1);
    }
    return resolveUnwired (ctx);
}

inline const float* InputPort::resolveSide (const BlockContext& ctx, int whichSide)
{
    if (const auto* from = source(); from != nullptr && from->isStereo())
    {
        const auto takes = side.load (std::memory_order_relaxed);
        return from->sides.getReadPointer (takes == Side::both ? whichSide : takes == Side::left ? 0 : 1);
    }
    return resolve (ctx);
}

} // namespace gallium
