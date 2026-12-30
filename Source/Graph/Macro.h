#pragma once

#include <JuceHeader.h>

#include <atomic>

namespace gallium
{

/**
    A single macro control: one knob that can drive any number of
    InputPorts across the whole graph at once, each through its own
    independently-configured [min, max] range.

    Deliberately not a Node -- it doesn't process audio, produce a
    per-sample signal, or participate in NodeGraph::compile()'s topology
    at all. It's a message-thread UI concept (Editor/MacroToolbar) with
    exactly one piece of state the audio thread ever touches: `value`
    itself, read directly by InputPort::resolve() for any port currently
    attached to it (InputPort::mode == InputSourceMode::macro).

    Lives in NodeGraph as a std::shared_ptr<Macro>, the same ownership
    shape as Node, and for the same reason: InputPort::macroSource holds
    a raw Macro* (mirroring sourceNode's raw Node*), so the object needs a
    stable address for as long as anything might still be pointing at it.
    NodeGraph::removeMacro() clears macroSource on every port currently
    attached before the Macro itself is destroyed, so that pointer can
    never dangle -- see its own comment for why a plain linear scan over
    every node's every port, rather than Macro tracking its own reverse
    list of attachments, is the simpler and equally correct choice here
    (attachment/removal is a rare, message-thread-only UI action, not
    something happening at audio rate).

    id is a stable, graph-unique identifier (like Node::id), used to refer
    to this macro from the text format and from InputPort::resolve()'s
    callers without needing to pass the object itself around. name and
    colour are freely editable by the user at any time and purely
    cosmetic to the audio engine -- NodeComponent reads colour directly
    to recolour a port dot the moment its InputPort::mode becomes macro
    (and reverts it the moment removeMacro() sets that mode back to
    constant), but nothing about how the macro *sounds* depends on either.

    **hostSlot: which of a fixed pool of host-automatable parameters this
    macro currently owns**, -1 meaning none (see MacroParameterPool.h for
    the pool itself, and the "Host automation" section of
    docs/dev/NOTES_BY_CLAUDE.md for the full design). Assigned once, kept stable for this macro's lifetime
    (not derived from its position in NodeGraph::getMacros(), which can
    shift as other macros are added/removed), and reconciled --
    MacroParameterPool::reconcileSlots() -- at every point a macro can
    come into existence without one already set: MacroToolbar::addMacro(),
    a state restore whose own hostslot data is missing or conflicts with
    another macro's (Graph/GraphState.cpp), or a plain-text Save & Apply,
    whose format doesn't carry hostSlot at all (GraphEditorPanel::
    applyText()). A macro whose hostSlot is -1 because every slot was
    already taken when it needed one still works exactly like a macro
    always did before this feature existed -- settable from its own UI
    knob, attachable to any InputPort -- just not host-automatable until
    a slot frees up.
*/
struct Macro
{
    // A fixed cap, not an implementation detail: this is the actual
    // number of host-automatable parameter slots GalliumAudioProcessor
    // declares at construction (see its own comment for why the pool has
    // to be fixed-size at all), so it's also the real, user-facing limit
    // on how many macros can exist at once -- MacroToolbar disables its
    // own "+" button once this many already exist, rather than silently
    // creating a macro with no hostSlot and no way to ever get one.
    // It was 16 up to 0.1.4, and can be raised again: the new parameters
    // go after the ones there are (docs/dev/COMPATIBILITY.md).
    static constexpr int maxMacroSlots = 32;

    // A subgraph's macros are the knobs on its node, and this many already
    // make a very tall one.
    static constexpr int maxInSubgraph = 16;

    juce::String id;
    juce::String name;
    juce::Colour colour { 0xff4fa3e0 };

    // Normalised 0..1 -- what "the knob" is currently set to. Each
    // attached InputPort maps this into its own [min, max] independently
    // (see InputPort::macroRangeMin/macroRangeMax), so this single value
    // can drive several completely different-looking ranges at once.
    //
    // While hostSlot >= 0, this is a per-block *cached read* of that
    // slot's own AudioParameterFloat, refreshed by
    // MacroParameterPool::syncFromHost() -- not something the UI writes
    // directly any more (MacroToolbar::setMacroValue() routes a UI drag
    // through MacroParameterPool::setValueFromUI() instead, precisely so
    // the host sees it too). Still a plain, directly-written atomic for
    // the hostSlot == -1 case, same as before this feature existed.
    std::atomic<float> value { 0.0f };

    // Where it was last put by hand (or by opening the patch), rather than by
    // the host's automation: what a recording of something it turns is made
    // at (Graph/Resample.h), so that automation doesn't change recordings.
    // Below 0: nowhere yet, the same as value. Message thread.
    float byHand = -1.0f;
    float getValueByHand() const noexcept { return byHand >= 0.0f ? byHand : value.load (std::memory_order_relaxed); }

    // -1 == no host parameter slot currently owned -- see this struct's
    // own header comment.
    int hostSlot = -1;

    // -- Subgraph macros only (see Nodes/SubgraphNode.h) --
    //
    // A macro that lives inside a subgraph isn't driven by its own knob
    // or by a host parameter: it's driven by the matching input on the
    // Subgraph node in the parent graph, which can be a knob, a wired
    // signal, MIDI or a parent macro. SubgraphInputStage writes that
    // input's resolved, 0..1-clamped block into `signal` every block
    // (audio thread, before any inner node that reads this macro runs --
    // NodeGraph::compile() orders it that way) and sets signalActive, so
    // InputPort::resolve() can map it per sample rather than per block --
    // an LFO wired into a subgraph macro stays smooth instead of stepping
    // once per host buffer. `value` is still updated too (to the block's
    // first sample) so knobs/UI that poll it keep showing something
    // sensible. Root-graph macros never set signalActive, so their
    // behaviour is exactly what it was before subgraphs existed.
    //
    // Sized by SubgraphInputStage::prepare() on the message thread, with
    // avoidReallocating, the same convention every port buffer uses.
    juce::AudioBuffer<float> signal;
    std::atomic<bool> signalActive { false };
};

} // namespace gallium
