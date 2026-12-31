#include "PortNumberBox.h"
#include "Skin.h"

#include <cmath>
#include <utility>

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

NumberBox::NumberBox()
{
    setMinimumHorizontalScale (0.7f);
    setBorderSize ({ 0, 4, 0, 2 });
    setJustificationType (juce::Justification::centredLeft);
    setKeyboardType (juce::TextInputTarget::decimalKeyboard);
    setEditable (true, true, false);
}

juce::String NumberBox::shortText (double value)              { return withDigits (value, 4); }
juce::String NumberBox::textToEdit (double number) const      { return withDigits (number, 7); }
double NumberBox::numberFrom (const juce::String& text) const { return text.replaceCharacter (',', '.').getDoubleValue(); }

double NumberBox::dragStepFor (double number) const
{
    // About a hundredth of the number, in a round step.
    const double size = std::abs (number);
    return size < 1.0 ? 0.01 : std::pow (10.0, std::floor (std::log10 (size))) * 0.01;
}

void NumberBox::editorShown (juce::TextEditor* editor)
{
    textWhenOpened = textToEdit (getNumber());
    if (editor != nullptr)
    {
        editor->setText (textWhenOpened, juce::dontSendNotification);
        editor->selectAll();
    }
}

void NumberBox::textWasEdited()
{
    const auto typed = getText().trim();
    if (typed != textWhenOpened && typed.containsAnyOf ("0123456789"))
        setNumber (numberFrom (typed));
    showNumber();
}

void NumberBox::mouseDown (const juce::MouseEvent& e)
{
    dragValue = getNumber();
    dragStep = dragStepFor (dragValue);
    lastDragY = e.getPosition().y;
    pressed = ! e.mods.isPopupMenu();
    dragged = false;
    juce::Label::mouseDown (e);
}

void NumberBox::mouseDrag (const juce::MouseEvent& e)
{
    if (! pressed || isBeingEdited())
        return;

    if (! dragged)
    {
        // Until it has moved a little it's still a click, however slow.
        // (JUCE's mouseWasDraggedSinceMouseDown() counts a slow one as a drag.)
        if (e.source.getScreenPosition().getDistanceFrom (e.source.getLastMouseDownPosition()) < 4.0f)
            return;
        dragged = true;
        lastDragY = e.getPosition().y;
    }

    const double grid = dragStep * (e.mods.isShiftDown() ? 0.1 : 1.0);
    dragValue += (lastDragY - e.getPosition().y) * grid;
    lastDragY = e.getPosition().y;

    setNumber (std::round (dragValue / grid) * grid);
}

void NumberBox::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (pressed, false) && ! dragged && contains (e.getPosition()))
        clicked();
}

void NumberBox::clicked()
{
    if (isEditable() && isEnabled())
        showEditor();
}

// ------------------------------------------------------------------------

PortNumberBox::PortNumberBox (gallium::InputPort& portToShow, MacroLinkController& controller)
    : port (portToShow), linkController (controller)
{
    setFont (juce::Font (juce::FontOptions (13.0f)));
    setBorderSize ({ 0, 3, 0, 3 });
    setJustificationType (juce::Justification::centred);
    showNumber();
    startTimerHz (10);
}

macrolinks::Target PortNumberBox::getMacroTarget()
{
    return { *this, getLocalBounds(), port, macrolinks::rangeAround (port) };
}

double PortNumberBox::getNumber() const
{
    if (port.mode.load() == gallium::InputSourceMode::macro)
        if (const auto* macro = port.macroSource.load())
        {
            const float lo = port.macroRangeMin.load(), hi = port.macroRangeMax.load();
            return lo + macro->value.load() * (hi - lo);
        }
    return port.constantValue.load();
}

void PortNumberBox::setNumber (double newValue)
{
    if (port.mode.load() == gallium::InputSourceMode::macro)
    {
        // Moves the whole range, so the macro, where it is now, lands on the number.
        const float by = (float) (newValue - getNumber());
        port.macroRangeMin = port.macroRangeMin.load() + by;
        port.macroRangeMax = port.macroRangeMax.load() + by;
    }
    else
    {
        port.constantValue = (float) newValue;
    }
    showNumber();
}

void PortNumberBox::showNumber()
{
    const auto mode = port.mode.load();
    const auto* macro = mode == gallium::InputSourceMode::macro ? port.macroSource.load() : nullptr;
    const bool isNumber = mode == gallium::InputSourceMode::constant;

    setVisible (isNumber || macro != nullptr);
    if (! isNumber && isBeingEdited())
        hideEditor (true);
    if (isBeingEdited())
        return;

    if (isEditable() != isNumber)
        setEditable (isNumber, isNumber, false);
    setText (textFor (getNumber()), juce::dontSendNotification);

    // Every time, not once: the skin can change while the node is open.
    const auto& c = gallium::skin::get().colours;
    const auto* armed = linkController.getArmedMacro();
    setColour (juce::Label::backgroundColourId, c.field);
    setColour (juce::Label::outlineColourId, armed != nullptr && macrolinks::canLink (port) ? armed->colour : c.fieldBorder);
    setColour (juce::Label::textColourId, macro != nullptr ? macro->colour : c.text);
}

juce::String PortNumberBox::getTooltip()
{
    if (const auto* armed = linkController.getArmedMacro(); armed != nullptr && macrolinks::canLink (port))
        return "Click to link " + port.name + " to " + armed->name;
    if (port.mode.load() == gallium::InputSourceMode::macro)
        if (const auto* macro = port.macroSource.load())
            return "Turned by " + macro->name + ", from " + shortText (port.macroRangeMin.load()) + " to " + shortText (port.macroRangeMax.load())
                 + ". Click to set that range, or drag up and down to move it.";
    return "The number " + port.name + " uses while nothing is wired into it. Click to type, or drag up and down. Right-click to link a macro.";
}

void PortNumberBox::timerCallback()
{
    if (! isMouseButtonDown())
        showNumber();
}

void PortNumberBox::mouseDown (const juce::MouseEvent& e)
{
    justLinked = false;
    if (e.mods.isPopupMenu())
    {
        macrolinks::showMenu (getMacroTarget(), linkController);
        return;
    }

    if (auto* macro = linkController.getArmedMacro(); macro != nullptr && macrolinks::canLink (port))
    {
        justLinked = true;
        macrolinks::link (port, *macro, macrolinks::rangeAround (port));
        linkController.setArmedMacro (nullptr);
        showNumber();
        return;
    }

    NumberBox::mouseDown (e);
}

void PortNumberBox::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (justLinked, false))
        macrolinks::showRangeBox (getMacroTarget());
    else
        NumberBox::mouseUp (e);
}

void PortNumberBox::clicked()
{
    if (port.mode.load() == gallium::InputSourceMode::macro)
        macrolinks::showRangeBox (getMacroTarget());
    else
        NumberBox::clicked();
}

} // namespace gallium::editor
