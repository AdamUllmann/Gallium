#include "PortNumberBox.h"
#include "MenuPlacement.h"
#include "Skin.h"

#include <cmath>

namespace gallium::editor
{

namespace
{
    juce::String withDigits (double value, int significant)
    {
        if (value == 0.0)
            return "0";

        const int beforePoint = (int) std::floor (std::log10 (std::abs (value))) + 1;
        const int decimals = juce::jlimit (1, 9, significant - beforePoint);
        auto text = juce::String (value, decimals);
        if (text.containsChar ('.'))
            text = text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return text == "-0" ? juce::String ("0") : text;
    }
}

juce::String PortNumberBox::shortText (double value) { return withDigits (value, 4); }

PortNumberBox::PortNumberBox (gallium::InputPort& portToShow) : port (portToShow)
{
    setFont (juce::Font (juce::FontOptions (13.0f)));
    setMinimumHorizontalScale (0.7f);
    setBorderSize ({ 0, 4, 0, 2 });
    setJustificationType (juce::Justification::centredLeft);
    setKeyboardType (juce::TextInputTarget::decimalKeyboard);
    refresh();
    startTimerHz (10);
}

void PortNumberBox::refresh()
{
    const auto mode = port.mode.load();
    const auto* macro = mode == gallium::InputSourceMode::macro ? port.macroSource.load() : nullptr;
    const bool isNumber = mode == gallium::InputSourceMode::constant;

    setVisible (isNumber || macro != nullptr);
    if (! isNumber && isBeingEdited())
        hideEditor (true);
    if (isBeingEdited())
        return;

    setEditable (isNumber, isNumber, false);

    // Every time, not once: the skin can change while the node is open.
    const auto& c = gallium::skin::get().colours;
    setColour (juce::Label::backgroundColourId, c.field);
    setColour (juce::Label::outlineColourId, c.fieldBorder);
    if (macro != nullptr)
    {
        const float lo = port.macroRangeMin.load(), hi = port.macroRangeMax.load();
        setText (shortText (lo + macro->value.load() * (hi - lo)), juce::dontSendNotification);
        setColour (juce::Label::textColourId, macro->colour);
        setTooltip ("Turned by the macro " + macro->name + ", from " + shortText (lo) + " to " + shortText (hi)
                    + ". Right-click to unassign it.");
    }
    else
    {
        setText (shortText (port.constantValue.load()), juce::dontSendNotification);
        setColour (juce::Label::textColourId, c.text);
        setTooltip ("The number " + port.name + " uses while nothing is wired into it. Click to type, or drag up and down.");
    }
}

void PortNumberBox::timerCallback()
{
    if (! isMouseButtonDown())
        refresh();
}

void PortNumberBox::editorShown (juce::TextEditor* editor)
{
    // Every digit it has, not the shortened number the box shows.
    textWhenOpened = withDigits (port.constantValue.load(), 7);
    if (editor != nullptr)
    {
        editor->setText (textWhenOpened, juce::dontSendNotification);
        editor->selectAll();
    }
}

void PortNumberBox::textWasEdited()
{
    const auto typed = getText().trim();
    if (typed != textWhenOpened && typed.containsAnyOf ("0123456789"))
        port.constantValue = (float) typed.replaceCharacter (',', '.').getDoubleValue();
    refresh();
}

void PortNumberBox::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (port.mode.load() != gallium::InputSourceMode::macro)
            return;

        juce::PopupMenu menu;
        menu.addItem (1, "Unassign from macro");
        menu.showMenuAsync (menuAtMouse (*this), [safeThis = juce::Component::SafePointer<PortNumberBox> (this)] (int result)
        {
            if (safeThis == nullptr || result != 1)
                return;
            safeThis->port.macroSource = nullptr;
            safeThis->port.mode = gallium::InputSourceMode::constant;
            safeThis->refresh();
        });
        return;
    }

    // One pixel is about a hundredth of the number, in a round step.
    dragValue = port.constantValue.load();
    const double size = std::abs (dragValue);
    dragStep = size < 1.0 ? 0.01 : std::pow (10.0, std::floor (std::log10 (size))) * 0.01;
    lastDragY = e.getPosition().y;
    juce::Label::mouseDown (e);
}

void PortNumberBox::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || port.mode.load() != gallium::InputSourceMode::constant
        || isBeingEdited() || ! e.mouseWasDraggedSinceMouseDown())
        return;

    dragValue += (lastDragY - e.getPosition().y) * dragStep * (e.mods.isShiftDown() ? 0.1 : 1.0);
    lastDragY = e.getPosition().y;

    const double grid = dragStep * (e.mods.isShiftDown() ? 0.1 : 1.0);
    port.constantValue = (float) (std::round (dragValue / grid) * grid);
    refresh();
}

void PortNumberBox::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        juce::Label::mouseUp (e); // a click that didn't drag opens the editor
}

} // namespace gallium::editor
