#include "MacroToolbar.h"
#include "MenuPlacement.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    // Shared between a freshly-added macro's default colour and the
    // colour-picker menu -- named rather than shown as literal swatches
    // (see MacroToolbar::showColourPicker()'s own comment for why: no
    // custom-icon PopupMenu API this code would rather stake correctness
    // on sight-unseen).
    struct NamedColour { const char* name; juce::uint32 argb; };

    constexpr NamedColour macroPalette[] = {
        { "Blue",   0xff4fa3e0 },
        { "Orange", 0xffe0a030 },
        { "Teal",   0xff4fd0a0 },
        { "Pink",   0xffe0507a },
        { "Purple", 0xffb060e0 },
        { "Yellow", 0xffe0d040 },
        { "Sky",    0xff70c0ff },
        { "Coral",  0xffff8050 },
    };
    constexpr int macroPaletteSize = (int) (sizeof (macroPalette) / sizeof (macroPalette[0]));
}

// ------------------------------------------------------------------------

MacroWidget::MacroWidget (gallium::Macro& macroToShow, MacroToolbar& ownerToolbar)
    : macro (macroToShow), owner (ownerToolbar)
{
    nameLabel.setJustificationType (juce::Justification::centred);
    nameLabel.setFont (juce::Font (12.0f, juce::Font::bold));
    nameLabel.setEditable (false, true, false); // double-click to rename; a single click doesn't start editing
    nameLabel.onTextChange = [this] { macro.name = nameLabel.getText(); };
    addAndMakeVisible (nameLabel);

    deleteButton.getProperties().set ("skinRole", "delete");
    deleteButton.setTooltip ("Delete this macro");
    deleteButton.onClick = [this] { owner.requestDelete (macro); };
    addAndMakeVisible (deleteButton);

    valueSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    valueSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    valueSlider.getProperties().set ("knobPadding", 4); // the default 10 leaves the knob tiny
    valueSlider.setRange (0.0, 1.0, 0.001);
    valueSlider.setValue ((double) macro.value.load(), juce::dontSendNotification);
    // Routed through owner rather than writing macro.value directly --
    // see MacroToolbar::setMacroValue()'s own comment for why (a host
    // parameter, where this macro has one, needs to see the change too).
    valueSlider.onValueChange = [this]
    {
        owner.setMacroValue (macro, (float) valueSlider.getValue());
        updateValueText();
    };
    addAndMakeVisible (valueSlider);

    linkButton.setClickingTogglesState (true);
    linkButton.setTooltip ("Click, then click what this macro should turn: any input, slider or number on a node");
    linkButton.onClick = [this] { owner.requestLink (macro, linkButton.getToggleState()); };
    addAndMakeVisible (linkButton);

    colourButton.setTooltip ("Change this macro's colour");
    colourButton.getProperties().set ("skinRole", "swatch");
    colourButton.onClick = [this] { owner.showColourPicker (macro, *this); };
    addAndMakeVisible (colourButton);

    refreshFromMacro();

    // 20Hz, matching Editor/MacroLinkableSlider's own live-tracking rate
    // -- see this class's own header comment for why this exists at all.
    startTimerHz (20);
}

MacroWidget::~MacroWidget()
{
    stopTimer();
}

void MacroWidget::setLinkActive (bool active)
{
    linkButton.setToggleState (active, juce::dontSendNotification);
}

void MacroWidget::refreshFromMacro()
{
    nameLabel.setText (macro.name, juce::dontSendNotification);
    valueSlider.setColour (juce::Slider::rotarySliderFillColourId, macro.colour);
    valueSlider.setColour (juce::Slider::thumbColourId, macro.colour);
    colourButton.setColour (juce::TextButton::buttonColourId, macro.colour);
    repaint();
}

void MacroWidget::paint (juce::Graphics& g)
{
    // A card behind the controls, with a strip of the macro's colour along its top.
    const auto& skin = gallium::skin::get();
    const auto card = getLocalBounds().toFloat().reduced (0.5f);
    const float corner = skin.shape.controlCorner;

    g.setColour (skin.colours.card);
    g.fillRoundedRectangle (card, corner);
    g.setColour (skin.colours.panelBorder);
    g.drawRoundedRectangle (card, corner, 1.0f);

    g.setColour (macro.colour.withMultipliedAlpha (0.85f));
    g.fillRoundedRectangle (card.getX() + corner + 2.0f, card.getY() + 1.0f, card.getWidth() - (corner + 2.0f) * 2.0f, 2.0f, 1.0f);
}

void MacroWidget::resized()
{
    auto area = getLocalBounds().reduced (4);

    auto topRow = area.removeFromTop (16);
    deleteButton.setBounds (topRow.removeFromRight (16));
    nameLabel.setBounds (topRow);
    area.removeFromTop (2);

    auto bottomRow = area.removeFromBottom (20);
    area.removeFromBottom (2);

    // The knob on the left, its value beside it.
    valueSlider.setBounds (area.removeFromLeft (juce::jmin (area.getWidth() / 2 + 6, area.getHeight() + 6)));
    valueArea = area;

    colourButton.setBounds (bottomRow.removeFromRight (22));
    bottomRow.removeFromRight (4);
    linkButton.setBounds (bottomRow);
}

void MacroWidget::timerCallback()
{
    // Don't fight the user's own drag -- same guard
    // Editor/MacroLinkableSlider's own timerCallback() already uses for
    // exactly this reason. Outside of a drag, macro.value is always the
    // right thing to show regardless of *why* it changed -- host
    // automation playback (via MacroParameterPool::syncFromHost(), once
    // per audio block), the host's own generic UI for this parameter, or
    // simply nothing changing at all, in which case this is a harmless
    // no-op restating the same value juce::Slider already has.
    if (! valueSlider.isMouseButtonDown())
        valueSlider.setValue ((double) macro.value.load(), juce::dontSendNotification);

    updateValueText();
}

void MacroWidget::updateValueText()
{
    // The percentage is drawn beside the knob by this widget, not by the
    // knob, so the knob moving doesn't redraw it: repaint it whenever the
    // number it shows changes.
    const int percent = juce::roundToInt (valueSlider.getValue() * 100.0);
    if (percent != shownPercent)
    {
        shownPercent = percent;
        repaint (valueArea);
    }
}

void MacroWidget::paintOverChildren (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    g.setColour (skin.colours.textSecondary);
    g.setFont (juce::Font (juce::FontOptions (12.5f)));
    shownPercent = juce::roundToInt (valueSlider.getValue() * 100.0);
    g.drawText (juce::String (shownPercent) + "%",
                valueArea, juce::Justification::centred, false);
}

// ------------------------------------------------------------------------

MacroToolbar::MacroToolbar (gallium::NodeGraph& graphToDisplay, MacroLinkController& controller, gallium::MacroParameterPool* macroParameterPoolToUse)
    : graph (graphToDisplay), linkController (controller), macroParameterPool (macroParameterPoolToUse)
{
    // Tooltip/enabled state set below by rebuildWidgets() (the last line
    // of this constructor), which already has to compute both from
    // scratch every time it runs -- no reason to duplicate that logic
    // here just for the very first call.
    addButton.onClick = [this] { addMacro(); };
    strip.addAndMakeVisible (addButton);

    strip.setInterceptsMouseClicks (false, true);
    viewport.setViewedComponent (&strip, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (6);
    viewport.setSingleStepSizes (60, 60);
    viewport.setWantsKeyboardFocus (false);
    addAndMakeVisible (viewport);

    // Keeps every widget's own Link button in sync with the controller's
    // actual armed state, however it changes -- clicking a Link button
    // here, or a MacroLinkableSlider somewhere on the canvas claiming the
    // armed macro via a drag gesture and disarming it in the process.
    linkController.onArmedMacroChanged = [this] (gallium::Macro* activeMacro)
    {
        for (auto& w : widgets)
            w->setLinkActive (&w->macro == activeMacro);
    };

    rebuildWidgets();
}

MacroToolbar::~MacroToolbar()
{
    // linkController is owned by a sibling component (NodeGraphCanvas,
    // inside GraphEditorPanel's nodeEditor), constructed -- and therefore
    // destroyed -- in a different order than this toolbar. Clearing this
    // here guarantees the callback above can never fire against a
    // partially- or fully-destroyed MacroToolbar during teardown, even
    // though in practice nothing calls setArmedMacro() during that brief,
    // synchronous window anyway.
    linkController.onArmedMacroChanged = nullptr;
}

void MacroToolbar::refreshFromGraph()
{
    rebuildWidgets();
}

void MacroToolbar::requestLink (gallium::Macro& macro, bool active)
{
    linkController.setArmedMacro (active ? &macro : nullptr);
}

void MacroToolbar::requestDelete (gallium::Macro& macro)
{
    if (onRequestDeleteConfirmation)
        onRequestDeleteConfirmation (macro.id, macro.name);
}

void MacroToolbar::deleteMacroConfirmed (const juce::String& macroId)
{
    // Before removeMacro() below destroys the Macro object: clears its
    // slot in the pool first, so the audio thread's own syncFromHost()
    // (running independently, on its own thread) can never dereference
    // it after it's gone -- see MacroParameterPool::clearSlot()'s own
    // comment.
    if (auto* m = graph.findMacro (macroId))
    {
        if (macroParameterPool != nullptr)
            macroParameterPool->clearSlot (m->hostSlot);
        if (linkController.getArmedMacro() == m) // or the next input to be clicked would link to it
            linkController.setArmedMacro (nullptr);
    }

    graph.removeMacro (macroId); // reverts every port it was attached to back to a plain constant first -- see NodeGraph::removeMacro()
    rebuildWidgets();

    if (onMacrosChanged)
        onMacrosChanged();
}

void MacroToolbar::setMacroValue (gallium::Macro& macro, float newValue)
{
    if (macroParameterPool == nullptr)
    {
        // A subgraph's macro: its value really lives on the Subgraph
        // node's matching input in the parent graph.
        if (onSetValue)
            onSetValue (macro, newValue);
        else
            macro.value = newValue;
        return;
    }

    macro.byHand = macroParameterPool->stepped (macro.hostSlot, newValue);
    if (macro.hostSlot >= 0)
        macroParameterPool->setValueFromUI (macro.hostSlot, newValue); // next block's syncFromHost() reflects this into macro.value
    else
        macro.value = newValue; // no host slot (pool was already full when this macro was created) -- still works as a plain, non-automatable macro
}

void MacroToolbar::showColourPicker (gallium::Macro& macro, MacroWidget& widget)
{
    juce::PopupMenu menu;
    for (int i = 0; i < macroPaletteSize; ++i)
        menu.addItem (juce::PopupMenu::Item (macroPalette[(size_t) i].name).setID (i + 1).setImage (menuDot (juce::Colour (macroPalette[(size_t) i].argb))));

    // Guarded by id/SafePointer rather than capturing `macro`/`widget` by
    // reference directly: this callback fires asynchronously, well after
    // this function returns, and neither the macro nor its widget is
    // guaranteed to still exist by then (the macro could be deleted, or
    // this whole toolbar rebuilt, while the menu is still open).
    menu.showMenuAsync (gallium::editor::menuAtMouse (*this),
        [safeThis = juce::Component::SafePointer<MacroToolbar> (this), macroId = macro.id,
         safeWidget = juce::Component::SafePointer<MacroWidget> (&widget)] (int result)
        {
            if (safeThis == nullptr || result < 1 || result > macroPaletteSize)
                return;

            auto* m = safeThis->graph.findMacro (macroId);
            if (m == nullptr)
                return;

            m->colour = juce::Colour (macroPalette[(size_t) (result - 1)].argb);

            if (safeWidget != nullptr)
                safeWidget->refreshFromMacro();

            if (safeThis->onMacrosChanged)
                safeThis->onMacrosChanged();
        });
}

gallium::Macro* MacroToolbar::addMacro()
{
    // Shouldn't normally fire -- rebuildWidgets() disables addButton once
    // the pool is full -- but checked here too rather than trusting the
    // button's own enabled state as the only guard, the same defensive
    // habit as checking a precondition inside the function it protects,
    // not just at its one current call site.
    if (isFull())
        return nullptr;

    auto macro = std::make_shared<gallium::Macro>();
    macro->id = graph.generateUniqueMacroId();
    macro->name = "Macro " + macro->id.fromLastOccurrenceOf ("-", false, false);
    macro->colour = juce::Colour (macroPalette[widgets.size() % (size_t) macroPaletteSize].argb);
    graph.addMacro (macro);

    // Assigns this new macro (hostSlot still -1) the lowest free slot,
    // and republishes the pool's slot map to match. (A subgraph's macros
    // never get one -- see the constructor.)
    if (macroParameterPool != nullptr)
        macroParameterPool->reconcileSlots (graph);

    rebuildWidgets();
    viewport.setViewPosition (strip.getWidth(), 0); // to the end, where it is

    if (onMacrosChanged)
        onMacrosChanged();
    return macro.get();
}

void MacroToolbar::rebuildWidgets()
{
    widgets.clear();

    for (auto& m : graph.getMacros())
    {
        auto widget = std::make_unique<MacroWidget> (*m, *this);
        strip.addAndMakeVisible (*widget);
        widgets.push_back (std::move (widget));
    }

    const bool full = isFull();
    addButton.setEnabled (! full);
    // With no macros, a slim toolbar-style "Add macro"; beside macros, a "+" tile.
    addButton.setButtonText (widgets.empty() ? "Add macro" : "+");
    addButton.getProperties().set ("skinRole", widgets.empty() ? juce::var ("toolbar") : juce::var());
    addButton.getProperties().set ("icon", widgets.empty() ? juce::var ("new") : juce::var());
    addButton.setTooltip (full
        ? "There's room for " + juce::String (macroParameterPool != nullptr ? gallium::Macro::maxMacroSlots : gallium::Macro::maxInSubgraph) + " macros. Delete one to make room for another"
        : juce::String ("Add a macro: one knob that turns many parameters, and that your DAW can automate"));

    resized();
    repaint();

    if (getPreferredHeight() != laidOutHeight)
    {
        laidOutHeight = getPreferredHeight();
        if (onPreferredHeightChanged)
            onPreferredHeightChanged();
    }
}

bool MacroToolbar::isFull() const
{
    return macroParameterPool != nullptr ? macroParameterPool->isFull (graph)
                                         : (int) graph.getMacros().size() >= gallium::Macro::maxInSubgraph;
}

void MacroToolbar::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    g.fillAll (skin.colours.panel);
    g.setColour (skin.colours.panelBorder);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

    if (widgets.empty())
    {
        g.setColour (skin.colours.textDim);
        g.setFont (juce::Font (juce::FontOptions (12.5f)));
        g.drawText ("Macros turn many parameters with one knob, and your DAW can automate them.",
                    getLocalBounds().withTrimmedLeft (addButton.getRight() + 12).withTrimmedRight (8),
                    juce::Justification::centredLeft, true);
    }
}

void MacroToolbar::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // A Viewport only hears the wheel over what's in it, so not over the
    // space around the macros: that comes here.
    if (! viewport.useMouseWheelMoveIfNeeded (e, wheel))
        juce::Component::mouseWheelMove (e, wheel);
}

void MacroToolbar::resized()
{
    viewport.setBounds (getLocalBounds().withTrimmedBottom (1)); // above the line

    // One pixel up from the middle, so the scroll bar has room underneath.
    int x = 6;
    for (auto& w : widgets)
    {
        w->setBounds (x, 5, widgetWidth, fullHeight - 12);
        x += widgetWidth + 6;
    }

    if (widgets.empty())
        addButton.setBounds (x - 2, 6, 110, getHeight() - 12);
    else
        addButton.setBounds (x, 17, 36, fullHeight - 36);

    const int width = addButton.getRight() + 6;
    const bool scrolls = width > viewport.getWidth();
    strip.setSize (juce::jmax (viewport.getWidth(), width), viewport.getHeight() - (scrolls ? viewport.getScrollBarThickness() : 0));

    // While there's more to scroll to, the wheel only does that: the knobs
    // slide past under the pointer, and would be turned on the way.
    for (auto& w : widgets)
        w->setWheelTurnsKnob (! scrolls);
}

} // namespace gallium::editor
