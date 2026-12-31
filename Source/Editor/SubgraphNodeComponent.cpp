#include "SubgraphNodeComponent.h"
#include "NodeComponent.h"
#include "NodeGraphCanvas.h"
#include "Skin.h"
#include "../Graph/Project.h"

#include <utility>

namespace gallium::editor
{

// ---------------------------------------------------------------------------
// MacroPortKnob

MacroPortKnob::MacroPortKnob (gallium::SubgraphNode& nodeToControl, int index, MacroLinkController& controller)
    : node (nodeToControl), inputIndex (index), linkController (controller)
{
    setRange (0.0, 1.0, 0.001);
    textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }; // as it is on the macro itself
    valueFromTextFunction = [] (const juce::String& text) { return juce::jlimit (0.0, 1.0, text.retainCharacters ("0123456789.").getDoubleValue() / 100.0); };
    setValue ((double) port().constantValue.load(), juce::dontSendNotification);

    onValueChange = [this]
    {
        if (port().mode.load() == gallium::InputSourceMode::constant)
            port().constantValue = (float) getValue();
    };

    const auto c = getMacroColour();
    setColour (juce::Slider::rotarySliderFillColourId, c);
    setColour (juce::Slider::thumbColourId, c);

    startTimerHz (20);
}

MacroPortKnob::~MacroPortKnob()
{
    stopTimer();
}

macrolinks::Target MacroPortKnob::getMacroTarget (gallium::InputPort& port, juce::Component& owner, juce::Rectangle<int> area)
{
    // The parent macro sweeps this inner macro from 0 to 1, exactly as if you'd turned this knob.
    return { owner, area, port, { 0.0f, 1.0f }, {}, false, juce::NormalisableRange<double> (0.0, 1.0) };
}

bool MacroPortKnob::isBeingLinked() const { return linkController.getArmedMacro() != nullptr && macrolinks::canLink (port()); }
bool MacroPortKnob::showRange()           { return port().mode.load() != gallium::InputSourceMode::constant; }

juce::Colour MacroPortKnob::getMacroColour() const
{
    if (auto* m = node.getMacroForInput (inputIndex))
        return m->colour;
    return gallium::skin::get().categories.utility;
}

void MacroPortKnob::timerCallback()
{
    if (NodeComponent::isHiddenInOverview (*this))
        return; // not drawn: see NodeComponent::isHiddenInOverview()

    const auto c = getMacroColour();
    if (findColour (juce::Slider::rotarySliderFillColourId) != c)
    {
        setColour (juce::Slider::rotarySliderFillColourId, c);
        setColour (juce::Slider::thumbColourId, c);
    }

    const auto mode = port().mode.load();
    setEnabled (mode == gallium::InputSourceMode::constant || mode == gallium::InputSourceMode::macro);

    // The parent macro's ring (paint()): repainted only when it changes.
    // Repainting every tick, for every knob driven from outside, kept the
    // whole canvas redrawing twenty times a second.
    const auto* parent = mode == gallium::InputSourceMode::macro ? port().macroSource.load() : nullptr;
    const auto parentColour = parent != nullptr ? parent->colour : juce::Colour();
    if (mode != shownMode || parent != shownParent || parentColour != shownParentColour)
    {
        shownMode = mode;
        shownParent = parent;
        shownParentColour = parentColour;
        repaint();
    }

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
        setValue ((double) m->value.load(), juce::dontSendNotification); // repaints if it moved
}

void MacroPortKnob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        macrolinks::showMenu (getMacroTarget (port(), *this, getLocalBounds()), linkController);
        return;
    }

    if (auto* parentMacro = linkController.getArmedMacro(); parentMacro != nullptr && macrolinks::canLink (port()))
    {
        justLinked = true;
        macrolinks::link (port(), *parentMacro, getMacroTarget (port(), *this, {}).range);
        linkController.setArmedMacro (nullptr);
        if (auto* parent = getParentComponent())
            parent->repaint();
        return;
    }

    if (port().mode.load() == gallium::InputSourceMode::macro)
        return; // follows its parent macro -- nothing to drag

    juce::Slider::mouseDown (e);
}

void MacroPortKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() && port().mode.load() == gallium::InputSourceMode::constant)
        juce::Slider::mouseDoubleClick (e);
}

void MacroPortKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (justLinked || port().mode.load() != gallium::InputSourceMode::constant)
        return;

    juce::Slider::mouseDrag (e);
}

void MacroPortKnob::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (justLinked, false) || port().mode.load() != gallium::InputSourceMode::constant)
        return;

    juce::Slider::mouseUp (e);
}

void MacroPortKnob::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);

    // A ring in the *parent* macro's colour while one drives this knob, which it does from end to end.
    if (port().mode.load() == gallium::InputSourceMode::macro)
        if (auto* parentMacro = port().macroSource.load())
        {
            const auto knob = getLookAndFeel().getSliderLayout (*this).sliderBounds.toFloat();
            const auto turn = getRotaryParameters();
            const float radius = juce::jmin (knob.getWidth(), knob.getHeight()) * 0.5f - 1.25f;
            juce::Path arc;
            arc.addCentredArc (knob.getCentreX(), knob.getCentreY(), radius, radius, 0.0f, turn.startAngleRadians, turn.endAngleRadians, true);
            g.setColour (parentMacro->colour);
            g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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

    bypassButton.setTooltip ("Bypass: what comes in goes straight out, Left to Left and Right to Right");
    bypassButton.setClickingTogglesState (true);
    bypassButton.setToggleState (subgraph.bypassed.load(), juce::dontSendNotification);
    bypassButton.onClick = [this]
    {
        subgraph.bypassed = bypassButton.getToggleState();
        repaint();
        if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
            canvas->graphChangedByNode();
    };
    addAndMakeVisible (bypassButton);

    perNoteToggle.setTooltip ("Everything inside this subgraph plays once per note: each key gets its own copy.");
    perNoteToggle.setToggleState (subgraph.perNote.load(), juce::dontSendNotification);
    perNoteToggle.onClick = [this]
    {
        subgraph.perNote = perNoteToggle.getToggleState();
        if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
            canvas->graphChangedByNode(); // last: it makes this component again
    };
    voicesBox.setTooltip ("How many notes can sound at once. After that, each new one takes the place of the oldest. Click to type, or drag up and down");
    addAndMakeVisible (perNoteToggle);
    addChildComponent (voicesBox); // while it's ticked

    for (int i = subgraph.getNumSignalInputs(); i < (int) subgraph.inputs.size(); ++i)
    {
        auto knob = std::make_unique<MacroPortKnob> (subgraph, i, linkController);
        if (context.project != nullptr)
            knob->setDoubleClickReturnValue (true, context.project->getMacroDefault (subgraph, i));
        addKnob (*knob, nullptr, i);
        macroKnobs.push_back (std::move (knob));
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
    if (subgraph.bypassed.load())
        return "Bypassed";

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
    // Bypass can be switched from the board too.
    if (bypassButton.getToggleState() != subgraph.bypassed.load())
        bypassButton.setToggleState (subgraph.bypassed.load(), juce::dontSendNotification);

    const auto title = getTitleText();
    const auto status = getStatusText();

    if (title != lastTitle || status != lastStatus)
    {
        lastTitle = title;
        lastStatus = status;
        repaint();
    }
}

void SubgraphNodeComponent::setVoices (int count)
{
    if (count == subgraph.voices.load())
        return;
    subgraph.voices = count;
    if (auto* canvas = dynamic_cast<NodeGraphCanvas*> (getParentComponent()))
        canvas->settingChangedByNode();
}

int SubgraphNodeComponent::getExtraContentHeight() const
{
    return 22 + 4 // Open and Bypass
         + 20     // once per note
         + 16 + 4; // what it is
}

void SubgraphNodeComponent::layoutExtraContent (juce::Rectangle<int> area)
{
    auto row = area.removeFromTop (22).reduced (8, 0);
    bypassButton.setBounds (row.removeFromRight (64));
    row.removeFromRight (4);
    openButton.setBounds (row);
    area.removeFromTop (4);

    row = area.removeFromTop (20).withTrimmedLeft (5);
    perNoteToggle.setBounds (row.removeFromLeft (112));
    voicesBox.setBounds (row.removeFromLeft (CountBox::width).withSizeKeepingCentre (CountBox::width, CountBox::height));
    voicesBox.setVisible (subgraph.perNote.load());

    statusArea = area.removeFromTop (16).withTrimmedLeft (10).withTrimmedRight (10);
}

juce::Colour SubgraphNodeComponent::getInputMark (int index) const
{
    const int macro = index - subgraph.getNumSignalInputs();
    return juce::isPositiveAndBelow (macro, (int) macroKnobs.size()) ? macroKnobs[(size_t) macro]->getMacroColour() : juce::Colour();
}

macrolinks::Target SubgraphNodeComponent::getMacroTarget (int inputIndex)
{
    const auto target = NodeComponent::getMacroTarget (inputIndex);
    return inputIndex < subgraph.getNumSignalInputs() ? target : MacroPortKnob::getMacroTarget (target.port, *this, target.area);
}

juce::Component* SubgraphNodeComponent::getKnob (int inputIndex) const
{
    const int knob = inputIndex - subgraph.getNumSignalInputs();
    return juce::isPositiveAndBelow (knob, (int) macroKnobs.size()) ? macroKnobs[(size_t) knob].get() : nullptr;
}

void SubgraphNodeComponent::paint (juce::Graphics& g)
{
    NodeComponent::paint (g);
    if (isOverview())
        return;

    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    g.setColour (gallium::skin::get().colours.textDim);
    g.drawText (lastStatus, statusArea, juce::Justification::centredLeft);
}

} // namespace gallium::editor
