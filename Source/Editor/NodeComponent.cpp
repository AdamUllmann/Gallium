#include "NodeComponent.h"
#include "MacroLinkableSlider.h"
#include "PortNumberBox.h"
#include "UnitBox.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/MathNode.h"
#include "../Graph/Arrange.h"
#include "../Graph/NodeTypes.h"
#include "Skin.h"

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace gallium::editor
{

NodeComponent::NodeComponent (gallium::Node& nodeToDisplay) : node (nodeToDisplay)
{
    // Clicking a node (see mouseDown()) grabs keyboard focus for it, even
    // though this component never handles a key press itself -- so that
    // Ctrl+C/Ctrl+V still reach NodeGraphEditor's own keyPressed() via
    // JUCE's normal escalation to parent components when the currently-
    // focused component doesn't handle a key itself. Without this, those
    // shortcuts would only work if the *background* (not a node) was the
    // last thing clicked, since that's the only other place focus is
    // explicitly grabbed (see NodeGraphEditor::mouseDown()).
    setWantsKeyboardFocus (true);

    deleteButton.getProperties().set ("skinRole", "delete");
    if (gallium::skin::get().style.deleteButton == gallium::skin::DeleteStyle::plain)
        deleteButton.getProperties().set ("onTitle", true); // and not on a box of its own
    deleteButton.setTooltip ("Delete this node");
    deleteButton.onClick = [this]
    {
        if (listener != nullptr)
            listener->deleteNodeRequested (*this);
    };
    addAndMakeVisible (deleteButton);

    switchButton.onClick = [this] { setOff (! node.off.load()); };
    switchButton.setTitle ("On or off");
    addChildComponent (switchButton);
    switchButton.setVisible (hasSwitch());
    addChildComponent (overviewCover);

    updateSize();
}

// -- Where everything goes ----------------------------------------------------------

namespace
{
    // A knob, and room around it for the arc that shows a macro's range.
    constexpr int knobSize = 24, knobArea = 34, knobHeight = 30, boxHeight = 18;
}

void NodeComponent::addKnob (juce::Slider& slider, UnitBox* unit, int input)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, settingBoxWidth, boxHeight);
    slider.getProperties().set ("knobPadding", (knobHeight - knobSize) / 2);
    addAndMakeVisible (slider);

    knobs.push_back ({ &slider, unit, input });
    if (unit != nullptr)
    {
        if (auto* setting = dynamic_cast<MacroLinkableSlider*> (&slider))
        {
            setting->setUnitOnButton (true);
            unit->setSlider (*setting);
        }
        addAndMakeVisible (*unit); // over the box, so after it
    }
}

void NodeComponent::addSetting (MacroLinkableSlider& slider, UnitBox* unit)
{
    for (int i = 0; i < (int) node.inputs.size(); ++i)
        if (slider.controls (*node.inputs[(size_t) i]))
        {
            slider.setTitle (node.inputs[(size_t) i]->name);
            addKnob (slider, unit, i);
            return;
        }
    jassertfalse; // not one of this node's inputs
}

void NodeComponent::layoutSetting (juce::Slider& slider, juce::Rectangle<int> line)
{
    // The knob's edge is as far from the node's as everything else is.
    const int box = slider.getTextBoxWidth(), width = box + knobArea;
    const int right = settingsRight > 0 ? settingsRight : getWidth();
    slider.setBounds (right - 8 - (knobArea + knobSize) / 2 - box, line.getCentreY() - knobHeight / 2, width, knobHeight);

    for (const auto& knob : knobs)
        if (knob.slider == &slider && knob.unit != nullptr)
        {
            const int unitWidth = knob.unit->getBestWidth();
            knob.unit->setBounds (slider.getX() + box - 2 - unitWidth, line.getCentreY() - boxHeight / 2 + 2, unitWidth, boxHeight - 4);
            // The number is centred in what's left (GalliumLookAndFeel::getLabelBorderSize()).
            slider.getProperties().set ("roomInBox", unitWidth);
        }
}

void NodeComponent::nameLine (juce::Rectangle<int> line, const juce::String& name)
{
    lineNames.emplace_back (line.getX() < 16 ? line.withTrimmedLeft (16 - line.getX()) : line, name);
}

void NodeComponent::nameLine (juce::Rectangle<int> line, const juce::String& name, juce::Component& control, int width)
{
    nameLine (line, name);
    control.setBounds (line.withTrimmedRight (8).removeFromRight (width).withSizeKeepingCentre (width, 20));
}

void NodeComponent::shareRow (juce::Rectangle<int> row, std::initializer_list<juce::Component*> parts, int gap)
{
    int left = (int) parts.size();
    for (auto* part : parts)
    {
        part->setBounds (row.removeFromLeft ((row.getWidth() - gap * (left - 1)) / left));
        row.removeFromLeft (gap);
        --left;
    }
}

void NodeComponent::measureLines()
{
    std::vector<int> shown;
    for (int i = 0; i < (int) node.inputs.size(); ++i)
        if (isInputShown (i))
            shown.push_back (i);
    std::stable_sort (shown.begin(), shown.end(), [this] (int a, int b) { return getInputRow (a) < getInputRow (b); });

    inputLines.assign (node.inputs.size(), {});
    constexpr int top = titleHeight + rowsTopMargin;
    const int outputsBottom = settingsRight > 0 ? top : top + getOutputsOnTop() * rowHeight;
    inputsBottom = top;
    for (const int i : shown)
    {
        const bool hasKnob = knobFor (i) != nullptr;
        if (hasKnob) // which is where the outputs' names are
            inputsBottom = juce::jmax (inputsBottom, outputsBottom);
        inputLines[(size_t) i] = { inputsBottom, hasKnob ? settingHeight : rowHeight };
        inputsBottom += inputLines[(size_t) i].height;
    }
}

const NodeComponent::Knob* NodeComponent::knobFor (int inputIndex) const
{
    const auto it = std::find_if (knobs.begin(), knobs.end(), [inputIndex] (const Knob& knob) { return knob.input == inputIndex; });
    return it != knobs.end() ? &*it : nullptr;
}

juce::Rectangle<int> NodeComponent::getInputLine (int index) const
{
    const auto line = juce::isPositiveAndBelow (index, (int) inputLines.size()) ? inputLines[(size_t) index] : Line { titleHeight + rowsTopMargin, rowHeight };
    return { 0, line.top, getWidth(), line.height };
}

juce::Rectangle<int> NodeComponent::getOutputLine (int index) const
{
    const int onTop = getOutputsOnTop();
    const int y = index < onTop ? titleHeight + rowsTopMargin + index * rowHeight
                                : juce::jmax (inputsBottom, titleHeight + rowsTopMargin + onTop * rowHeight) + (index - onTop) * rowHeight;
    return { 0, y, getWidth(), rowHeight };
}

int NodeComponent::portAreaHeight() const
{
    const int outputs = getVisibleOutputCount();
    if (outputs == 0 && inputsBottom <= titleHeight + rowsTopMargin)
        return titleHeight + 2; // no sockets (a Comment): the content starts right under the title

    int bottom = inputsBottom;
    for (int i = 0; i < outputs; ++i)
        bottom = juce::jmax (bottom, getOutputLine (i).getBottom());
    return bottom + gapBelowSockets;
}

void NodeComponent::updateSize()
{
    measureLines();
    if (node.editorWidth > 0.0f && node.editorHeight > 0.0f)
        setSize ((int) node.editorWidth, (int) node.editorHeight);
    else
        setSize ((int) gallium::widthOf (gallium::identifyNodeType (node)), portAreaHeight() + getExtraContentHeight());
    node.drawnWidth = (float) getWidth();
    node.drawnHeight = (float) getHeight();

    // setSize() only triggers JUCE's own automatic resized() call when the
    // size actually changes -- but updateSize() can legitimately run more
    // than once with an IDENTICAL result: a node with an already-stored
    // custom size (node.editorWidth/editorHeight) calls this once from
    // NodeComponent's own constructor, before any of a subclass's own
    // child components (sliders, knobs, ...) exist yet, and again from the
    // subclass's constructor after adding them -- and since both calls hit
    // the same "use the stored custom size" branch above, they produce the
    // same size, so the second call's setSize() is a no-op as far as JUCE
    // is concerned and never re-triggers resized(). Calling it here
    // unconditionally guarantees layoutExtraContent() runs against the
    // FULL, final set of child components at least once, rather than
    // leaving newly-added ones stuck at whatever default (0,0,0,0) bounds
    // they started at -- invisible -- until something else (a manual
    // resize) eventually forces a genuinely different size. Harmless
    // to call twice in a row on the ordinary path where setSize() already
    // triggered it: layoutExtraContent() is idempotent, just recomputing
    // the same bounds from the same current state.
    resized();

    // A size change only auto-invalidates this component's own old/new
    // bounds, not the cables NodeGraphCanvas draws to/from it -- same
    // underlying issue as dragging (see mouseDrag()), just triggered by a
    // resize instead of a move. Harmless no-op during construction, before
    // this component has been added to a parent yet.
    if (auto* parent = getParentComponent())
        parent->repaint();
}

void NodeComponent::setEditorSize (int width, int height)
{
    node.editorWidth = (float) juce::jmax (minCustomWidth, width);
    node.editorHeight = (float) juce::jmax (minHeight, height);
    updateSize(); // sees the size just written above and applies it directly
}

void NodeComponent::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;
    repaint();
}

void NodeComponent::resized()
{
    deleteButton.setBounds (getWidth() - deleteButtonSize - deleteButtonMargin,
                             (titleHeight - deleteButtonSize) / 2,
                             deleteButtonSize, deleteButtonSize);
    switchButton.setBounds (6, (titleHeight - switchSize) / 2, switchSize, switchSize);

    overviewCover.setBounds (getLocalBounds());

    // Each input's knob goes where its socket is, and comes and goes with it.
    measureLines();
    for (const auto& knob : knobs)
        if (knob.input >= 0)
        {
            const bool shown = isInputShown (knob.input);
            knob.slider->setVisible (shown);
            if (knob.unit != nullptr)
                knob.unit->setVisible (shown);
            if (shown)
                layoutSetting (*knob.slider, getInputLine (knob.input));
        }

    auto area = getLocalBounds();
    area.removeFromTop (portAreaHeight());
    lineNames.clear();
    layoutExtraContent (area);
    showSwitch();
}

// -- Its switch -----------------------------------------------------------------------

namespace
{
    /** What turning a node off comes to, for the switch's tooltip. */
    juce::String whatOffIs (const gallium::Node& node)
    {
        using Type = gallium::NodeType;
        const auto type = gallium::identifyNodeType (node);
        const auto isOneOf = [type] (std::initializer_list<Type> types) { return std::find (types.begin(), types.end(), type) != types.end(); };

        if (type == Type::subgraph ? ! node.inputs.empty() && ! node.inputs.front()->acceptsMidi
                                   : isOneOf ({ Type::filter, Type::shaper, Type::delay, Type::feedback, Type::math, Type::range, Type::arpeggiator }))
            return "what comes in goes straight out";
        if (type == Type::envelope)
            return "it's all the way up while a key is down, and nothing else";
        return isOneOf ({ Type::midiIn, Type::audioToMidi }) ? "it plays no notes" : "it's silent";
    }
}

void NodeComponent::setOff (bool shouldBeOff)
{
    if (! hasSwitch())
        return;
    node.off = shouldBeOff;
    showSwitch();
}

void NodeComponent::showSwitch()
{
    const bool isOff = hasSwitch() && node.off.load();
    switchButton.setTooltip (isOff ? "Turn it on again" : "Turn it off: " + whatOffIs (node));
    if (std::exchange (shownOff, isOff) != isOff)
        repaint();
    updateFading();
}

void NodeComponent::updateFading()
{
    // By alpha rather than visibility, which nodes change themselves (a mode
    // switch showing other controls): an invisible control stays invisible,
    // and a visible one is just not drawn, or faintly.
    for (auto* child : getChildren())
        if (child != &overviewCover)
            child->setAlpha (overview ? 0.0f : shownOff && child != &deleteButton && child != &switchButton ? offAlpha : 1.0f);
}

void NodeComponent::SwitchButton::paintButton (juce::Graphics& g, bool isMouseOver, bool)
{
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const bool isOn = ! owner.shownOff;

    // On, it's in the node's colour, if that shows on its title bar and isn't
    // a grey that would look as if it were off.
    const auto category = skin.categoryColourFor (owner.node.displayName);
    const auto behind = skin.style.nodeTitle == gallium::skin::TitleStyle::gradient ? c.nodeTitle.interpolatedWith (category, juce::jmin (1.0f, skin.shape.titleTint * 2.5f))
                      : skin.style.nodeTitle == gallium::skin::TitleStyle::fill     ? category : c.nodeTitle;
    const auto colour = ! isOn ? c.nodeTitleText.withMultipliedAlpha (isMouseOver ? 0.85f : 0.55f)
                      : gallium::skin::contrast (category, behind) < 2.0f || category.getSaturation() < 0.25f ? c.nodeTitleText : category;
    const auto centre = getLocalBounds().toFloat().getCentre();
    if (isOn || isMouseOver)
    {
        g.setColour (colour.withMultipliedAlpha (isMouseOver ? 0.34f : 0.16f));
        g.fillEllipse (juce::Rectangle<float> (17.0f, 17.0f).withCentre (centre));
    }
    juce::Path sign;
    sign.addCentredArc (centre.x, centre.y + 0.5f, 4.7f, 4.7f, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
    sign.startNewSubPath (centre.x, centre.y - 5.4f);
    sign.lineTo (centre.x, centre.y - 0.4f);
    g.setColour (colour);
    g.strokePath (sign, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void NodeComponent::OverviewCover::pass (const juce::MouseEvent& e, void (NodeComponent::*handler) (const juce::MouseEvent&))
{
    (node.*handler) (e.getEventRelativeTo (&node));
}

void NodeComponent::setOverview (bool shouldBeOverview, float zoom)
{
    if (shouldBeOverview == overview && (! overview || juce::approximatelyEqual (zoom, overviewZoom)))
        return;

    const bool changed = shouldBeOverview != overview;
    overview = shouldBeOverview;
    overviewZoom = juce::jmax (0.05f, zoom);

    if (changed)
    {
        updateFading();
        overviewCover.setBounds (getLocalBounds());
        overviewCover.setVisible (overview);
        repaint(); // a change of zoom alone redraws the whole canvas anyway
    }
}

bool NodeComponent::isHiddenInOverview (const juce::Component& c)
{
    const auto* nodeComponent = c.findParentComponentOfClass<NodeComponent>();
    return nodeComponent != nullptr && nodeComponent->overview;
}

void NodeComponent::paintOverview (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    const auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.nodeCorner, (float) titleHeight);
    const float px = 1.0f / overviewZoom; // one pixel on screen, in this node's units
    const auto category = skin.categoryColourFor (node.displayName);

    juce::Path body;
    body.addRoundedRectangle (bounds, corner);
    const auto fill = shownOff ? c.nodeBody : c.nodeBody.interpolatedWith (category, 0.22f);
    gallium::skin::fillShaded (g, body, bounds, fill, skin.shape.lighting * 0.5f);
    g.setColour (selected ? c.selection : category.withMultipliedAlpha (shownOff ? 0.3f : 0.8f));
    g.drawRoundedRectangle (bounds.reduced (1.5f * px), corner, (selected ? 3.0f : 2.0f) * px);

    g.setColour (shownOff ? c.textDim : gallium::skin::contrast (c.nodeTitleText, fill) < 2.5f ? c.text : c.nodeTitleText);
    drawOverviewTitle (g, bounds.reduced ((isOverviewTextProse() ? 7.0f : 4.0f) * px, 1.5f * px));

    // The ports, unlabelled, so cables still meet something.
    for (int i = 0; i < (int) node.inputs.size(); ++i)
    {
        if (! isInputShown (i))
            continue;
        const auto& in = *node.inputs[(size_t) i];
        const auto mode = in.mode.load();
        drawOverviewPort (g, portDotBounds (true, i), in.acceptsMidi ? c.portMidi : c.portIn,
                          in.acceptsMidi ? mode == gallium::InputSourceMode::connection : mode != gallium::InputSourceMode::constant,
                          in.acceptsMidi);
    }
    for (int i = 0; i < getVisibleOutputCount(); ++i)
    {
        const bool isMidi = node.outputs[(size_t) i]->kind.load() == gallium::SignalKind::midi;
        drawOverviewPort (g, portDotBounds (false, i), isMidi ? c.portMidi : c.portOut, true, isMidi);
    }
}

void NodeComponent::drawOverviewTitle (juce::Graphics& g, juce::Rectangle<float> area)
{
    const bool prose = isOverviewTextProse();
    if (const auto title = getOverviewText(); overviewTitle.empty() || title != overviewTitleText)
    {
        overviewTitleText = title;
        overviewTitle.clear();
        const juce::Font font (juce::FontOptions (overviewTextSize, prose ? juce::Font::plain : juce::Font::bold));
        for (const auto& text : juce::StringArray::fromTokens (title, " \n", ""))
        {
            if (text.isEmpty())
                continue; // between paragraphs
            TitleWord word;
            word.glyphs.addLineOfText (font, text, 0.0f, 0.0f);
            word.width = juce::GlyphArrangement::getStringWidth (font, text);
            overviewTitle.push_back (std::move (word));
        }
    }

    // 15 px tall on screen (12 for prose), or smaller so the longest word
    // fits and the lines do; left out when that would be too small to read
    // anyway, except that prose is cut short.
    const float px = 1.0f / overviewZoom;
    const float space = overviewTextSize * 0.28f, lineHeight = overviewTextSize * 1.15f;
    float widest = 1.0f;
    for (const auto& word : overviewTitle)
        widest = juce::jmax (widest, word.width);
    const float smallest = 7.0f * px / overviewTextSize;
    float scale = juce::jmin ((prose ? 12.0f : 15.0f) * px / overviewTextSize, area.getWidth() / widest);

    std::vector<float> lineWidths;
    std::vector<size_t> lineOf (overviewTitle.size());
    for (; scale >= smallest; scale *= 0.88f)
    {
        lineWidths.clear();
        for (size_t i = 0; i < overviewTitle.size(); ++i)
        {
            const float width = overviewTitle[i].width;
            if (! lineWidths.empty() && (lineWidths.back() + space + width) * scale <= area.getWidth())
                lineWidths.back() += space + width;
            else
                lineWidths.push_back (width);
            lineOf[i] = lineWidths.size() - 1;
        }
        if ((float) lineWidths.size() * lineHeight * scale <= area.getHeight())
            break;
        if (prose && scale * 0.88f < smallest)
            break; // as many lines as there's room for
    }
    if (scale < smallest)
        return;

    const auto lines = juce::jmin (lineWidths.size(), (size_t) juce::jmax (0, (int) (area.getHeight() / (lineHeight * scale))));
    const float top = area.getCentreY() - (float) lines * lineHeight * scale * 0.5f;
    float x = 0.0f;
    for (size_t i = 0; i < overviewTitle.size() && lineOf[i] < lines; ++i)
    {
        if (i == 0 || lineOf[i] != lineOf[i - 1])
            x = prose ? area.getX() : area.getCentreX() - lineWidths[lineOf[i]] * scale * 0.5f;
        const float baseline = top + ((float) lineOf[i] * lineHeight + overviewTextSize * 0.88f) * scale;
        overviewTitle[i].glyphs.draw (g, juce::AffineTransform::scale (scale).translated (x, baseline));
        x += (overviewTitle[i].width + space) * scale;
    }
}

void NodeComponent::drawOverviewPort (juce::Graphics& g, juce::Rectangle<float> dot, juce::Colour colour, bool driven, bool midi) const
{
    if (dot.getWidth() * overviewZoom >= 3.0f)
    {
        if (midi)
            gallium::skin::drawMidiSocket (g, dot, colour, driven);
        else
            gallium::skin::drawPortDot (g, dot, colour, driven);
        return;
    }

    g.setColour (driven ? colour : colour.withMultipliedAlpha (0.5f));
    g.fillRect (dot.reduced (dot.getWidth() * 0.1f));
}

void NodeComponent::paint (juce::Graphics& g)
{
    if (overview)
    {
        paintOverview (g);
        return;
    }

    const auto& skin = gallium::skin::get();
    const auto& c = skin.colours;
    auto bounds = getLocalBounds().toFloat();
    const float corner = juce::jmin (skin.shape.nodeCorner, (float) titleHeight);

    juce::Path body;
    body.addRoundedRectangle (bounds, corner);
    gallium::skin::fillShaded (g, body, bounds, c.nodeBody, skin.shape.lighting * 0.5f);

    // Title bar: rounded at the top like the node, square where it meets the body.
    auto titleArea = bounds.removeFromTop ((float) titleHeight);
    juce::Path title;
    title.addRoundedRectangle (titleArea.getX(), titleArea.getY(), titleArea.getWidth(), titleArea.getHeight(),
                               corner, corner, true, true, false, false);

    const auto category = shownOff ? c.nodeBorder : skin.categoryColourFor (node.displayName); // off, it's none of them
    const auto titleStyle = skin.style.nodeTitle;
    const auto titleColour = titleStyle == gallium::skin::TitleStyle::fill
                                 ? c.nodeTitle.interpolatedWith (category, juce::jmax (0.35f, skin.shape.titleTint))
                                 : c.nodeTitle;
    gallium::skin::fillShaded (g, title, titleArea, titleColour, skin.shape.lighting);

    float titleIndent = hasSwitch() ? 17.0f : 0.0f; // room for its switch, or a stripe or dot, before the title text

    if (titleStyle == gallium::skin::TitleStyle::gradient)
    {
        // The category colour strongest at the left, fading out across the bar.
        g.saveState();
        g.reduceClipRegion (title);
        g.setGradientFill (juce::ColourGradient (category.withMultipliedAlpha (juce::jmin (1.0f, skin.shape.titleTint * 2.5f)), titleArea.getX(), 0.0f,
                                                 category.withAlpha (0.0f), titleArea.getRight(), 0.0f, false));
        g.fillRect (titleArea);
        g.restoreState();
    }
    else if (titleStyle == gallium::skin::TitleStyle::stripe)
    {
        g.saveState();
        g.reduceClipRegion (title);
        g.setColour (category);
        g.fillRect (titleArea.withWidth (5.0f));
        g.restoreState();
        titleIndent += 3.0f;
    }
    else if (titleStyle == gallium::skin::TitleStyle::dot && ! hasSwitch()) // or the switch is that
    {
        const float d = 8.0f;
        const auto dot = juce::Rectangle<float> (d, d).withCentre ({ titleArea.getX() + 10.0f + d * 0.5f, titleArea.getCentreY() });
        g.setColour (category.withMultipliedAlpha (0.3f));
        g.fillEllipse (dot.expanded (2.0f));
        g.setColour (category);
        g.fillEllipse (dot);
        titleIndent = d + 6.0f;
    }

    if (skin.style.nodeTitle == gallium::skin::TitleStyle::line)
    {
        // The category colour along the top edge, fading down into the title.
        g.saveState();
        g.reduceClipRegion (title);
        g.setGradientFill (juce::ColourGradient (category.withMultipliedAlpha (skin.shape.titleTint), 0.0f, titleArea.getY(),
                                                 category.withAlpha (0.0f), 0.0f, titleArea.getBottom(), false));
        g.fillRect (titleArea);
        g.setColour (category);
        g.fillRect (titleArea.withHeight (2.0f));
        g.restoreState();
    }

    g.setColour (c.shadow.withMultipliedAlpha (0.3f));
    g.drawHorizontalLine ((int) titleArea.getBottom() - 1, titleArea.getX(), titleArea.getRight());

    g.setColour (c.nodeTitleText.withMultipliedAlpha (shownOff ? 0.55f : 1.0f));
    g.setFont (juce::Font (14.5f, juce::Font::bold));
    auto titleTextArea = titleArea.reduced (10.0f, 0.0f).withTrimmedLeft (titleIndent);
    titleTextArea.removeFromRight ((float) deleteButtonSize + (float) deleteButtonMargin);
    g.drawText (getTitleText(), titleTextArea, juce::Justification::centredLeft);

    g.setFont (juce::Font (12.5f));
    if (shownOff)
        g.beginTransparencyLayer (offAlpha);

    auto midiName = c.portMidi.interpolatedWith (c.textSecondary, 0.35f);
    if (gallium::skin::contrast (midiName, c.nodeBody) < 2.0f)
        midiName = c.textSecondary;

    // While a cable is being dragged, ports it can't plug into fade back,
    // and MIDI sockets that can take a MIDI cable glow.
    const auto fits = [this] (bool isMidi) { return dragKind == DragKind::none || isMidi == (dragKind == DragKind::midi); };
    const auto glow = [&g, &c] (juce::Rectangle<float> dot)
    {
        g.setColour (c.portMidi.withMultipliedAlpha (0.35f));
        g.fillEllipse (dot.expanded (7.0f));
    };

    for (int i = 0; i < (int) node.inputs.size(); ++i)
    {
        if (! isInputShown (i))
            continue;
        auto& in = *node.inputs[(size_t) i];
        const auto dot = portDotBounds (true, i);
        const float alpha = fits (in.acceptsMidi) ? 1.0f : 0.25f;
        const auto* armedMacro = armedMacroFor (i);
        if (armedMacro != nullptr)
            drawMacroTarget (g, dot, *armedMacro);

        if (in.acceptsMidi)
        {
            if (dragKind == DragKind::midi)
                glow (dot);
            gallium::skin::drawMidiSocket (g, dot, c.portMidi.withMultipliedAlpha (alpha), in.mode.load() == gallium::InputSourceMode::connection);
            g.setColour (midiName.withMultipliedAlpha (alpha));
        }
        else
        {
            const auto* macro = in.mode.load() == gallium::InputSourceMode::macro ? in.macroSource.load() : nullptr;
            gallium::skin::drawPortDot (g, dot, (macro != nullptr ? macro->colour : c.portIn).withMultipliedAlpha (alpha),
                                        in.mode.load() != gallium::InputSourceMode::constant);
            g.setColour ((armedMacro != nullptr ? armedMacro->colour : isInUse (i) ? c.textSecondary : c.textDim).withMultipliedAlpha (alpha));
        }
        auto name = portLabelBounds (true, i);
        if (const auto mark = getInputMark (i); ! mark.isTransparent())
        {
            const juce::Graphics::ScopedSaveState state (g);
            g.setColour (mark.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (name.removeFromLeft (4.0f).withSizeKeepingCentre (4.0f, 10.0f), 2.0f);
            name.removeFromLeft (5.0f);
        }
        g.drawText (getInputName (i), name, juce::Justification::centredLeft);
    }

    g.setColour (c.textSecondary);
    for (const auto& [line, name] : lineNames)
        g.drawText (name, line, juce::Justification::centredLeft);

    for (int i = 0; i < getVisibleOutputCount(); ++i)
    {
        const auto& out = *node.outputs[(size_t) i];
        const bool isMidi = out.kind.load() == gallium::SignalKind::midi;
        const float alpha = fits (isMidi) ? 1.0f : 0.25f;

        if (isMidi)
        {
            gallium::skin::drawMidiSocket (g, portDotBounds (false, i), c.portMidi.withMultipliedAlpha (alpha), true);
            g.setColour (midiName.withMultipliedAlpha (alpha));
        }
        else
        {
            gallium::skin::drawPortDot (g, portDotBounds (false, i), c.portOut.withMultipliedAlpha (alpha), true);
            g.setColour (c.textSecondary.withMultipliedAlpha (alpha));
        }
        g.drawText (out.name, portLabelBounds (false, i), juce::Justification::centredRight);
    }
    if (shownOff)
        g.endTransparencyLayer();

    if (selected)
    {
        g.setColour (c.selection.withMultipliedAlpha (0.25f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), corner, 3.0f);
        g.setColour (c.selection);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), corner, 1.5f);
    }
    else if (titleStyle == gallium::skin::TitleStyle::outline)
    {
        // The whole outline in the category colour.
        const float w = juce::jmax (1.5f, skin.shape.nodeBorder);
        g.setColour (category);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (w * 0.5f), corner, w);
    }
    else if (skin.shape.nodeBorder > 0.0f)
    {
        g.setColour (c.nodeBorder);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (skin.shape.nodeBorder * 0.5f), corner, skin.shape.nodeBorder);
    }
}

bool NodeComponent::isInUse (int inputIndex) const
{
    const auto* slider = sliderFor (inputIndex);
    return slider == nullptr || ! slider->isOverridden();
}

juce::Rectangle<float> NodeComponent::portDotBounds (bool isInput, int portIndex) const
{
    const auto line = (isInput ? getInputLine (portIndex) : getOutputLine (portIndex)).toFloat();
    return juce::Rectangle<float> (portDotSize, portDotSize).withCentre ({ isInput ? 8.0f : (float) getWidth() - 8.0f, line.getCentreY() });
}

juce::Rectangle<float> NodeComponent::portLabelBounds (bool isInput, int portIndex) const
{
    const auto line = (isInput ? getInputLine (portIndex) : getOutputLine (portIndex)).toFloat();
    const float labelWidth = (float) getWidth() * 0.62f;
    return line.withX (isInput ? 16.0f : (float) getWidth() - 16.0f - labelWidth).withWidth (labelWidth);
}

juce::Point<float> NodeComponent::getInputPortCenter (int index) const
{
    return portDotBounds (true, index).getCentre();
}

juce::Point<float> NodeComponent::getOutputPortCenter (int index) const
{
    return portDotBounds (false, index).getCentre();
}

int NodeComponent::getInputPortIndexAt (juce::Point<float> localPos) const
{
    // Via getInputPortCenter() (virtual), not portDotBounds() directly, so
    // inputs a subclass draws in its own content are grabbable too.
    for (int i = 0; i < (int) node.inputs.size(); ++i)
        if (isInputConnectable (i) && getInputPortCenter (i).getDistanceFrom (localPos) <= 8.0f)
            return i;
    return -1;
}

int NodeComponent::getInputAt (juce::Point<float> localPos) const
{
    if (const int socket = getInputPortIndexAt (localPos); socket >= 0)
        return socket;

    // Beside each socket, in its row (after a swatch, for a Subgraph's
    // knobs). Zoomed far out, the names aren't there.
    for (int i = 0; i < (int) node.inputs.size() && ! overview; ++i)
    {
        if (! isInputConnectable (i))
            continue;
        const auto socket = getInputPortCenter (i);
        const float nameWidth = juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (12.5f)), getInputName (i));
        const float height = (float) getInputLine (i).getHeight();
        if (juce::Rectangle<float> (socket.x, socket.y - height * 0.5f, nameWidth + 20.0f, height).contains (localPos))
            return i;
    }
    return -1;
}

void NodeComponent::setUpDoubleClicks()
{
    static std::map<gallium::NodeType, std::vector<float>> defaults; // message thread only, like every component
    const auto type = gallium::identifyNodeType (node);
    auto it = defaults.find (type);
    if (it == defaults.end())
    {
        std::vector<float> values;
        if (const auto fresh = type == gallium::NodeType::subgraph ? nullptr : gallium::createNode (type, "default"))
            for (auto& in : fresh->inputs)
                values.push_back (in->constantValue.load());
        it = defaults.emplace (type, std::move (values)).first;
    }

    for (int i = 0; i < juce::jmin ((int) it->second.size(), (int) node.inputs.size()); ++i)
        if (auto* slider = sliderFor (i); slider != nullptr && ! slider->isDoubleClickReturnEnabled())
            slider->setDoubleClickReturnValue (true, (double) it->second[(size_t) i]);
}

MacroLinkableSlider* NodeComponent::sliderFor (int inputIndex) const
{
    for (auto* child : getChildren())
        if (auto* slider = dynamic_cast<MacroLinkableSlider*> (child); slider != nullptr && slider->controls (*node.inputs[(size_t) inputIndex]))
            return slider;
    return nullptr;
}

juce::Component* NodeComponent::getKnob (int inputIndex) const
{
    if (auto* slider = sliderFor (inputIndex))
        return slider->canBeMoved() ? slider : nullptr;
    if (dynamic_cast<const gallium::MathNode*> (&node) == nullptr)
        for (auto* child : getChildren())
            if (auto* number = dynamic_cast<PortNumberBox*> (child); number != nullptr && number->controls (*node.inputs[(size_t) inputIndex]))
                return number;
    return nullptr;
}

int NodeComponent::getKnobAt (juce::Point<float> localPos) const
{
    for (int i = 0; i < (int) node.inputs.size(); ++i)
        if (const auto* knob = getKnob (i); knob != nullptr && knob->isVisible() && knob->getBounds().toFloat().contains (localPos))
            return i;
    return -1;
}

bool NodeComponent::canTakeMacro (int inputIndex) const
{
    if (! macrolinks::canLink (*node.inputs[(size_t) inputIndex]) || dynamic_cast<const gallium::AudioOutputNode*> (&node) != nullptr) // a still value in a speaker is only a thump
        return false;
    const auto* slider = sliderFor (inputIndex);
    return slider == nullptr || slider->canTakeMacro();
}

bool NodeComponent::hasPortMenu (int inputIndex) const
{
    const auto& port = *node.inputs[(size_t) inputIndex];
    return canTakeMacro (inputIndex) || (port.mode.load() == gallium::InputSourceMode::connection && ! port.acceptsMidi);
}

macrolinks::Target NodeComponent::getMacroTarget (int inputIndex)
{
    const auto socket = juce::Rectangle<float> (portDotSize, portDotSize).withCentre (getInputPortCenter (inputIndex)).toNearestInt();
    if (auto* slider = sliderFor (inputIndex))
        return slider->getMacroTarget (*this, socket);

    auto& port = *node.inputs[(size_t) inputIndex];
    for (auto* child : getChildren())
        if (auto* number = dynamic_cast<PortNumberBox*> (child); number != nullptr && number->controls (port))
            return number->getMacroTarget();
    return { *this, socket, port, macrolinks::rangeAround (port) };
}

const gallium::Macro* NodeComponent::armedMacroFor (int inputIndex) const
{
    const auto* macro = canvasLinks != nullptr && ! overview ? canvasLinks->getArmedMacro() : nullptr;
    return macro != nullptr && canTakeMacro (inputIndex) ? macro : nullptr;
}

void NodeComponent::drawMacroTarget (juce::Graphics& g, juce::Rectangle<float> dot, const gallium::Macro& macro)
{
    g.setColour (macro.colour.withMultipliedAlpha (0.35f));
    g.fillEllipse (dot.expanded (2.75f));
    g.setColour (macro.colour);
    g.drawEllipse (dot.expanded (2.75f), 1.5f);
}

void NodeComponent::setDragKind (DragKind kind)
{
    if (kind == dragKind)
        return;
    dragKind = kind;
    repaint();
}

bool NodeComponent::hasPortFor (DragKind kind, bool wantInput) const
{
    const bool wantMidi = kind == DragKind::midi;
    if (wantInput)
    {
        for (int i = 0; i < (int) node.inputs.size(); ++i)
            if (isInputConnectable (i) && node.inputs[(size_t) i]->acceptsMidi == wantMidi)
                return true;
        return false;
    }
    for (int i = 0; i < getVisibleOutputCount(); ++i)
        if ((node.outputs[(size_t) i]->kind.load() == gallium::SignalKind::midi) == wantMidi)
            return true;
    return false;
}

int NodeComponent::getOutputPortIndexAt (juce::Point<float> localPos) const
{
    for (int i = 0; i < getVisibleOutputCount(); ++i)
        if (portDotBounds (false, i).expanded (4.0f).contains (localPos))
            return i;
    return -1;
}

int NodeComponent::getOutputAt (juce::Point<float> localPos) const
{
    if (const int socket = getOutputPortIndexAt (localPos); socket >= 0)
        return socket;

    for (int i = 0; i < getVisibleOutputCount() && ! overview; ++i)
    {
        const auto socket = getOutputPortCenter (i);
        const float nameWidth = juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (12.5f)), node.outputs[(size_t) i]->name);
        if (juce::Rectangle<float> (socket.x - nameWidth - 20.0f, socket.y - rowHeight * 0.5f, nameWidth + 20.0f, rowHeight).contains (localPos))
            return i;
    }
    return -1;
}

void NodeComponent::drawSocket (juce::Graphics& g, int inputIndex) const
{
    const auto& c = gallium::skin::get().colours;
    const auto dot = juce::Rectangle<float> (portDotSize, portDotSize).withCentre (getInputPortCenter (inputIndex));
    const bool wired = node.inputs[(size_t) inputIndex]->mode.load() != gallium::InputSourceMode::constant;
    if (overview)
    {
        drawOverviewPort (g, dot, c.portIn, wired);
        return;
    }
    if (dragKind == DragKind::signal)
    {
        g.setColour (c.portIn.withMultipliedAlpha (0.35f));
        g.fillEllipse (dot.expanded (7.0f));
    }
    gallium::skin::drawPortDot (g, dot, c.portIn.withMultipliedAlpha (dragKind == DragKind::midi ? 0.25f : 1.0f), wired);
}

juce::Point<float> NodeComponent::localToCanvas (juce::Point<float> localPos) const
{
    if (auto* parent = getParentComponent())
        return parent->getLocalPoint (this, localPos);
    return localPos;
}

void NodeComponent::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus(); // see the constructor's own comment on why this matters for Ctrl+C/Ctrl+V

    const int outIdx = getOutputPortIndexAt (e.position);
    const int inIdx = outIdx < 0 ? getInputPortIndexAt (e.position) : -1;

    if (e.mods.isPopupMenu())
    {
        if (const int output = getOutputAt (e.position); output >= 0)
        {
            if (listener != nullptr)
                listener->outputMenuRequested (*this, output);
        }
        else if (const int input = getInputAt (e.position); input >= 0 && hasPortMenu (input))
            showPortContextMenu (input);
        else if (listener != nullptr)
            listener->nodeMenuRequested (*this);
        return;
    }

    // A lit Link button: the click puts this input under that macro.
    if (const int input = outIdx < 0 ? getInputAt (e.position) : -1; input >= 0 && armedMacroFor (input) != nullptr)
    {
        justLinkedInput = input;
        macrolinks::link (*node.inputs[(size_t) input], *canvasLinks->getArmedMacro(), getMacroTarget (input).range);
        canvasLinks->setArmedMacro (nullptr);
        repaint();
        return;
    }

    if (outIdx >= 0 || inIdx >= 0)
    {
        isDraggingPort = true;
        portDownPos = e.position;
        portDownInput = outIdx < 0 ? inIdx : -1;
        if (listener != nullptr)
            listener->portDragStarted (*this, outIdx >= 0, outIdx >= 0 ? outIdx : inIdx, localToCanvas (e.position));
        return;
    }

    isDraggingPort = false;
    toFront (false);

    if (listener == nullptr)
        return;

    if (e.mods.isCommandDown())
    {
        listener->toggleNodeSelected (*this);
        return; // a ctrl/cmd-click only ever changes selection -- never also starts a drag
    }

    // Clicking a node that isn't already selected replaces the whole
    // selection with just this one, matching how most similar apps treat
    // a plain click. Clicking one that's *already* selected -- including
    // as part of a multi-selection -- deliberately leaves the selection
    // untouched, so the drag below moves the whole group rather than
    // collapsing it down to just the node under the cursor.
    if (! listener->isNodeSelected (*this))
        listener->selectOnlyNode (*this);

    dragStartCanvasPos = localToCanvas (e.position);
    isDraggingNodes = true;
    listener->groupDragStarted();
}

void NodeComponent::showPortContextMenu (int inputPortIndex)
{
    if (canvasLinks != nullptr && juce::isPositiveAndBelow (inputPortIndex, (int) node.inputs.size()) && hasPortMenu (inputPortIndex))
        macrolinks::showMenu (getMacroTarget (inputPortIndex), *canvasLinks);
}

void NodeComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (justLinkedInput >= 0)
        return;

    if (isDraggingPort)
    {
        if (listener != nullptr)
            listener->portDragged (localToCanvas (e.position));
        return;
    }

    // A press that only closed a menu never got to mouseDown(), but moving
    // the mouse afterwards still arrives here: nothing is being dragged.
    if (! isDraggingNodes || listener == nullptr)
        return;

    // Deliberately the *total* delta from where this gesture began
    // (dragStartCanvasPos, fixed at mouseDown and never updated again),
    // not an incremental one accumulated call to call -- localToCanvas()
    // always reflects the mouse's current absolute canvas position
    // regardless of how far this component (and everything else selected)
    // has already moved during the drag, and NodeGraphCanvas::
    // groupDragged() itself always recomputes every selected node's
    // position as (its own snapshot position + this delta), not by
    // nudging from wherever it last was -- so this stays correct however
    // many mouseDrag calls land during one continuous gesture.
    listener->groupDragged (localToCanvas (e.position) - dragStartCanvasPos);

    // Moving this component only auto-invalidates its own old/new bounding
    // rectangle. The cables NodeGraphCanvas draws between nodes usually
    // extend well outside both of those (they run through the space
    // *between* two nodes, not within either one's box), so without this,
    // a cable's stale path lingers on screen until something else forces a
    // full canvas repaint -- zooming or panning, which is exactly the
    // "only fixes itself if you zoom or drag the scene" symptom this
    // addresses.
    if (auto* parent = getParentComponent())
        parent->repaint();
}

void NodeComponent::mouseUp (const juce::MouseEvent& e)
{
    isDraggingNodes = false;

    if (const int input = std::exchange (justLinkedInput, -1); input >= 0)
    {
        if (const auto target = getMacroTarget (input); target.opensRangeBox)
            macrolinks::showRangeBox (target);
        return;
    }

    if (isDraggingPort)
    {
        isDraggingPort = false;

        // A click (no drag) on an empty MIDI socket: offer to connect it.
        // Checked before portDragEnded(), which may change what's connected.
        const bool clickedEmptyMidiSocket = juce::isPositiveAndBelow (portDownInput, (int) node.inputs.size())
                                            && node.inputs[(size_t) portDownInput]->acceptsMidi
                                            && node.inputs[(size_t) portDownInput]->mode.load() != gallium::InputSourceMode::connection
                                            && e.position.getDistanceFrom (portDownPos) < 4.0f;

        if (listener != nullptr)
            listener->portDragEnded (localToCanvas (e.position));

        if (clickedEmptyMidiSocket && listener != nullptr)
            listener->midiSocketClicked (*this, portDownInput);
        portDownInput = -1;
    }
}

void NodeComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (auto* parent = getParentComponent())
        parent->mouseWheelMove (e.getEventRelativeTo (parent), wheel);
}

} // namespace gallium::editor
