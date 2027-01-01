#pragma once

#include "NodeGraph.h"
#include "NodeTypes.h"

/*
    Where nodes sit on the canvas when nobody has put them there: in a patch
    that arrives as text, which has no positions (see GraphText.h).
*/
namespace gallium
{

/** How wide a node is, unless it's been made another size: standardNodeWidth if
    it has settings, so that nodes line up in columns. */
constexpr float standardNodeWidth = 240.0f;
float widthOf (NodeType type) noexcept;

/** Makes room in a graph's JSON from before 0.1.5, whose nodes were narrower: its
    columns go apart as far as it takes for nothing to be over what it was
    beside. Everything keeps its height, its order from left to right and its
    voice box, so it sounds the same. Nothing changes where there's room. */
void makeRoomForWidths (const juce::var& graph);

/** How big a node is drawn: exactly, if the editor has drawn it, and about, if it hasn't. */
juce::Rectangle<float> roughBounds (const Node& node);

/** Gives every node of `edited` that `before` also has (same id, same type)
    the place and size it had there, and every voice box its frame. New nodes
    go beside what they're wired to, clear of the others. If nothing is the
    same, `edited` keeps the layout it has. */
void arrangeAsBefore (NodeGraph& edited, const NodeGraph& before);

/** Puts `fresh` straight after `source`: to its right, moving what's there
    further right if there isn't room. It's in no voice box but, with
    `perNote` (it's played by notes, as `source` is), the one `source` is in. */
void placeAfter (NodeGraph& graph, Node& fresh, const Node& source, bool perNote);

/** Puts `chain`, new nodes that each feed the next and the last of them
    `target`, to the left of it, at the nearest height where they're clear of
    nodes and cables. What feeds the first of them, `source` (or nullptr), goes
    further left if it's in the way. With `inBox` they're in the voice box that
    `target` is in; otherwise they're in none. Everything else stays where it is. */
void placeBefore (NodeGraph& graph, const std::vector<Node*>& chain, const Node& target, const Node* source, bool inBox);

/** Puts `fresh` under everything else, at `x`: out of the way of nodes and cables. */
void placeUnder (NodeGraph& graph, Node& fresh, float x);

/** For text that says which nodes a voice box holds ("nodes", as the text
    view writes it): draws each frame round exactly those, moving anything
    else out from under it. A box that already holds them is left alone. */
void fitVoiceBoxes (NodeGraph& graph, const juce::var& text);

/** Moves a graph that isn't all on the canvas (see CanvasGeometry.h) to the
    middle of it. The view can show nodes out there, but not their cables. */
void keepOnCanvas (NodeGraph& graph);

} // namespace gallium
