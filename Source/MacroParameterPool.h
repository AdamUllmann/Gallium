#pragma once

#include "Graph/Macro.h"
#include "Graph/NodeGraph.h"

#include <array>
#include <atomic>

namespace gallium
{

/**
    The bridge between NodeGraph's own dynamic Macro list and a host's
    static, fixed-at-construction parameter list.

    A host's automation lanes need a fixed set of parameters declared up
    front (see GalliumAudioProcessor's own constructor for exactly where
    that happens); NodeGraph's macros are the opposite -- created and
    destroyed freely at runtime as the user edits a patch. Rather than
    try to give every possible InputPort its own host parameter (there's
    no fixed set of those to declare either, for the same reason), this
    exposes a fixed pool of Macro::maxMacroSlots generic parameters and
    lets each *macro* claim one -- "automate any parameter" then falls
    out of the mapping this app already had before this feature existed
    (a macro can already be attached to any modulatable InputPort, see
    the "Macros" section of docs/dev/NOTES_BY_CLAUDE.md) rather than needing a second,
    parallel automation-target mechanism of its own.

    **Audio-thread safety.** Every existing raw pointer the audio thread
    ever follows into the graph (InputPort::macroSource is the existing
    example) is a pointer *embedded in an object the audio thread already
    has another, safe reason to be holding onto* -- never something
    reached by iterating one of NodeGraph's own std::vectors directly,
    since those aren't safe for the audio thread to walk while the
    message thread might concurrently be mutating them (NodeGraph's own
    mutating methods are message-thread-only *by convention*, not behind
    a lock -- see e.g. GraphEngine.h's own comment on why nodes instead
    go through a compiled, published RenderSequence snapshot). This class
    follows the same discipline for the *reverse* direction (host
    parameter -> which macro does it currently belong to): macroForSlot
    below is a fixed-size, lock-free array of raw Macro* the audio thread
    only ever indexes by a *fixed, known-in-advance* slot number and
    reads via std::atomic -- never something reached by walking
    NodeGraph::getMacros() itself. Every place a Macro can be destroyed
    (NodeGraph::removeMacro(), NodeGraph::clear()) must clear this
    array's matching slot(s) *before* doing so -- see clearSlot()'s own
    comment, and its call sites, for the full list; this mirrors
    NodeGraph::removeMacro()'s own existing "clear every macroSource
    pointing at this macro before destroying it" discipline exactly, just
    for this array instead of InputPort's own field.

    Owns nothing else -- every juce::AudioParameterFloat* passed in here
    is owned by whichever juce::AudioProcessor called addParameter() on
    it (GalliumAudioProcessor's constructor), the same as every other
    AudioProcessorParameter in any JUCE plugin, and is never destroyed
    for the lifetime of that processor -- which is what makes it safe for
    the audio thread to hold onto these particular pointers permanently,
    unlike Macro* itself.
*/
class MacroParameterPool
{
public:
    explicit MacroParameterPool (std::array<juce::AudioParameterFloat*, (size_t) Macro::maxMacroSlots> parametersToUse) noexcept
        : parameters (parametersToUse)
    {
        // Explicit, rather than relying solely on macroForSlot's own
        // default member initializer below to zero-initialize every
        // std::atomic<Macro*> -- this is audio-thread-safety-critical
        // state (see this class's own header comment), worth being
        // unambiguous about rather than trusting C++17 aggregate
        // value-initialization of a std::array<std::atomic<...>> to do
        // the right thing on every compiler this might ever be built
        // with.
        for (auto& slot : macroForSlot)
            slot.store (nullptr, std::memory_order_relaxed);
    }

    juce::AudioParameterFloat* getParameter (int slot) const noexcept
    {
        return juce::isPositiveAndBelow (slot, Macro::maxMacroSlots) ? parameters[(size_t) slot] : nullptr;
    }

    /** True once every slot already belongs to some macro in `graph` --
        MacroToolbar checks this to disable its own "+" button rather
        than let the user create a macro that can never become
        host-automatable. Message-thread only, same as everything else
        that reads NodeGraph::getMacros() directly. */
    bool isFull (const NodeGraph& graph) const noexcept
    {
        return graph.getMacros().size() >= (size_t) Macro::maxMacroSlots;
    }

    /** Audio-thread, once per block (see GalliumAudioProcessor::
        processBlock()'s own call site, before engine.process() so every
        node sees this block's current value): refreshes every
        slot-owning macro's own Macro::value from whichever parameter
        owns its slot, entirely through macroForSlot below -- never
        NodeGraph::getMacros() itself, see this class's own header
        comment for why. The host's own parameter is the single source
        of truth for a macro that has a slot -- this is a read, never a
        write, so it can never fight a host automation write or a
        UI-driven setValueNotifyingHost() from setValueFromUI() below;
        both just show up here on whichever block runs next. A slot with
        no macro currently owning it (nullptr) is simply skipped, and a
        macro with no slot at all (hostSlot == -1) is untouched here,
        same as it always was before this feature existed. */
    void syncFromHost() const noexcept
    {
        for (int slot = 0; slot < Macro::maxMacroSlots; ++slot)
        {
            auto* m = macroForSlot[(size_t) slot].load (std::memory_order_acquire);
            if (m == nullptr)
                continue;

            if (auto* p = getParameter (slot))
                m->value.store (p->get(), std::memory_order_relaxed);
        }
    }

    /** Message-thread: routes a macro's own UI-driven value change (its
        rotary knob) through the host parameter that owns its slot,
        rather than writing Macro::value directly, so the host actually
        sees the change -- for automation recording/display, and so the
        very next block's syncFromHost() above reads back exactly this
        value rather than momentarily reverting it. No-op if `slot` is
        -1 (no host slot) -- MacroToolbar::setMacroValue() handles that
        case itself by falling back to a direct write, the same as
        before this feature existed. */
    void setValueFromUI (int slot, float newValue) const noexcept
    {
        if (auto* p = getParameter (slot))
            p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, newValue));
    }

    /** What the parameter in `slot` makes of a value: it moves in steps of
        1%. For Macro::byHand, which has to be what's heard. */
    float stepped (int slot, float value) const
    {
        const auto* p = getParameter (slot);
        return p != nullptr ? p->getNormalisableRange().snapToLegalValue (value) : value;
    }

    /** Assigns a stable hostSlot to any macro in `graph` that doesn't
        already hold a valid, unique one, republishes macroForSlot to
        exactly match the result (every slot ends up pointing at
        whichever macro in `graph` now owns it, or nullptr if none does),
        then pushes every now-slotted macro's own current Macro::value
        into its parameter -- without that last step, a value that came
        from somewhere other than the parameter itself (most notably a
        freshly restored state blob's own saved value, see
        Graph/GraphState.cpp) would simply be overwritten right back to
        whatever the parameter already held the moment syncFromHost()
        next runs, silently losing it. This does mean an already-slotted,
        unchanged macro gets a harmless redundant
        setValueNotifyingHost() call too on every call here, not just a
        newly-slotted one -- acceptable given how rarely this runs (macro
        creation, a text-mode Save & Apply, a state restore), not
        something worth a separate "did this one actually change" check
        of its own. See Macro::hostSlot's own comment for every point in
        the codebase that needs to call this and why. A macro already
        holding a valid slot no *other* macro in the same graph has
        claimed keeps that slot unchanged; reassigning a macro that
        doesn't need it would silently move a user's existing automation
        lane out from under them for no reason. Leaves hostSlot at -1 for
        any macro past the point every slot is already taken -- see
        syncFromHost()'s own comment for what that means in practice.
        Message-thread only, like every other NodeGraph-mutating call in
        this codebase -- safe with respect to the audio thread because
        every macroForSlot write here only ever points at a macro that's
        genuinely still alive in `graph` at the moment this runs, or at
        nullptr; it's never what makes a slot's old macro *stop* being
        alive (that's always the caller's own responsibility, via
        clearSlot()/clearAllSlots() below, called *before* the actual
        destruction -- see this class's own header comment). */
    void reconcileSlots (NodeGraph& graph);

    /** Must be called *before* destroying the macro that currently owns
        `slot` (NodeGraph::removeMacro(), NodeGraph::clear()) -- clears
        macroForSlot[slot] first, so the audio thread's very next
        syncFromHost() (which could interleave at any point relative to
        the destruction below, running on its own independent thread)
        never dereferences a Macro that's already gone. No-op for slot
        -1 (a macro with no slot needs nothing cleared here). See this
        class's own header comment for the full list of call sites this
        has to cover. */
    void clearSlot (int slot) noexcept
    {
        if (juce::isPositiveAndBelow (slot, Macro::maxMacroSlots))
            macroForSlot[(size_t) slot].store (nullptr, std::memory_order_release);
    }

    /** Same as clearSlot(), for every slot at once -- call before
        NodeGraph::clear(), which can destroy several macros in one
        call. */
    void clearAllSlots() noexcept
    {
        for (auto& slot : macroForSlot)
            slot.store (nullptr, std::memory_order_release);
    }

private:
    std::array<juce::AudioParameterFloat*, (size_t) Macro::maxMacroSlots> parameters;

    // Lock-free, audio-thread-readable -- see this class's own header
    // comment for the full safety discipline this requires from every
    // caller that can destroy a Macro. Message-thread-writable (only
    // ever from reconcileSlots()/clearSlot()/clearAllSlots() above).
    std::array<std::atomic<Macro*>, (size_t) Macro::maxMacroSlots> macroForSlot {};
};

} // namespace gallium
