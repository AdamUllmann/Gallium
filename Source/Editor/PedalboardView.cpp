#include "PedalboardView.h"
#include "MenuPlacement.h"
#include "Skin.h"
#include "../Graph/EffectChain.h"
#include "../Graph/EffectLibrary.h"
#include "../Nodes/AudioInputNode.h"
#include "../Nodes/SubgraphNode.h"

#include <utility>

namespace gallium::editor
{

namespace
{
    constexpr int headerHeight = 36;
    constexpr int footerHeight = 84;
    constexpr int knobCellWidth = 80;
    constexpr int knobCellHeight = 92;

    /** A pedal's colour: its kind, if it's one of the built-in effects, else the subgraph colour. */
    juce::Colour colourFor (const juce::String& graphName)
    {
        const auto& s = skin::get();
        for (auto& fx : effects::builtIn())
            if (fx.name.equalsIgnoreCase (graphName))
            {
                if (fx.category == "Drive")      return s.colours.danger;
                if (fx.category == "Amp")        return s.colours.accent;
                if (fx.category == "Filter")     return s.categories.process;
                if (fx.category == "Pitch")      return s.colours.portMidi;
                if (fx.category == "Modulation") return s.categories.io;
                if (fx.category == "Time")       return s.categories.source;
                if (fx.category == "Dynamics")   return s.colours.warning;
                return s.categories.utility;
            }
        return s.categories.subgraph;
    }

    juce::String nameOf (const gallium::Project& project, const gallium::Node* node)
    {
        if (node == nullptr)
            return {};
        if (auto* sub = dynamic_cast<const gallium::SubgraphNode*> (node))
            if (auto* def = project.getLibrary().find (sub->getDefinitionId()))
                return def->name;
        return node->displayName;
    }

    void drawCross (juce::Graphics& g, juce::Rectangle<float> r, float thickness)
    {
        r = r.withSizeKeepingCentre (r.getWidth() * 0.45f, r.getHeight() * 0.45f);
        g.drawLine ({ r.getTopLeft(), r.getBottomRight() }, thickness);
        g.drawLine ({ r.getBottomLeft(), r.getTopRight() }, thickness);
    }

    void drawOpenArrow (juce::Graphics& g, juce::Rectangle<float> r, float thickness)
    {
        r = r.withSizeKeepingCentre (r.getWidth() * 0.45f, r.getHeight() * 0.45f);
        juce::Path p;
        p.startNewSubPath (r.getX(), r.getBottom());
        p.lineTo (r.getRight(), r.getY());
        p.startNewSubPath (r.getX() + r.getWidth() * 0.35f, r.getY());
        p.lineTo (r.getRight(), r.getY());
        p.lineTo (r.getRight(), r.getY() + r.getHeight() * 0.65f);
        g.strokePath (p, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

// -- The strip everything sits on ---------------------------------------------------

class PedalboardView::Strip : public juce::Component
{
public:
    explicit Strip (PedalboardView& b) : board (b) { setInterceptsMouseClicks (false, true); }

    int cableY = 0, cableFrom = 0, cableTo = 0;

    void paint (juce::Graphics&) override; // below, where a Pedal is known

private:
    PedalboardView& board;
};

// -- Source and Audio Out -------------------------------------------------------------

class PedalboardView::Block : public juce::Component,
                              public juce::SettableTooltipClient
{
public:
    Block (juce::String kindToShow, bool clickable) : kind (std::move (kindToShow))
    {
        if (clickable)
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setInterceptsMouseClicks (clickable, false);
    }

    void set (const juce::String& newName, const juce::String& newDetail)
    {
        name = newName;
        detail = newDetail;
        repaint();
    }

    std::function<void()> onClick;

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const float corner = s.shape.nodeCorner;

        g.setColour (s.colours.nodeBody);
        g.fillRoundedRectangle (r, corner);
        g.setColour (hover ? s.colours.selection : s.colours.nodeBorder);
        g.drawRoundedRectangle (r, corner, hover ? 1.5f : juce::jmax (1.0f, s.shape.nodeBorder));

        auto text = getLocalBounds().reduced (12, 14);
        g.setColour (s.colours.textDim);
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)).withExtraKerningFactor (0.08f));
        g.drawText (kind.toUpperCase(), text.removeFromTop (16), juce::Justification::centred);

        g.setColour (s.colours.text);
        g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
        g.drawFittedText (name, text.removeFromTop (44), juce::Justification::centred, 2, 0.85f);

        g.setColour (s.colours.textDim);
        g.setFont (juce::Font (juce::FontOptions (11.5f)));
        g.drawFittedText (detail, text.removeFromBottom (48), juce::Justification::centredBottom, 3, 0.9f);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = onClick != nullptr; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick && getLocalBounds().contains (e.getPosition()))
            onClick();
    }

private:
    juce::String kind, name, detail;
    bool hover = false;
};

// -- The + between pedals, and the "Add effect" place at the end ------------------------

class PedalboardView::AddSlot : public juce::Component,
                                public juce::SettableTooltipClient
{
public:
    AddSlot (int index, bool isBig) : chainIndex (index), big (isBig)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (big ? juce::String ("Add an effect at the end of the chain, just before Audio Out")
                        : juce::String ("Add an effect here"));
    }

    const int chainIndex;
    std::function<void (int)> onClick;

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();

        if (big)
        {
            const auto r = getLocalBounds().toFloat().reduced (2.0f);
            const float corner = s.shape.nodeCorner;
            g.setColour (hover ? s.colours.canvas.brighter (0.04f) : s.colours.canvas);
            g.fillRoundedRectangle (r, corner);

            juce::Path outline;
            outline.addRoundedRectangle (r, corner);
            const float dashes[] = { 6.0f, 5.0f };
            juce::Path dashed;
            juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (hover ? s.colours.selection : s.colours.textDim.withMultipliedAlpha (0.7f));
            g.fillPath (dashed);

            auto centre = r.getCentre();
            g.setFont (juce::Font (juce::FontOptions (30.0f)));
            g.drawText ("+", juce::Rectangle<float> (0, centre.y - 46.0f, (float) getWidth(), 40.0f), juce::Justification::centred);
            g.setFont (juce::Font (juce::FontOptions (13.5f, juce::Font::bold)));
            g.drawText ("Add effect", juce::Rectangle<float> (0, centre.y - 4.0f, (float) getWidth(), 22.0f), juce::Justification::centred);
            return;
        }

        const auto dot = getLocalBounds().toFloat().withSizeKeepingCentre (24.0f, 24.0f);
        g.setColour (hover ? s.colours.selection : s.colours.button);
        g.fillEllipse (dot);
        g.setColour (hover ? s.colours.accentText : s.colours.textSecondary);
        const auto c = dot.getCentre();
        g.fillRect (juce::Rectangle<float> (c.x - 5.0f, c.y - 1.0f, 10.0f, 2.0f));
        g.fillRect (juce::Rectangle<float> (c.x - 1.0f, c.y - 5.0f, 2.0f, 10.0f));
    }

    bool hitTest (int x, int y) override
    {
        if (big)
            return true;
        return getLocalBounds().toFloat().withSizeKeepingCentre (30.0f, 30.0f).contains ((float) x, (float) y);
    }

    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick && getLocalBounds().contains (e.getPosition()))
            onClick (chainIndex);
    }

private:
    const bool big;
    bool hover = false;
};

// -- A pedal --------------------------------------------------------------------------

class PedalboardView::Pedal : public juce::Component,
                              public juce::SettableTooltipClient
{
public:
    Pedal (PedalboardView& b, std::shared_ptr<gallium::Node> nodeToShow, const juce::String& graphName)
        : board (b), keep (std::move (nodeToShow)), node (*dynamic_cast<gallium::SubgraphNode*> (keep.get())),
          title (graphName), colour (colourFor (graphName))
    {
        for (int i = node.getNumSignalInputs(); i < (int) node.inputs.size(); ++i)
        {
            auto knob = std::make_unique<Knob> (*this, i);
            addAndMakeVisible (*knob);
            knobs.push_back (std::move (knob));
        }
        update();
    }

    const juce::String& getNodeId() const noexcept { return node.id; }
    bool isBeingDragged() const noexcept           { return dragging; }

    /** Two knobs across, like a stompbox; with more than six of them it's as
        wide as they need in two rows, like the front of an amplifier. */
    int getNumKnobColumns() const noexcept { return knobs.size() <= 6 ? 2 : ((int) knobs.size() + 1) / 2; }
    int getNumKnobRows() const noexcept    { return juce::jmax (1, ((int) knobs.size() + getNumKnobColumns() - 1) / getNumKnobColumns()); }
    int getIdealWidth() const noexcept     { return juce::jmax (pedalWidth, getNumKnobColumns() * knobCellWidth + pedalWidth - 2 * knobCellWidth); }
    int dragHomeX = 0;

    /** Knob values and states from the graph (a macro turned, automation, an edit in the Graph view). */
    void update()
    {
        for (auto& k : knobs)
            k->update();
        if (shownBypassed != node.bypassed.load())
        {
            shownBypassed = node.bypassed.load();
            for (auto& k : knobs)
                k->setAlpha (shownBypassed ? 0.45f : 1.0f);
            repaint();
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        area.removeFromTop (headerHeight + 4);
        area.removeFromBottom (footerHeight);

        const int rows = getNumKnobRows(), columns = getNumKnobColumns();
        const int cellH = juce::jmin (knobCellHeight, area.getHeight() / rows);
        auto grid = area.withSizeKeepingCentre (knobCellWidth * columns, area.getHeight()).withHeight (cellH * rows); // from the top, like a pedal's controls

        for (size_t i = 0; i < knobs.size(); ++i)
        {
            const int row = (int) i / columns, col = (int) i % columns;
            auto cell = juce::Rectangle<int> (grid.getX() + col * knobCellWidth, grid.getY() + row * cellH, knobCellWidth, cellH);
            if (columns == 2 && knobs.size() % 2 == 1 && i == knobs.size() - 1)
                cell.setX (grid.getCentreX() - knobCellWidth / 2); // an odd one out goes in the middle
            knobs[i]->setBounds (cell.reduced (4, 2));
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const float corner = s.shape.nodeCorner;
        const bool bypassed = node.bypassed.load();

        g.setColour (s.colours.nodeBody);
        g.fillRoundedRectangle (r, corner);

        // The top in the pedal's colour, like a painted enclosure.
        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path clip;
            clip.addRoundedRectangle (r, corner);
            g.reduceClipRegion (clip);
            g.setColour (colour.withMultipliedAlpha (bypassed ? 0.25f : 0.75f));
            g.fillRect (r.withHeight ((float) headerHeight));
            g.setColour (colour.withMultipliedAlpha (bypassed ? 0.03f : 0.08f));
            g.fillRect (r.withTrimmedTop ((float) headerHeight));
        }

        g.setColour (dragging ? s.colours.selection : s.colours.nodeBorder);
        g.drawRoundedRectangle (r, corner, dragging ? 2.0f : juce::jmax (1.0f, s.shape.nodeBorder));

        // Title, the arrow that opens it, and the cross that removes it.
        auto header = getLocalBounds().removeFromTop (headerHeight).reduced (8, 0);
        // A bypassed one's top is nearly the pedal's own colour, where a
        // skin's title colour may not show.
        const auto titleColour = bypassed ? s.colours.text.withMultipliedAlpha (0.6f) : s.colours.nodeTitleText;
        g.setColour (hovered == Part::remove ? s.colours.danger : titleColour.withMultipliedAlpha (0.8f));
        drawCross (g, removeArea().toFloat(), 1.6f);
        g.setColour (hovered == Part::open && ! bypassed ? s.colours.accentText : titleColour.withMultipliedAlpha (hovered == Part::open ? 1.0f : 0.8f));
        drawOpenArrow (g, openArea().toFloat(), 1.6f);
        header.removeFromLeft (openArea().getWidth());
        header.removeFromRight (removeArea().getWidth());
        g.setColour (titleColour);
        g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
        g.drawFittedText (title, header, juce::Justification::centred, 1, 0.8f);

        // The footswitch, with its light above it: lit while the pedal is on.
        const auto led = ledArea().toFloat();
        const auto lit = colour.brighter (0.4f);
        if (! bypassed)
        {
            g.setColour (lit.withAlpha (0.35f));
            g.fillEllipse (led.expanded (4.0f));
        }
        g.setColour (bypassed ? s.colours.track : lit);
        g.fillEllipse (led);

        const auto sw = switchArea().toFloat();
        skin::drawShadow (g, sw, sw.getWidth() * 0.5f, 6.0f, 0.7f);
        juce::Path cap;
        cap.addEllipse (sw);
        skin::fillShaded (g, cap, sw, hovered == Part::footswitch ? s.colours.knob.brighter (0.15f) : s.colours.knob, 0.25f);
        g.setColour (s.colours.nodeBorder);
        g.drawEllipse (sw, 1.0f);
        g.setColour (s.colours.textDim);
        g.drawEllipse (sw.reduced (6.0f), 1.0f);

        if (bypassed)
        {
            g.setColour (s.colours.textDim);
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)).withExtraKerningFactor (0.08f));
            g.drawText ("BYPASSED", getLocalBounds().withBottom (ledArea().getY() - 3).removeFromBottom (14), juce::Justification::centred);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto part = partAt (e.getPosition());
        if (part != hovered)
        {
            hovered = part;
            setMouseCursor (part == Part::header ? juce::MouseCursor::DraggingHandCursor
                          : part == Part::none   ? juce::MouseCursor::NormalCursor
                                                 : juce::MouseCursor::PointingHandCursor);
            setTooltip (part == Part::header     ? "Drag to move this effect along the chain"
                      : part == Part::open       ? "Open this effect in the Graph view"
                      : part == Part::remove     ? "Remove this effect"
                      : part == Part::footswitch ? (node.bypassed.load() ? "Turn this effect back on" : "Bypass this effect")
                                                 : "");
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = Part::none;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = partAt (e.getPosition());
        dragging = false;
        dragHomeX = getX();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressed != Part::header)
            return;

        if (! dragging && e.getDistanceFromDragStartX() != 0 && std::abs (e.getDistanceFromDragStartX()) > 3)
        {
            dragging = true;
            toFront (false);
        }

        if (dragging)
        {
            setTopLeftPosition (dragHomeX + e.getDistanceFromDragStartX(), getY());
            board.pedalDragged (*this, getBounds().getCentreX());
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging)
        {
            dragging = false;
            pressed = Part::none;
            board.pedalDropped (*this);
            return;
        }

        const auto part = std::exchange (pressed, Part::none); // so a press that only closes a menu isn't a click here
        if (partAt (e.getPosition()) != part)
            return;

        switch (part)
        {
            case Part::footswitch:
                node.bypassed = ! node.bypassed.load();
                update();
                repaint();
                if (board.onValueChanged)
                    board.onValueChanged();
                break;
            case Part::open:
                board.later ([id = node.id] (PedalboardView& b) { if (b.onOpen) b.onOpen (id); });
                break;
            case Part::remove:
                board.later ([id = node.id] (PedalboardView& b) { if (b.onRemove) b.onRemove (id); });
                break;
            case Part::header:
            case Part::none:
                break;
        }
    }

private:
    enum class Part { none, header, open, remove, footswitch };

    juce::Rectangle<int> openArea() const   { return { 4, 4, 28, headerHeight - 8 }; }
    juce::Rectangle<int> removeArea() const { return { getWidth() - 32, 4, 28, headerHeight - 8 }; }
    juce::Rectangle<int> switchArea() const
    {
        return getLocalBounds().removeFromBottom (footerHeight).withSizeKeepingCentre (44, 44).translated (0, 11);
    }
    juce::Rectangle<int> ledArea() const
    {
        const auto sw = switchArea();
        return { sw.getCentreX() - 4, sw.getY() - 14, 8, 8 };
    }

    Part partAt (juce::Point<int> p) const
    {
        if (openArea().contains (p))   return Part::open;
        if (removeArea().contains (p)) return Part::remove;
        if (p.y < headerHeight)        return Part::header;
        if (switchArea().expanded (4).contains (p)) return Part::footswitch;
        return Part::none;
    }

    // One of the pedal's knobs: a macro socket of its Subgraph node.
    class Knob : public juce::Slider
    {
    public:
        Knob (Pedal& owner, int index) : pedal (owner), inputIndex (index)
        {
            setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            setTextBoxStyle (juce::Slider::TextBoxBelow, true, 64, 16);
            setRange (0.0, 1.0, 0.001);
            setScrollWheelEnabled (false); // the wheel scrolls the board
            setPopupDisplayEnabled (false, false, nullptr);
            setDoubleClickReturnValue (true, pedal.board.project.getMacroDefault (pedal.node, inputIndex));
            textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
            valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("0123456789.-").getDoubleValue() / 100.0; };
            updateText(); // a knob at 0 already is, so setting it writes nothing
            getProperties().set ("caption", port().name);
            getProperties().set ("knobPadding", 4);

            onValueChange = [this]
            {
                if (auto* m = macroItTurns())
                {
                    const float lo = port().macroRangeMin.load(), hi = port().macroRangeMax.load();
                    if (pedal.board.onTurnMacro)
                        pedal.board.onTurnMacro (*m, juce::jlimit (0.0f, 1.0f, ((float) getValue() - lo) / (hi - lo)));
                }
                else if (port().mode.load() == gallium::InputSourceMode::constant)
                {
                    port().constantValue = (float) getValue();
                }
                else
                {
                    return;
                }
                if (pedal.board.onValueChanged)
                    pedal.board.onValueChanged();
            };
            update();
        }

        void update()
        {
            const auto mode = port().mode.load();
            auto* inner = pedal.node.getMacroForInput (inputIndex);
            auto* turns = macroItTurns();
            const auto c = turns != nullptr ? turns->colour // the same colour as in the macro bar
                         : inner != nullptr ? inner->colour : skin::get().categories.utility;
            setColour (juce::Slider::rotarySliderFillColourId, c);
            setColour (juce::Slider::thumbColourId, c);

            const bool plain = mode == gallium::InputSourceMode::constant;
            setEnabled (plain || turns != nullptr);

            juce::String tip;
            if (turns != nullptr)
                tip = "Turns the \"" + turns->name + "\" macro in the macro bar. Right-click to free it from that.";
            if (mode == gallium::InputSourceMode::connection)
                tip = "Wired to something in the Graph view, so it can't be turned here.";
            if (plain)
                tip = "Right-click to add this knob to the macro bar, where your DAW can automate it.";
            setTooltip (tip);

            if (isMouseButtonDown())
                return;

            if (plain || turns != nullptr)
                setValue ((double) port().getShown().now, juce::dontSendNotification);
            else if (inner != nullptr)
                setValue ((double) inner->value.load(), juce::dontSendNotification); // what the inner macro is set to, however it's driven
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu())
            {
                juce::Slider::mouseDown (e);
                return;
            }

            const auto mode = port().mode.load();
            juce::PopupMenu menu;
            menu.addItem (1, "Add to macro bar", mode == gallium::InputSourceMode::constant);
            if (mode == gallium::InputSourceMode::macro)
                menu.addItem (2, "Free from its macro");

            menu.showMenuAsync (menuAtMouse (*this),
                [safeThis = juce::Component::SafePointer<Knob> (this)] (int result)
                {
                    if (safeThis == nullptr)
                        return;
                    auto& board = safeThis->pedal.board;
                    if (result == 1 && board.onPinKnob)
                    {
                        board.onPinKnob (safeThis->pedal.node.id, safeThis->inputIndex);
                    }
                    else if (result == 2)
                    {
                        safeThis->port().releaseMacro();
                        safeThis->update();
                        if (board.onValueChanged)
                            board.onValueChanged();
                    }
                });
        }

        void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) juce::Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override   { if (! e.mods.isPopupMenu()) juce::Slider::mouseUp (e); }

    private:
        gallium::InputPort& port() const { return *pedal.node.inputs[(size_t) inputIndex]; }

        /** The macro in the macro bar this knob is on, if turning it can reach the knob's value at all. */
        gallium::Macro* macroItTurns() const
        {
            auto* m = port().mode.load() == gallium::InputSourceMode::macro ? port().macroSource.load() : nullptr;
            return std::abs (port().macroRangeMax.load() - port().macroRangeMin.load()) > 1.0e-6f ? m : nullptr;
        }

        Pedal& pedal;
        const int inputIndex;
    };

    PedalboardView& board;
    std::shared_ptr<gallium::Node> keep; // the node stays alive while it's on the board, even if the graph drops it first
    gallium::SubgraphNode& node;
    juce::String title;
    juce::Colour colour;
    std::vector<std::unique_ptr<Knob>> knobs;
    Part hovered = Part::none, pressed = Part::none;
    bool dragging = false;
    bool shownBypassed = false;
};

void PedalboardView::Strip::paint (juce::Graphics& g)
{
    const auto& s = skin::get();

    // The signal path, left to right from the Source to Audio Out.
    if (cableTo > cableFrom)
    {
        const float w = juce::jmax (2.0f, s.shape.cableWidth + 1.0f);
        g.setColour (s.colours.cable.withMultipliedAlpha (0.55f));
        g.fillRect (juce::Rectangle<float> ((float) cableFrom, (float) cableY - w * 0.5f, (float) (cableTo - cableFrom), w));
    }

    // Here rather than in the pedals: a shadow reaches past its owner's edges.
    const auto shadowUnder = [&g, &s] (const juce::Component* c, float spread, float strength)
    {
        if (c != nullptr)
            skin::drawShadow (g, c->getBounds().toFloat().reduced (1.0f), s.shape.nodeCorner, spread, strength);
    };
    shadowUnder (board.source.get(), 10.0f, 0.8f);
    shadowUnder (board.output.get(), 10.0f, 0.8f);
    for (auto& p : board.pedals)
        shadowUnder (p.get(), p->isBeingDragged() ? 22.0f : 12.0f, p->isBeingDragged() ? 1.4f : 0.9f);

    if (board.dropIndicatorX >= 0)
    {
        g.setColour (s.colours.selection);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) board.dropIndicatorX - 2.0f, 16.0f, 4.0f, (float) getHeight() - 32.0f), 2.0f);
    }
}

// -- The board ---------------------------------------------------------------------------

PedalboardView::PedalboardView (gallium::Project& projectToShow)
    : project (projectToShow)
{
    strip = std::make_unique<Strip> (*this);
    viewport.setViewedComponent (strip.get(), false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);

    hintLabel.setText ("The effects just before Audio Out. Everything that feeds them is the Source: "
                       "click it to see it in the Graph view.", juce::dontSendNotification);
    hintLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    hintLabel.getProperties().set ("skinColour", "textDim");
    hintLabel.setJustificationType (juce::Justification::centred);
    hintLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (hintLabel);

    refresh();
}

PedalboardView::~PedalboardView()
{
    stopTimer();
}

juce::String PedalboardView::describeChain() const
{
    const auto c = gallium::chain::find (project.getRoot());

    juce::String d;
    d << juce::String::toHexString ((juce::pointer_sized_int) c.output) << "|"
      << juce::String::toHexString ((juce::pointer_sized_int) c.sourceLeft) << "|"
      << juce::String::toHexString ((juce::pointer_sized_int) c.sourceRight) << "|"
      << nameOf (project, c.sourceLeft) << "|" << nameOf (project, c.sourceRight);

    for (auto* p : c.pedals)
    {
        d << "|" << juce::String::toHexString ((juce::pointer_sized_int) p) << ":" << nameOf (project, p);
        for (int i = p->getNumSignalInputs(); i < (int) p->inputs.size(); ++i)
            d << ":" << p->inputs[(size_t) i]->name;
    }
    return d;
}

void PedalboardView::refresh()
{
    lastDescription = describeChain();

    pedals.clear();
    slots.clear();
    source.reset();
    output.reset();
    dropIndicatorX = -1;

    auto& root = project.getRoot();
    const auto c = gallium::chain::find (root);

    source = std::make_unique<Block> ("Source", true);
    source->onClick = [this] { if (onShowGraph) onShowGraph(); };
    source->setTooltip ("Everything before the first effect. Click to see it in the Graph view.");
    {
        // Named after the patch, unless it's only the track coming in.
        juce::StringArray feeds;
        bool onlyAudioIn = true;
        for (auto* n : { c.sourceLeft, c.sourceRight })
            if (n != nullptr)
            {
                feeds.addIfNotAlreadyThere (nameOf (project, n));
                onlyAudioIn = onlyAudioIn && dynamic_cast<const gallium::AudioInputNode*> (n) != nullptr;
            }

        if (c.output == nullptr)
            source->set (project.getRootName(), "This patch has no Audio Out, so there's nowhere for effects to go.");
        else if (feeds.isEmpty())
            source->set ("Nothing", "Nothing is wired into Audio Out yet.");
        else if (onlyAudioIn)
            source->set ("Audio In", "The track this plugin is on");
        else
            source->set (project.getRootName(), "Ends in " + feeds.joinIntoString (" and ") + ". Click to see it in the graph.");
    }
    strip->addAndMakeVisible (*source);

    for (size_t i = 0; i < c.pedals.size(); ++i)
    {
        auto slot = std::make_unique<AddSlot> ((int) i, false);
        slot->onClick = [this] (int index) { later ([index] (PedalboardView& b) { if (b.onAddEffect) b.onAddEffect (index); }); };
        strip->addAndMakeVisible (*slot);
        slots.push_back (std::move (slot));

        std::shared_ptr<gallium::Node> shared;
        for (auto& n : root.getNodes())
            if (n.get() == c.pedals[i])
                shared = n;

        auto pedal = std::make_unique<Pedal> (*this, shared, nameOf (project, c.pedals[i]));
        strip->addAndMakeVisible (*pedal);
        pedals.push_back (std::move (pedal));
    }

    if (c.output != nullptr)
    {
        auto end = std::make_unique<AddSlot> ((int) c.pedals.size(), true);
        end->onClick = [this] (int index) { later ([index] (PedalboardView& b) { if (b.onAddEffect) b.onAddEffect (index); }); };
        strip->addAndMakeVisible (*end);
        slots.push_back (std::move (end));

        output = std::make_unique<Block> ("Output", false);
        output->set ("Audio Out", "To your speakers, or the next plugin on the track");
        strip->addAndMakeVisible (*output);
    }

    layoutStrip();
    repaint();
}

void PedalboardView::layoutStrip()
{
    const int height = juce::jmax (200, viewport.getHeight() - viewport.getScrollBarThickness());

    int rows = 2;
    for (auto& p : pedals)
        rows = juce::jmax (rows, p->getNumKnobRows());
    const int pedalHeight = juce::jlimit (220, juce::jmax (220, height - 32), headerHeight + 8 + rows * knobCellHeight + footerHeight);
    const int top = (height - pedalHeight) / 2;
    const int blockHeight = juce::jmin (pedalHeight, 180);
    const int blockTop = (height - blockHeight) / 2;

    int x = margin;
    source->setBounds (x, blockTop, blockWidth, blockHeight);
    x += blockWidth;

    for (size_t i = 0; i < pedals.size(); ++i)
    {
        slots[i]->setBounds (x, blockTop, slotWidth, blockHeight);
        x += slotWidth;
        pedals[i]->setBounds (x, top, pedals[i]->getIdealWidth(), pedalHeight);
        x = pedals[i]->getRight();
    }

    if (output != nullptr)
    {
        x += slotWidth;
        slots.back()->setBounds (x, top, pedalWidth, pedalHeight);
        x += pedalWidth + slotWidth;
        output->setBounds (x, blockTop, blockWidth, blockHeight);
        x += blockWidth;
    }

    strip->cableY = height / 2;
    strip->setSize (juce::jmax (x + margin, viewport.getWidth()), height);

    // A short chain sits in the middle of the board.
    if (x + margin < viewport.getWidth())
    {
        const int shift = (viewport.getWidth() - (x + margin)) / 2;
        for (int i = 0; i < strip->getNumChildComponents(); ++i)
            if (auto* child = strip->getChildComponent (i))
                child->setTopLeftPosition (child->getX() + shift, child->getY());
    }

    strip->cableFrom = source->getBounds().getCentreX();
    strip->cableTo = output != nullptr ? output->getBounds().getCentreX() : strip->cableFrom;

    strip->repaint();
}

void PedalboardView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    // A Viewport only hears the wheel over what's in it, so not over the
    // space around the pedals: that comes here.
    if (! viewport.useMouseWheelMoveIfNeeded (e, wheel))
        juce::Component::mouseWheelMove (e, wheel);
}

void PedalboardView::resized()
{
    auto area = getLocalBounds();
    hintLabel.setBounds (area.removeFromBottom (28).reduced (12, 4));
    viewport.setBounds (area);
    layoutStrip();
}

void PedalboardView::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    const auto r = getLocalBounds().toFloat();
    g.setColour (s.colours.canvas);
    g.fillRoundedRectangle (r, juce::jmin (s.shape.controlCorner, 8.0f));
}

void PedalboardView::visibilityChanged()
{
    if (isVisible())
    {
        refresh();
        startTimerHz (10);
    }
    else
    {
        stopTimer();
    }
}

void PedalboardView::timerCallback()
{
    // Rebuilt when the chain itself changed (an edit in the Graph view, an
    // undo, a new patch); otherwise only the knobs and switches catch up.
    if (describeChain() != lastDescription)
    {
        refresh();
        return;
    }

    for (auto& p : pedals)
        p->update();
}

void PedalboardView::reveal (int chainIndex)
{
    if (pedals.empty())
        return;

    const auto& pedal = *pedals[(size_t) juce::jlimit (0, (int) pedals.size() - 1, chainIndex < 0 ? (int) pedals.size() - 1 : chainIndex)];
    const auto area = pedal.getBounds().expanded (slotWidth, 0);
    auto x = viewport.getViewPositionX();
    if (area.getX() < x)
        x = area.getX();
    else if (area.getRight() > x + viewport.getViewWidth())
        x = area.getRight() - viewport.getViewWidth();
    viewport.setViewPosition (x, 0);
}

void PedalboardView::later (std::function<void (PedalboardView&)> fn)
{
    // After the click that asked for it has finished: the edit rebuilds
    // the board, and with it the pedal or button that was clicked.
    juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<PedalboardView> (this), fn = std::move (fn)]
    {
        if (safeThis != nullptr)
            fn (*safeThis);
    });
}

// -- Dragging a pedal along the chain ----------------------------------------------------

int PedalboardView::dropIndexFor (const Pedal& pedal) const
{
    // Past a pedal once its leading edge is over the middle of that one,
    // however wide either of them is.
    const int edge = pedal.getX() > pedal.dragHomeX ? pedal.getRight() : pedal.getX();
    int index = 0;
    for (auto& p : pedals)
        if (p.get() != &pedal && p->getBounds().getCentreX() < edge)
            ++index;
    return index;
}

void PedalboardView::pedalDragged (Pedal& pedal, int)
{
    // Where it would go: the gap after the pedal it's now past.
    const int index = dropIndexFor (pedal);
    std::vector<const Pedal*> others;
    for (auto& p : pedals)
        if (p.get() != &pedal)
            others.push_back (p.get());

    if (index < (int) others.size())
        dropIndicatorX = others[(size_t) index]->getX() - slotWidth / 2;
    else if (! others.empty())
        dropIndicatorX = others.back()->getRight() + slotWidth / 2;
    else
        dropIndicatorX = source->getRight() + slotWidth / 2;

    // Scroll along when it's dragged to an edge.
    const auto inView = pedal.getBounds().getCentreX() - viewport.getViewPositionX();
    if (inView < 60 || inView > viewport.getWidth() - 60)
        viewport.autoScroll (inView, 10, 60, 12);

    strip->repaint();
}

void PedalboardView::pedalDropped (Pedal& pedal)
{
    dropIndicatorX = -1;

    int from = -1;
    for (size_t i = 0; i < pedals.size(); ++i)
        if (pedals[i].get() == &pedal)
            from = (int) i;

    const int to = dropIndexFor (pedal);

    if (from >= 0 && to != from)
    {
        // The owner rewires, then refresh() puts every pedal in its new place.
        later ([id = pedal.getNodeId(), to] (PedalboardView& b) { if (b.onMove) b.onMove (id, to); });
        return;
    }

    layoutStrip(); // back where it was
}

} // namespace gallium::editor
