#include "SubgraphNodeComponent.h"
#include "NodeGraphCanvas.h"
#include "Skin.h"
#include "ModulationUi.h"
#include "../Graph/Project.h"

namespace gallium::editor
{

// ---------------------------------------------------------------------------
// MacroPortKnob

MacroPortKnob::MacroPortKnob (gallium::SubgraphNode& nodeToControl, int index, MacroLinkController& controller)
    : node (nodeToControl), inputIndex (index), linkController (controller)
{
    setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    setRange (0.0, 1.0, 0.001);
    setValue ((double) port().constantValue.load(), juce::dontSendNotification);
    setPopupDisplayEnabled (true, true, nullptr);

    onValueChange = [this]
    {
        // Its own value -- also the centre a modulating cable moves it around.
        if (port().mode.load() == gallium::InputSourceMode::constant || port().isModulating())
            port().constantValue = (float) getValue();
    };

    port().setKnob (0.0f, 1.0f, 1.0f); // a 0..1 knob: what a modulating cable moves it along

    const auto c = getMacroColour();
    setColour (juce::Slider::rotarySliderFillColourId, c);
    setColour (juce::Slider::thumbColourId, c);

    startTimerHz (20);
}

MacroPortKnob::~MacroPortKnob()
{
    stopTimer();
}

juce::Colour MacroPortKnob::getMacroColour() const
{
    if (auto* m = node.getMacroForInput (inputIndex))
        return m->colour;
    return gallium::skin::get().categories.utility;
}

void MacroPortKnob::timerCallback()
{
    const auto c = getMacroColour();
    if (findColour (juce::Slider::rotarySliderFillColourId) != c)
    {
        setColour (juce::Slider::rotarySliderFillColourId, c);
        setColour (juce::Slider::thumbColourId, c);
    }

    const auto mode = port().mode.load();

    if (mode == gallium::InputSourceMode::connection)
    {
        // Enabled either way, so right-click can switch how the cable acts.
        setEnabled (true);
        const bool modulating = port().isModulating();
        setAlpha (modulating ? 1.0f : 0.45f);
        setTooltip (modulation::tooltipFor (port()));
        if (modulating && ! isMouseButtonDown())
        {
            // Where its macro puts it, or its own value.
            const float centre = port().knobMacro() != nullptr ? port().knobMacro()->value.load() * (port().macroRangeMax.load() - port().macroRangeMin.load()) + port().macroRangeMin.load()
                                                                : port().constantValue.load();
            setValue ((double) centre, juce::dontSendNotification);
            if (port().lastModulated.load() != lastShownModulated)
            {
                lastShownModulated = port().lastModulated.load();
                repaint();
            }
        }
        return;
    }

    setAlpha (1.0f);
    setTooltip ({});
    setEnabled (mode == gallium::InputSourceMode::constant || mode == gallium::InputSourceMode::macro);

    if (isMouseButtonDown())
        return;

    if (mode == gallium::InputSourceMode::constant)
    {
        setValue ((double) port().constantValue.load(), juce::dontSendNotification);
        return;
    }

    // Driven by something else: show what the inner macro actually
    // received this block (SubgraphInputStage keeps Macro::value current).
    if (auto* m = node.getMacroForInput (inputIndex))
        setValue ((double) m->value.load(), juce::dontSendNotification);

    repaint();
}

void MacroPortKnob::mouseDown (const juce::MouseEvent& e)
{
    const auto mode = port().mode.load();

    if (e.mods.isPopupMenu())
    {
        if (mode == gallium::InputSourceMode::connection)
        {
            modulation::showMenu (port(), *this, [this] { repaint(); });
            return;
        }
        if (mode != gallium::InputSourceMode::macro)
            return;

        juce::PopupMenu menu;
        menu.addItem (1, "Unassign from Macro");
        menu.showMenuAsync (juce::PopupMenu::Options(),
            [safeThis = juce::Component::SafePointer<MacroPortKnob> (this)] (int result)
            {
                if (safeThis == nullptr || result != 1)
                    return;
                safeThis->port().detachMacro();
                safeThis->repaint();
            });
        return;
    }

    if (mode == gallium::InputSourceMode::macro)
        return; // follows its parent macro -- nothing to drag

    if (mode == gallium::InputSourceMode::connection)
    {
        if (! port().isModulating())
            return; // the cable sets the value: nothing to drag

        if (e.mods.isAltDown() || e.position.getDistanceFrom (depthHandlePosition()) <= 7.0f)
        {
            draggingDepth = true;
            depthDragStartY = e.position.y;
            depthDragStartDepth = port().modDepth.load();
            repaint();
            return;
        }
        if (linkController.getArmedMacro() != nullptr && port().knobMacro() == nullptr)
        {
            awaitingArmDrag = true; // claim the armed macro: it'll set the centre
            armStart = e.position;
            return;
        }
        if (port().knobMacro() != nullptr)
            return; // its macro sets the centre: only the depth to drag
        juce::Slider::mouseDown (e); // the knob itself: the centre the cable moves around
        return;
    }

    if (mode == gallium::InputSourceMode::constant && linkController.getArmedMacro() != nullptr)
    {
        awaitingArmDrag = true;
        armStart = e.position;
        return;
    }

    juce::Slider::mouseDown (e);
}

void MacroPortKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingDepth)
    {
        // Up for more, down for less (or negative); Shift for finer.
        const float perPixel = e.mods.isShiftDown() ? 0.0025f : 0.01f;
        port().modDepth = juce::jlimit (-1.0f, 1.0f, depthDragStartDepth + (depthDragStartY - e.position.y) * perPixel);
        repaint();
        return;
    }

    if (port().isModulating() && ! awaitingArmDrag)
    {
        if (port().knobMacro() == nullptr)
            juce::Slider::mouseDrag (e);
        return;
    }

    if (awaitingArmDrag)
    {
        if (e.position.getDistanceFrom (armStart) >= 4.0f)
        {
            awaitingArmDrag = false;

            if (auto* parentMacro = linkController.getArmedMacro())
            {
                // The full knob range: the parent macro sweeps this inner
                // macro from 0 to 1, exactly as if you'd turned this knob.
                port().attachMacro (parentMacro, 0.0f, 1.0f); // keeps a cable that moves the knob
                linkController.setArmedMacro (nullptr);

                if (auto* parent = getParentComponent())
                    parent->repaint();
            }
        }
        return;
    }

    if (port().mode.load() != gallium::InputSourceMode::constant)
        return;

    juce::Slider::mouseDrag (e);
}

void MacroPortKnob::mouseUp (const juce::MouseEvent& e)
{
    if (draggingDepth)
    {
        draggingDepth = false;
        repaint();
        return;
    }

    if (port().isModulating() && ! awaitingArmDrag)
    {
        juce::Slider::mouseUp (e);
        return;
    }

    if (awaitingArmDrag)
    {
        awaitingArmDrag = false;
        return;
    }

    if (port().mode.load() != gallium::InputSourceMode::constant)
        return;

    juce::Slider::mouseUp (e);
}

float MacroPortKnob::ringRadius() const
{
    // Just inside the macro's ring when a macro sets the centre too.
    return juce::jmin (getWidth(), getHeight()) * 0.5f - (port().knobMacro() != nullptr ? 6.0f : 2.5f);
}

float MacroPortKnob::angleFor (float proportion) const
{
    const auto rotary = getRotaryParameters();
    return rotary.startAngleRadians + juce::jlimit (0.0f, 1.0f, proportion) * (rotary.endAngleRadians - rotary.startAngleRadians);
}

juce::Point<float> MacroPortKnob::depthHandlePosition() const
{
    const float p0 = port().knobProportion (port().knobCentre());
    const float a = angleFor (p0 + port().modDepth.load());
    const auto c = getLocalBounds().toFloat().getCentre();
    return c + juce::Point<float> (std::sin (a), -std::cos (a)) * ringRadius();
}

void MacroPortKnob::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);

    if (port().isModulating())
    {
        // The ring: from the knob's position to where the cable's full
        // swing takes it, faintly the other way for a two-way cable.
        const auto colour = modulation::colourFor (port());
        const auto c = getLocalBounds().toFloat().getCentre();
        const float r = ringRadius();
        const float p0 = port().knobProportion (port().knobCentre());
        const float depth = port().modDepth.load();

        const auto arc = [&] (float from, float to, float alpha, float thickness)
        {
            juce::Path path;
            path.addCentredArc (c.x, c.y, r, r, 0.0f, angleFor (from), angleFor (to), true);
            g.setColour (colour.withAlpha (alpha));
            g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        if (! modulation::isUnipolar (port()))
            arc (p0, p0 - depth, 0.35f, 2.5f);
        arc (p0, p0 + depth, 0.95f, 2.5f);

        // Where the cable has it now, and the dot to drag.
        const float aNow = angleFor (port().knobProportion (port().lastModulated.load()));
        const auto now = c + juce::Point<float> (std::sin (aNow), -std::cos (aNow)) * r;
        g.setColour (colour.brighter (0.6f));
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (now));
        const auto handle = depthHandlePosition();
        g.setColour (colour);
        g.fillEllipse (juce::Rectangle<float> (draggingDepth ? 8.0f : 6.0f, draggingDepth ? 8.0f : 6.0f).withCentre (handle));

        if (draggingDepth)
        {
            g.setFont (juce::FontOptions (9.5f));
            g.setColour (colour.brighter (0.5f));
            g.drawText (modulation::depthText (depth), getLocalBounds().toFloat().withSizeKeepingCentre (40.0f, 12.0f),
                        juce::Justification::centred, false);
        }
    }

    // A ring in the *parent* macro's colour while one drives this knob
    // (on its own, or setting the centre a cable moves it around).
    if (auto* parentMacro = port().knobMacro())
        {
            const auto ring = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (parentMacro->colour.withMultipliedAlpha (0.2f));
            g.drawEllipse (ring, 4.0f);
            g.setColour (parentMacro->colour);
            g.drawEllipse (ring, 1.5f);
        }
}

// ---------------------------------------------------------------------------
// SubgraphNodeComponent

SubgraphNodeComponent::SubgraphNodeComponent (gallium::SubgraphNode& nodeToShow, MacroLinkController& linkController, const NodeComponentContext& ctx)
    : NodeComponent (nodeToShow), subgraph (nodeToShow), context (ctx)
{
    nodeWidth = 210;

    openButton.setTooltip ("Open this subgraph in the editor");
    openButton.getProperties().set ("skinRole", "open");
    openButton.onClick = [this]
    {
        if (context.openSubgraph)
            context.openSubgraph (subgraph.id);
    };
    addAndMakeVisible (openButton);

    perNoteToggle.setTooltip ("Everything inside this subgraph plays once per note: each key gets its own copy.");
    perNoteToggle.setToggleState (subgraph.perNote.load(), juce::dontSendNotification);
    for (int n : { 1, 2, 4, 6, 8, 12, 16, 24, 32, 48, 64 })
        voicesBox.addItem (juce::String (n) + (n == 1 ? " voice" : " voices"), n);
    voicesBox.setSelectedId (subgraph.voices.load(), juce::dontSendNotification);
    voicesBox.setEnabled (subgraph.perNote.load());
    const auto changed = [this]
    {
        subgraph.perNote = perNoteToggle.getToggleState();
        subgraph.voices = juce::jmax (1, voicesBox.getSelectedId());
        voicesBox.setEnabled (subgraph.perNote.load());
        if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
            canvas->graphChangedByNode();
    };
    perNoteToggle.onClick = changed;
    voicesBox.onChange = changed;
    addAndMakeVisible (perNoteToggle);
    addAndMakeVisible (voicesBox);

    for (int i = subgraph.getNumSignalInputs(); i < (int) subgraph.inputs.size(); ++i)
    {
        auto knob = std::make_unique<MacroPortKnob> (subgraph, i, linkController);
        addAndMakeVisible (*knob);
        knobs.push_back (std::move (knob));
    }

    lastTitle = getTitleText();
    lastStatus = getStatusText();

    updateSize();
    startTimerHz (4); // picks up renames / status changes made elsewhere (the explorer, the graph inside)
}

SubgraphNodeComponent::~SubgraphNodeComponent()
{
    stopTimer();
}

juce::String SubgraphNodeComponent::getTitleText() const
{
    if (context.project != nullptr)
        if (auto* def = context.project->getLibrary().find (subgraph.getDefinitionId()))
            return def->name;

    return subgraph.getDefinitionId();
}

juce::String SubgraphNodeComponent::getStatusText() const
{
    if (subgraph.perNote.load())
    {
        const int playing = subgraph.playing->load (std::memory_order_relaxed);
        if (playing > 0)
            return "Per note - " + juce::String (playing) + " playing";
    }

    if (context.project == nullptr)
        return {};

    const auto* def = context.project->getLibrary().find (subgraph.getDefinitionId());
    if (def == nullptr)
        return "Missing graph";

    if (def->draft)
        return def->derivedFrom.isNotEmpty() ? "Modified - not saved" : "New - not saved";

    const int uses = context.project->countInstances (def->id);
    return uses > 1 ? "Linked - used " + juce::String (uses) + " times" : juce::String ("Saved graph");
}

void SubgraphNodeComponent::timerCallback()
{
    const auto title = getTitleText();
    const auto status = getStatusText();

    if (title != lastTitle || status != lastStatus)
    {
        lastTitle = title;
        lastStatus = status;
        repaint();
    }
}

int SubgraphNodeComponent::getExtraContentHeight() const
{
    return statusRowHeight + openRowHeight + perNoteRowHeight + 8 + (int) knobs.size() * macroRowHeight + 6;
}

juce::Rectangle<int> SubgraphNodeComponent::macroRowBounds (int macroRow) const
{
    const int top = extraTop + statusRowHeight + openRowHeight + perNoteRowHeight + 8 + macroRow * macroRowHeight;
    return { 0, top, getWidth(), macroRowHeight };
}

juce::Rectangle<float> SubgraphNodeComponent::macroDotBounds (int macroRow) const
{
    const auto row = macroRowBounds (macroRow).toFloat();
    return { 4.0f, row.getCentreY() - 4.0f, 8.0f, 8.0f };
}

void SubgraphNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    extraTop = area.getY();

    area.removeFromTop (statusRowHeight);
    openButton.setBounds (area.removeFromTop (openRowHeight).reduced (8, 0));
    auto row = area.removeFromTop (perNoteRowHeight).reduced (6, 3);
    voicesBox.setBounds (row.removeFromRight (96));
    perNoteToggle.setBounds (row);

    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        const auto row = macroRowBounds (i);
        const int size = macroRowHeight - 2;
        knobs[(size_t) i]->setBounds (row.getRight() - 6 - size, row.getY() + 1, size, size);
    }
}

juce::Point<float> SubgraphNodeComponent::getInputPortCenter (int index) const
{
    const int macroRow = index - subgraph.getNumSignalInputs();
    if (macroRow < 0)
        return NodeComponent::getInputPortCenter (index);
    return macroDotBounds (macroRow).getCentre();
}

void SubgraphNodeComponent::paint (juce::Graphics& g)
{
    NodeComponent::paint (g);

    g.setFont (juce::Font (11.5f, juce::Font::italic));
    const auto& colours = gallium::skin::get().colours;
    g.setColour (colours.textDim);
    g.drawText (lastStatus, juce::Rectangle<int> (10, extraTop, getWidth() - 20, statusRowHeight),
                juce::Justification::centredLeft);

    g.setFont (juce::Font (12.5f));

    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        const int inputIndex = subgraph.getNumSignalInputs() + i;
        auto& in = *subgraph.inputs[(size_t) inputIndex];
        const auto* parentMacro = in.mode.load() == gallium::InputSourceMode::macro ? in.macroSource.load() : nullptr;

        gallium::skin::drawPortDot (g, macroDotBounds (i), parentMacro != nullptr ? parentMacro->colour : colours.portIn,
                                    in.mode.load() != gallium::InputSourceMode::constant);

        auto row = macroRowBounds (i);
        auto label = row.withTrimmedLeft (18).withTrimmedRight (macroRowHeight + 6);

        // A small swatch in the inner macro's colour, then its name.
        g.setColour (knobs[(size_t) i]->getMacroColour());
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) label.getX(), (float) row.getCentreY() - 5.0f, 4.0f, 10.0f), 2.0f);
        g.setColour (colours.textSecondary);
        g.drawText (in.name, label.withTrimmedLeft (9), juce::Justification::centredLeft);
    }
}

} // namespace gallium::editor
