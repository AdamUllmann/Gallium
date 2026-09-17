#pragma once

namespace gallium
{

/**
    Shared sizing for the coordinate space Node::editorPosition lives in.

    The node canvas backs itself with a single, large, fixed-size component
    (see editor::NodeGraphCanvas) whose position within its parent is always
    (0,0) -- deliberately never offset. That's not arbitrary: JUCE composes
    a transformed component's own bounds-position together with its
    transform, so a nonzero position bleeds straight into the transform math
    as an unwanted translation (this is, concretely, the bug that made every
    node invisible for a turn -- the canvas was previously positioned at
    (-worldSize/2, -worldSize/2) to "centre the world", which put every
    node roughly 25,000px off whatever was actually visible). Position
    (0,0) sidesteps the question of composition order entirely, since
    adding zero can't go wrong regardless of which way JUCE composes it.

    The consequence: since the canvas's own bounds must start at local
    (0,0) and can only extend in the positive direction, "world space" --
    everywhere a node can be placed or dragged to, and everywhere the pan
    origin can point -- is the square [0, canvasWorldExtent) in both axes,
    not a space centred on (0,0) the way you might naively expect.

    canvasWorldCenter is the point node positions and the default pan
    origin should be placed *near*, so a fresh patch has room to pan or
    drag in every direction, not just toward increasing x/y.
*/
constexpr float canvasWorldExtent = 50000.0f;
constexpr float canvasWorldCenter = canvasWorldExtent * 0.5f;

} // namespace gallium
