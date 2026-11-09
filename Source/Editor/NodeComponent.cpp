#include "NodeComponent.h"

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

    deleteButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3c3c46));
    deleteButton.setTooltip ("Delete this node");
    deleteButton.onClick = [this]
    {
        if (listener != nullptr)
            listener->deleteNodeRequested (*this);
    };
    addAndMakeVisible (deleteButton);

    updateSize();
}

int NodeComponent::portAreaHeight() const
{
    const int rows = juce::jmax (getVisibleInputCount(), (int) node.outputs.size(), 1);
    return titleHeight + rowsTopMargin + rows * rowHeight + 8;
}

void NodeComponent::updateSize()
{
    if (node.editorWidth > 0.0f && node.editorHeight > 0.0f)
        setSize ((int) node.editorWidth, (int) node.editorHeight);
    else
        setSize (nodeWidth, portAreaHeight() + getExtraContentHeight());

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
    node.editorHeight = (float) juce::jmax (minCustomHeight, height);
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

    auto area = getLocalBounds();
    area.removeFromTop (portAreaHeight());
    layoutExtraContent (area);
}

void NodeComponent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colour (0xff2a2a32));
    g.fillRoundedRectangle (bounds, 8.0f);

    auto titleArea = bounds.removeFromTop ((float) titleHeight);
    g.setColour (juce::Colour (0xff3c3c46));
    g.fillRect (titleArea);

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (14.5f, juce::Font::bold));
    auto titleTextArea = titleArea.reduced (10.0f, 0.0f);
    titleTextArea.removeFromRight ((float) deleteButtonSize + (float) deleteButtonMargin);
    g.drawText (getTitleText(), titleTextArea, juce::Justification::centredLeft);

    g.setFont (juce::Font (12.5f));

    for (int i = 0; i < getVisibleInputCount(); ++i)
    {
        auto& in = *node.inputs[(size_t) i];
        const auto* macro = in.mode.load() == gallium::InputSourceMode::macro ? in.macroSource.load() : nullptr;

        g.setColour (macro != nullptr ? macro->colour : juce::Colour (0xffe0a030));
        g.fillEllipse (portDotBounds (true, i));
        g.setColour (juce::Colours::lightgrey);
        g.drawText (in.name, portLabelBounds (true, i), juce::Justification::centredLeft);
    }

    for (int i = 0; i < (int) node.outputs.size(); ++i)
    {
        g.setColour (juce::Colour (0xff4fa3e0));
        g.fillEllipse (portDotBounds (false, i));
        g.setColour (juce::Colours::lightgrey);
        g.drawText (node.outputs[(size_t) i]->name, portLabelBounds (false, i), juce::Justification::centredRight);
    }

    if (selected)
    {
        g.setColour (juce::Colour (0xff4fa3e0));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f, 2.0f);
    }
    else
    {
        g.setColour (juce::Colour (0xff50505c));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    }
}

juce::Rectangle<float> NodeComponent::portDotBounds (bool isInput, int rowIndex) const
{
    const float y = (float) titleHeight + (float) rowsTopMargin + (float) rowIndex * (float) rowHeight
                     + ((float) rowHeight - 8.0f) * 0.5f;
    const float x = isInput ? 4.0f : (float) getWidth() - 12.0f;
    return { x, y, 8.0f, 8.0f };
}

juce::Rectangle<float> NodeComponent::portLabelBounds (bool isInput, int rowIndex) const
{
    const float y = (float) titleHeight + (float) rowsTopMargin + (float) rowIndex * (float) rowHeight;
    const float labelWidth = (float) getWidth() * 0.62f;
    const float x = isInput ? 16.0f : (float) getWidth() - 16.0f - labelWidth;
    return { x, y, labelWidth, (float) rowHeight };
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
    for (int i = 0; i < juce::jmin (getConnectableInputCount(), (int) node.inputs.size()); ++i)
        if (getInputPortCenter (i).getDistanceFrom (localPos) <= 8.0f)
            return i;
    return -1;
}

int NodeComponent::getOutputPortIndexAt (juce::Point<float> localPos) const
{
    for (int i = 0; i < (int) node.outputs.size(); ++i)
        if (portDotBounds (false, i).expanded (4.0f).contains (localPos))
            return i;
    return -1;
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
        if (inIdx >= 0)
            showPortContextMenu (inIdx);
        return;
    }

    if (outIdx >= 0 || inIdx >= 0)
    {
        isDraggingPort = true;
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
    listener->groupDragStarted();
}

void NodeComponent::showPortContextMenu (int inputPortIndex)
{
    if (! juce::isPositiveAndBelow (inputPortIndex, (int) node.inputs.size()))
        return;

    auto& port = *node.inputs[(size_t) inputPortIndex];
    if (port.mode.load() != gallium::InputSourceMode::macro)
        return; // nothing to offer for a plain/connected/MIDI input right now

    juce::PopupMenu menu;
    menu.addItem (1, "Unassign from Macro");

    // SafePointer guards against this NodeComponent being destroyed (node
    // deleted, graph refreshed) while the async menu is still open -- see
    // NodeGraphEditor::showAddNodeMenu for the same pattern.
    menu.showMenuAsync (juce::PopupMenu::Options(),
        [safeThis = juce::Component::SafePointer<NodeComponent> (this), inputPortIndex] (int result)
        {
            if (safeThis == nullptr || result != 1)
                return;

            if (! juce::isPositiveAndBelow (inputPortIndex, (int) safeThis->node.inputs.size()))
                return;

            auto& p = *safeThis->node.inputs[(size_t) inputPortIndex];
            p.macroSource = nullptr;
            p.mode = gallium::InputSourceMode::constant;
            safeThis->repaint();
        });
}

void NodeComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (isDraggingPort)
    {
        if (listener != nullptr)
            listener->portDragged (localToCanvas (e.position));
        return;
    }

    if (listener == nullptr)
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
    juce::ignoreUnused (e);

    if (isDraggingPort)
    {
        isDraggingPort = false;
        if (listener != nullptr)
            listener->portDragEnded (localToCanvas (e.position));
    }
}

void NodeComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (auto* parent = getParentComponent())
        parent->mouseWheelMove (e.getEventRelativeTo (parent), wheel);
}

} // namespace gallium::editor
