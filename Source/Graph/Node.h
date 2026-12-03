#pragma once

#include <JuceHeader.h>
#include "BlockContext.h"
#include "MidiState.h"
#include "Macro.h"

#include <atomic>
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
    juce::String name;

    // A MIDI socket (see Node::addMidiInput()): takes only a cable from a
    // MIDI output (a MIDI In node's, or a MIDI Graph Input's), never a
    // constant, a macro or an ordinary signal. Fixed once the port exists.
    bool acceptsMidi = false;

    /** For a MIDI socket: the notes it's wired to (the MIDI In's own
        filtered MidiState), or nullptr when nothing is connected -- in
        which case the node doesn't respond to MIDI at all. Audio thread. */
    const MidiState* midiSource() const noexcept;

    std::atomic<InputSourceMode> mode { InputSourceMode::constant };

    // -- connection mode --
    std::atomic<Node*> sourceNode { nullptr };
    std::atomic<int> sourceOutputIndex { -1 };

    // -- constant mode --
    // TODO(gallium): the Dawdle spec also allows a *constant expression*
    // (e.g. "2 * 440"), not just a bare number. A small expression parser
    // that evaluates down to this same float is a natural follow-up; nothing
    // else in the engine needs to change to support it.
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

    // -- modulation (EXPERIMENT: per-socket modulation depth) --
    // A cable normally *sets* this socket's value: the knob is set aside
    // and the socket reads the cable's signal as it is. With `modulates`
    // on, the cable *moves the knob* instead, Serum-style: the knob
    // (constantValue) stays the centre, and the signal pushes it by
    // modDepth of the knob's travel at full strength (an LFO at +1 moves
    // it up by modDepth, at -1 down by modDepth; an envelope at 1 up by
    // modDepth). That travel is measured in the knob's own scale -- its
    // range and skew (knobMin/knobMax/knobSkew, the same mapping as its
    // slider) -- so on a log-feeling knob like Cutoff a depth is a number
    // of octaves wherever the knob sits, not a number of Hz.
    //
    // hasKnob: the knob's scale is known (its slider published it, or a
    // saved patch carried it). A socket without one can't be modulated
    // this way, and a modulating cable falls back to setting the value.
    std::atomic<bool> modulates { false };
    std::atomic<float> modDepth { 0.25f }; // -1..1 of the knob's travel
    std::atomic<bool> hasKnob { false };
    std::atomic<float> knobMin { 0.0f }, knobMax { 1.0f }, knobSkew { 1.0f };
    std::atomic<float> lastModulated { 0.0f }; // the value last used while modulating, for the editor

    bool isModulating() const noexcept
    {
        return mode.load (std::memory_order_relaxed) == InputSourceMode::connection
            && modulates.load (std::memory_order_relaxed) && hasKnob.load (std::memory_order_relaxed);
    }

    void setKnob (float minValue, float maxValue, float skew) noexcept
    {
        knobMin.store (minValue, std::memory_order_relaxed);
        knobMax.store (maxValue, std::memory_order_relaxed);
        knobSkew.store (skew > 0.0f ? skew : 1.0f, std::memory_order_relaxed);
        hasKnob.store (true, std::memory_order_relaxed);
    }

    // A macro and a modulating cable together (Serum-style): the macro
    // sets where the knob is -- the centre -- and the cable moves it from
    // there. The macro is held in macroSource/macroRangeMin/Max as always;
    // the socket's mode stays `connection`, for the cable.

    /** The macro turning this socket's knob, if any: attached on its own
        (macro mode), or under a cable that moves the knob. */
    Macro* knobMacro() const noexcept
    {
        auto* m = macroSource.load (std::memory_order_relaxed);
        if (m == nullptr)
            return nullptr;
        const auto md = mode.load (std::memory_order_relaxed);
        return (md == InputSourceMode::macro || (md == InputSourceMode::connection && modulates.load (std::memory_order_relaxed))) ? m : nullptr;
    }

    /** Attaches a macro over [rangeMin, rangeMax], keeping a cable that moves
        the knob (the macro then sets its centre). Message thread. */
    void attachMacro (Macro* macro, float rangeMin, float rangeMax) noexcept;

    /** Detaches the macro: back to the knob's own value, still moved by a
        modulating cable if there is one. Message thread. */
    void detachMacro() noexcept;

    /** Where the knob is (before any modulating cable moves it): the
        macro's value through its range, or the knob's own value. */
    float knobCentre() const noexcept;

    /** Where `value` sits along the knob, 0..1, and back -- the slider's own mapping. */
    float knobProportion (float value) const noexcept;
    float knobValueAt (float proportion) const noexcept;

    /** Copies the modulation settings (not the cable itself). */
    void copyModulationFrom (const InputPort& other) noexcept;

    void prepare (int maxBlockSize);

    /** Returns a pointer to ctx.numSamples resolved, ready-to-read values. */
    const float* resolve (const BlockContext& ctx);

private:
    juce::AudioBuffer<float> scratch; // backs constant/midi modes, and silence fallback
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

    // EXPERIMENT: per-socket modulation depth (see InputPort::modulates).
    // A modulator's output -- an Oscillator, Envelope or Random -- starts
    // a new cable into a socket with a knob in modulate mode. Its
    // modulationScale makes its full swing +-1 (an Oscillator's is about
    // +-0.22, its calibrated level), and unipolar marks one that only
    // goes 0..1 (an Envelope), so a depth moves the knob one way only.
    bool modulator = false;
    bool unipolar = false;
    float modulationScale = 1.0f;

    // Whether it's carrying a value rather than sound: always for a value
    // output, never for an audio one, and for an `either` output when it
    // holds steady or goes past +12 dB (louder than sound plausibly gets,
    // like a frequency in Hz). Written by GraphEngine alongside level.
    std::atomic<bool> carriesValue { false };
    std::atomic<juce::uint32> levelTimeMs { 0 };

    void prepare (int maxBlockSize);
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

    /** Called on the audio thread once per block, in topological order. */
    virtual void process (const BlockContext& ctx) = 0;

    /** Called when playback state resets (e.g. host transport relocate/loop). Optional to override. */
    virtual void reset() {}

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

protected:
    InputPort& addInput (const juce::String& portName);

    /** Adds a MIDI socket: an input that only a MIDI output can connect
        to, read with InputPort::midiSource(). Nodes put it first. */
    InputPort& addMidiInput (const juce::String& portName = "MIDI");
    OutputPort& addOutput (const juce::String& portName, SignalKind kind = SignalKind::either);

    double sampleRate = 44100.0;
    int maxBlockSize = 512;
};

} // namespace gallium
