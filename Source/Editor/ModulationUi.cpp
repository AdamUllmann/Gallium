#include "ModulationUi.h"
#include "Skin.h"
#include "../Graph/Macro.h"

namespace gallium::editor::modulation
{

namespace
{
    const gallium::OutputPort* sourceOutput (const gallium::InputPort& port)
    {
        auto* src = port.sourceNode.load();
        const int idx = port.sourceOutputIndex.load();
        if (src == nullptr || ! juce::isPositiveAndBelow (idx, (int) src->outputs.size()))
            return nullptr;
        return src->outputs[(size_t) idx].get();
    }
}

juce::Colour colourFor (const gallium::InputPort& port)
{
    if (auto* src = port.sourceNode.load())
        return gallium::skin::get().categoryColourFor (src->displayName);
    return gallium::skin::get().colours.accent;
}

bool isUnipolar (const gallium::InputPort& port)
{
    auto* out = sourceOutput (port);
    return out != nullptr && out->unipolar;
}

juce::String depthText (float depth)
{
    const int percent = juce::roundToInt (depth * 100.0f);
    return (percent > 0 ? "+" : "") + juce::String (percent) + "%";
}

void showMenu (gallium::InputPort& port, juce::Component& owner, std::function<void()> changed)
{
    const bool modulating = port.modulates.load();
    const bool canModulate = port.hasKnob.load();

    juce::PopupMenu menu;
    menu.addSectionHeader ("The cable plugged in here");
    menu.addItem (1, "Moves the knob (modulates it)", canModulate, modulating && canModulate);
    menu.addItem (2, "Sets the value", true, ! modulating || ! canModulate);
    if (modulating && canModulate)
    {
        menu.addSeparator();
        menu.addItem (3, "Flip the direction (" + depthText (port.modDepth.load()) + " to "
                             + depthText (-port.modDepth.load()) + ")");
    }
    if (auto* macro = port.knobMacro())
    {
        menu.addSeparator();
        menu.addItem (4, "Unassign from Macro \"" + macro->name + "\"");
    }

    menu.showMenuAsync (juce::PopupMenu::Options(),
        [&port, changed, safeOwner = juce::Component::SafePointer<juce::Component> (&owner)] (int result)
    {
        // The control (and with it, its node and port) may be gone by now.
        if (result == 0 || safeOwner == nullptr)
            return;

        if (result == 1)
        {
            if (std::abs (port.modDepth.load()) < 1.0e-4f)
                port.modDepth = 0.25f;
            port.modulates = true;
        }
        else if (result == 2)
        {
            port.modulates = false;
        }
        else if (result == 3)
        {
            port.modDepth = -port.modDepth.load();
        }
        else if (result == 4)
        {
            port.detachMacro();
        }
        if (changed)
            changed();
    });
}

juce::String tooltipFor (const gallium::InputPort& port)
{
    if (port.isModulating())
        return "A cable moves this knob by " + depthText (port.modDepth.load())
             + (port.knobMacro() != nullptr ? juce::String (", from where its macro puts it") : juce::String())
             + ". Drag the dot at the end of its bar, or Alt-drag, to change how far. Right-click for options.";
    return "A cable sets this. Right-click to make it move the knob instead.";
}

} // namespace gallium::editor::modulation
