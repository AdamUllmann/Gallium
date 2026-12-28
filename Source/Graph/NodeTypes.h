#pragma once

#include "Node.h"

#include <memory>
#include <optional>

namespace gallium
{

/**
    Every node type Dawdle/Gallium supports. Adding a new node type means:
      1. Add it here.
      2. Add a case in nodeTypeToString(), nodeTypeToIdentifier(),
         nodeTypeFromIdentifier(), and createNode() (NodeTypes.cpp).
      3. Write the Nodes/YourNode.h/.cpp pair (see any existing node for the shape).
      4. Add a case in identifyNodeType() (NodeTypes.cpp) and, if it has any
         settable properties beyond its ports, its property (de)serialisation
         in GraphText.cpp.
      5. Add it to the `types` list in NodeGraphEditor.cpp's
         showAddNodeMenu() -- easy to miss, since everything through step 4
         works fine on its own (a hand-written or pasted text patch using
         the new type loads and runs correctly) right up until someone
         tries to add one from the canvas's own right-click menu and it
         simply isn't in the list. NodeComponentFactory.cpp is deliberately
         NOT in this checklist: nodes with nothing to configure need no
         entry there at all and fall through to its own generic
         title+ports component automatically (see AudioInputNode for the
         existing example).
*/
enum class NodeType
{
    oscillator,
    constant,
    audioOutput,
    audioInput,
    math,
    filter,
    shaper,
    range,
    delay,
    feedback,
    sampler,
    visualizer,
    random,
    envelope,
    midiIn,
    arpeggiator,
    audioToMidi,
    graphInput,
    graphOutput,
    comment,
    subgraph // never created by createNode() -- a Subgraph node needs a graph definition; see Graph/Project.h
};

/** What type a node is. */
NodeType identifyNodeType (const Node& node);

/** Human-readable name for UI display (e.g. "Audio Out", with a space). */
juce::String nodeTypeToString (NodeType type);

/**
    Identifier used in the text format (see Graph/GraphText.h) -- no spaces,
    e.g. "AudioOutput". Deliberately separate from nodeTypeToString(): the
    UI string is for reading, this one is for parsing/round-tripping.
*/
juce::String nodeTypeToIdentifier (NodeType type);

/** Case-insensitive reverse of nodeTypeToIdentifier(); also accepts nodeTypeToString()'s spaced form, since text pasted from elsewhere may use either. */
std::optional<NodeType> nodeTypeFromIdentifier (const juce::String& identifier);

/** Creates a fresh instance of `type` with the given graph-unique id. Returns nullptr for NodeType::subgraph, which can only be made from a graph definition (Project::createSubgraphNode()). */
std::shared_ptr<Node> createNode (NodeType type, const juce::String& id);

} // namespace gallium
