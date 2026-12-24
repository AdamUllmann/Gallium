#include "NodeResizeGrip.h"
#include "Skin.h"

namespace gallium::editor
{

// ------------------------------------------------------------------------
// ResizeGrip
// ------------------------------------------------------------------------

void NodeResizeGrip::paint (juce::Graphics& g)
{
    g.setColour (gallium::skin::get().colours.textDim);
    const auto b = getLocalBounds().toFloat();

    // A triangle of dots, like the window's own resize corner.
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j <= i; ++j)
            g.fillEllipse (b.getRight() - 4.6f - (float) j * 4.0f, b.getBottom() - 4.6f - (float) (i - j) * 4.0f, 2.2f, 2.2f);
}

// The drag is measured in the node's own coordinates, which stay put while
// it resizes (this grip moves with its corner), so the corner follows the
// mouse whatever the canvas zoom and interface size.
void NodeResizeGrip::mouseDown (const juce::MouseEvent& e)
{
    if (auto* owner = getParentComponent())
    {
        dragStart = owner->getLocalPoint (nullptr, e.getScreenPosition());
        startWidth = owner->getWidth();
        startHeight = owner->getHeight();
        dragging = true;
    }
}

void NodeResizeGrip::mouseDrag (const juce::MouseEvent& e)
{
    auto* owner = getParentComponent();
    if (owner == nullptr || ! dragging)
        return;

    const auto delta = owner->getLocalPoint (nullptr, e.getScreenPosition()) - dragStart;

    if (onResize)
        onResize (startWidth + delta.x, startHeight + delta.y);
}

} // namespace gallium::editor
