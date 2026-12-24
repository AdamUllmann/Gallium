#pragma once

#include <JuceHeader.h>

namespace gallium::editor
{

/*
    Where to open a popup menu, so it's drawn at the interface size
    (Settings > Appearance) -- and never at the canvas's zoom.

    JUCE draws a menu at the scale of the component it's attached to. A
    component on the canvas is scaled by the zoom as well, so menus opened
    from there are attached instead to the editor's scaled root (the
    component marked with the "interfaceScaleRoot" property, which
    GalliumAudioProcessorEditor scales) and placed at a screen position.
    Every menu Gallium opens itself uses one of these.
*/

/** The component the editor scales to the interface size, above `from`; nullptr outside an editor. */
inline juce::Component* interfaceScaleRoot (juce::Component& from)
{
    for (auto* c = &from; c != nullptr; c = c->getParentComponent())
        if (c->getProperties().contains ("interfaceScaleRoot"))
            return c;
    return nullptr;
}

/** A menu at a point on the screen, at the interface size. */
inline juce::PopupMenu::Options menuAt (juce::Component& from, juce::Point<int> screenPosition)
{
    auto options = juce::PopupMenu::Options();
    if (auto* root = interfaceScaleRoot (from))
        options = options.withTargetComponent (root);
    return options.withTargetScreenArea ({ screenPosition.x, screenPosition.y, 1, 1 });
}

/** A menu at the mouse, at the interface size. */
inline juce::PopupMenu::Options menuAtMouse (juce::Component& from)
{
    return menuAt (from, juce::Desktop::getMousePosition());
}

/** A dot of colour to go beside a menu item. */
inline std::unique_ptr<juce::Drawable> menuDot (juce::Colour colour)
{
    auto dot = std::make_unique<juce::DrawablePath>();
    juce::Path p;
    p.addEllipse (0.0f, 0.0f, 8.0f, 8.0f);
    dot->setPath (p);
    dot->setFill (colour);
    return dot;
}

} // namespace gallium::editor
