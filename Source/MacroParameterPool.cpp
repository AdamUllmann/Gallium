#include "MacroParameterPool.h"

namespace gallium
{

void MacroParameterPool::reconcileSlots (NodeGraph& graph)
{
    std::array<gallium::Macro*, (size_t) Macro::maxMacroSlots> ownerForSlot {};

    // First pass: keep every macro that already holds a valid slot no
    // *other* macro (earlier in this same pass) has claimed yet.
    for (auto& m : graph.getMacros())
    {
        if (juce::isPositiveAndBelow (m->hostSlot, Macro::maxMacroSlots) && ownerForSlot[(size_t) m->hostSlot] == nullptr)
            ownerForSlot[(size_t) m->hostSlot] = m.get();
        else
            m->hostSlot = -1; // out of range, or a duplicate of an earlier macro's -- reassigned below
    }

    // Second pass: hand out the lowest still-free slot to anything left
    // needing one.
    for (auto& m : graph.getMacros())
    {
        if (m->hostSlot >= 0)
            continue;

        for (int slot = 0; slot < Macro::maxMacroSlots; ++slot)
        {
            if (ownerForSlot[(size_t) slot] == nullptr)
            {
                m->hostSlot = slot;
                ownerForSlot[(size_t) slot] = m.get();
                break;
            }
        }
        // If every slot is already taken, hostSlot simply stays -1 --
        // see this method's own header comment.
    }

    // First, before the audio thread can see any of these macros: it copies
    // parameter to macro every block (syncFromHost()), so a block landing
    // between publishing a macro and pushing its value would overwrite the
    // value with whatever the last patch left in the parameter.
    //
    // Push each now-slotted macro's own current value into its
    // parameter -- without this, a macro whose value came from
    // somewhere other than the parameter itself (a freshly restored
    // state blob's own saved value, see Graph/GraphState.cpp; a brand
    // new macro's default 0) would simply be overwritten right back to
    // whatever the parameter already held the very next time
    // syncFromHost() runs, silently losing it. setValueNotifyingHost()
    // rather than a quieter set -- see this method's own header comment
    // on why calling it here, not just from a genuine UI drag, is an
    // acceptable, minor imprecision rather than something worth a
    // separate quiet-set code path of its own.
    for (int slot = 0; slot < Macro::maxMacroSlots; ++slot)
        if (auto* m = ownerForSlot[(size_t) slot])
            if (auto* p = getParameter (slot))
            {
                if (std::abs (m->getValueByHand() - m->value.load()) < 0.006f)
                    m->byHand = stepped (slot, m->value.load());
                p->setValueNotifyingHost (m->value.load());
            }

    // Publish: every slot ends up pointing at exactly whichever macro
    // now owns it (possibly the same one it already pointed to), or
    // nullptr if none does. Safe with respect to the audio thread --
    // see this method's own header comment and this class's own header
    // comment for why: every macro this ever points at is still
    // genuinely alive in `graph` at this exact moment.
    for (int slot = 0; slot < Macro::maxMacroSlots; ++slot)
        macroForSlot[(size_t) slot].store (ownerForSlot[(size_t) slot], std::memory_order_release);
}

} // namespace gallium
