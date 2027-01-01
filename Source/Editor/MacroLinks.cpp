#include "NodeComponent.h"
#include "MacroLinks.h"
#include "MenuPlacement.h"
#include "PortNumberBox.h"
#include "Skin.h"

namespace gallium::editor::macrolinks
{

bool canLink (const gallium::InputPort& port)
{
    const auto mode = port.mode.load();
    return ! port.acceptsMidi && ! port.recorded && (mode == gallium::InputSourceMode::constant || mode == gallium::InputSourceMode::macro);
}

juce::Range<float> rangeAround (const gallium::InputPort& port)
{
    const float value = port.constantValue.load();
    const float spread = juce::exactlyEqual (value, 0.0f) ? 1.0f : std::abs (value);
    return { value - spread, value + spread };
}

void link (gallium::InputPort& port, gallium::Macro& macro, juce::Range<float> range)
{
    if (port.mode.load() != gallium::InputSourceMode::macro)
    {
        port.macroRangeMin = range.getStart();
        port.macroRangeMax = range.getEnd();
    }
    port.macroSource = &macro;
    port.mode = gallium::InputSourceMode::macro; // last: the audio thread reads the rest once it sees this
}

// ------------------------------------------------------------------------

namespace
{

/** One end of a macro's range. Once `owner` is gone, so are the value and the format: see Target. */
class RangeEndBox : public NumberBox
{
public:
    RangeEndBox (const Target& target, std::atomic<float>& valueToEdit)
        : owner (&target.owner), value (valueToEdit), format (target.format)
    {
        setFont (juce::Font (juce::FontOptions (14.0f)));
        setTooltip ("Click to type, or drag up and down");
        showNumber();
    }

private:
    void showNumber() override
    {
        const auto& c = gallium::skin::get().colours;
        setColour (juce::Label::backgroundColourId, c.field);
        setColour (juce::Label::outlineColourId, c.fieldBorder);
        setColour (juce::Label::textColourId, c.text);
        if (! isBeingEdited())
            setText (textFor (getNumber()), juce::dontSendNotification);
    }

    double getNumber() const override { return owner != nullptr ? value.load() : 0.0f; }

    void setNumber (double newValue) override
    {
        if (owner == nullptr)
            return;
        value = (float) (format.limit ? format.limit (newValue) : newValue);
        showNumber();
        owner->repaint(); // a slider draws the range
    }

    juce::String textFor (double number) const override         { return owner != nullptr && format.toText ? format.toText (number) : NumberBox::textFor (number); }
    juce::String textToEdit (double number) const override      { return owner != nullptr && format.toText ? format.toText (number) : NumberBox::textToEdit (number); }
    double numberFrom (const juce::String& text) const override { return owner != nullptr && format.fromText ? format.fromText (text) : NumberBox::numberFrom (text); }

    juce::Component::SafePointer<juce::Component> owner;
    std::atomic<float>& value;
    const NumberFormat format;
};

/** What the box says: who turns what, and the value at each end of the macro. */
class RangeBox : public juce::Component,
                 private juce::Timer
{
public:
    explicit RangeBox (const Target& target)
        : owner (&target.owner), port (target.port), low (target, target.port.macroRangeMin), high (target, target.port.macroRangeMax)
    {
        for (auto* box : { &low, &high })
            addAndMakeVisible (box);
        setSize (196, 78);
        startTimerHz (10);
        juce::Desktop::getInstance().addGlobalMouseListener (this);
    }

    ~RangeBox() override { juce::Desktop::getInstance().removeGlobalMouseListener (this); }

    /** Every press in the plugin comes here: one outside the box closes it.
        A CallOutBox would by itself, but not in its first fifth of a second
        if the press is on what it points at, and not with the same click
        that ends typing. (It's left to handle touches, which can be late.) */
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            if (e.source.isMouse() && ! box->reallyContains (box->getLocalPoint (nullptr, e.getScreenPosition()), true))
                box->dismiss();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& c = gallium::skin::get().colours;
        const auto* macro = owner != nullptr ? port.macroSource.load() : nullptr;
        if (macro == nullptr)
            return;

        auto area = getLocalBounds().reduced (margin);
        g.setFont (juce::Font (juce::FontOptions (13.5f, juce::Font::bold)));
        g.setColour (macro->colour);
        g.fillEllipse (area.removeFromLeft (10).withHeight (titleHeight).toFloat().withSizeKeepingCentre (9.0f, 9.0f));
        g.setColour (c.text);
        g.drawText (macro->name + " turns " + port.name, area.removeFromTop (titleHeight).withTrimmedLeft (6),
                    juce::Justification::centredLeft, true);

        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.setColour (c.textSecondary);
        for (auto* box : { &low, &high })
            g.drawText (box == &low ? "At 0%" : "At 100%", box->getBounds().translated (0, -captionHeight).withHeight (captionHeight),
                        juce::Justification::centredLeft, false);
    }

    void resized() override
    {
        auto row = getLocalBounds().reduced (margin).removeFromBottom (22);
        low.setBounds (row.removeFromLeft ((row.getWidth() - 8) / 2));
        high.setBounds (row.withTrimmedLeft (8));
    }

private:
    void timerCallback() override
    {
        // The node went, or the input isn't a macro's any more (an undo,
        // say): there's nothing left to edit.
        if (owner == nullptr || port.mode.load() != gallium::InputSourceMode::macro)
        {
            stopTimer();
            low.setEnabled (false);
            high.setEnabled (false);
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
        }
    }

    static constexpr int margin = 8, titleHeight = 18, captionHeight = 16;

    juce::Component::SafePointer<juce::Component> owner; // see RangeEndBox
    gallium::InputPort& port;
    RangeEndBox low, high;
};

} // namespace

void showRangeBox (const Target& target)
{
    if (target.port.mode.load() != gallium::InputSourceMode::macro)
        return;

    // At the interface size, never at the canvas's zoom, like the menus.
    auto* parent = interfaceScaleRoot (target.owner);
    if (parent == nullptr)
        parent = target.owner.getTopLevelComponent();

    juce::CallOutBox::launchAsynchronously (std::make_unique<RangeBox> (target), parent->getLocalArea (&target.owner, target.area), parent);
}

void showMenu (const Target& target, MacroLinkController& controller)
{
    const bool isWired = target.port.mode.load() == gallium::InputSourceMode::connection && ! target.port.acceptsMidi;
    if (! canLink (target.port) && ! isWired)
        return;
    controller.takeKeys();

    enum { setRange = 1, unassign, addLfo, addEnvelope, disconnect, newMacro, socket, firstMacro, firstMover = 1000 };
    auto* onNode = dynamic_cast<NodeComponent*> (&target.owner);
    if (onNode == nullptr)
        onNode = target.owner.findParentComponentOfClass<NodeComponent>();
    int input = -1;
    if (onNode != nullptr)
        for (int i = 0; i < (int) onNode->getNode().inputs.size(); ++i)
            if (onNode->getNode().inputs[(size_t) i].get() == &target.port)
                input = i;
    const bool showsSocket = onNode != nullptr && input >= 0 && onNode->isInputShown (input);
    const auto macros = controller.getMacros ? controller.getMacros() : std::vector<gallium::Macro*>();
    const auto* current = target.port.mode.load() == gallium::InputSourceMode::macro ? target.port.macroSource.load() : nullptr;

    juce::PopupMenu choices;
    juce::StringArray macroIds;
    for (const auto* m : macros)
    {
        juce::PopupMenu::Item item (m->name);
        item.itemID = firstMacro + macroIds.size();
        item.isTicked = m == current;
        item.colour = m->colour;
        choices.addItem (item);
        macroIds.add (m->id);
    }
    if (controller.addMacro)
    {
        choices.addSeparator();
        choices.addItem (newMacro, "New macro", ! controller.isFull || ! controller.isFull());
    }

    juce::PopupMenu menu;
    std::vector<gallium::modulation::Source> movers;
    if (isWired)
    {
        const auto what = controller.whatMoves (target.port);
        menu.addSectionHeader (target.port.name + (target.port.signalOnly ? " is wired to " : " is moved by ") + what);
    }
    if (controller.canMove (target.port))
    {
        menu.addItem (addLfo, "Add LFO");
        menu.addItem (addEnvelope, "Add envelope");
        movers = controller.getMovers (target.port);
        juce::PopupMenu there;
        for (size_t i = 0; i < movers.size(); ++i)
            there.addItem (firstMover + (int) i, movers[i].name);
        menu.addSubMenu ("Connect to", there, ! movers.empty());
        if (! isWired && input >= 0 && onNode->canShowSocket (input))
            menu.addItem (socket, showsSocket ? "Hide socket" : "Show socket");
        menu.addSeparator();
    }
    if (current != nullptr)
    {
        menu.addSectionHeader (target.port.name + " is turned by " + current->name);
        menu.addItem (setRange, "Set range...");
        menu.addItem (unassign, "Unassign from macro");
        menu.addSeparator();
    }
    if (isWired)
        menu.addItem (disconnect, "Disconnect");
    else
        menu.addSubMenu (current != nullptr ? "Link to another macro" : "Link to macro", choices, choices.getNumItems() > 0);

    // The macro is looked up again by its id: it could be gone by the time it's chosen.
    menu.showMenuAsync (menuAtMouse (target.owner),
        [target, &controller, macroIds, movers, input, showsSocket, onNode = juce::Component::SafePointer<NodeComponent> (onNode), owner = juce::Component::SafePointer<juce::Component> (&target.owner)] (int result)
        {
            if (owner == nullptr || result == 0)
                return;
            if (result == disconnect)
                return controller.disconnect (target.port);

            if (result == setRange)
                return showRangeBox (target);
            if (result == socket)
            {
                if (onNode != nullptr)
                    onNode->showSocket (input, ! showsSocket);
                return;
            }
            if (result == addLfo || result == addEnvelope)
                return controller.addMover (target.port, result == addLfo ? gallium::modulation::Kind::lfo : gallium::modulation::Kind::envelope, target.travel);
            if (result >= firstMover)
                return controller.connectMover (target.port, movers[(size_t) (result - firstMover)], target.travel);
            if (! canLink (target.port))
                return;

            if (result == unassign)
            {
                target.port.releaseMacro();
            }
            else
            {
                gallium::Macro* chosen = result == newMacro ? controller.addMacro() : nullptr;
                if (result != newMacro)
                    for (auto* m : controller.getMacros())
                        if (m->id == macroIds[result - firstMacro])
                            chosen = m;
                if (chosen == nullptr || owner == nullptr)
                    return;

                const bool isNew = target.port.mode.load() != gallium::InputSourceMode::macro;
                link (target.port, *chosen, target.range);
                if (isNew && target.opensRangeBox)
                    showRangeBox (target);
            }

            owner->repaint();
            if (auto* parent = owner->getParentComponent())
                parent->repaint(); // the socket beside a slider or number shows the macro's colour
        });
}

} // namespace gallium::editor::macrolinks
