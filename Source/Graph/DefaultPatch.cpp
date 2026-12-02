#include "DefaultPatch.h"
#include "CanvasGeometry.h"
#include "NodeTypes.h"
#include "../Nodes/AudioOutputNode.h"
#include "../Nodes/MathNode.h"
#include "../Nodes/OscillatorNode.h"

namespace gallium
{

AudioOutputNode* resetGraphToDefaultPatch (NodeGraph& graph)
{
    graph.clear();

    // A starter synth that plays as soon as a key is pressed, and shows how
    // a patch hears MIDI: a MIDI In wired to an Oscillator and an Envelope,
    // multiplied together (the envelope is the volume), into Audio Out.
    // Silent until a note arrives. Laid out from the canvas's world centre
    // (not literal (0,0)) so a fresh patch has room to pan in every
    // direction -- see CanvasGeometry.h -- down and to the right of it,
    // where a fresh view opens.
    const float c = canvasWorldCenter;
    const auto place = [&graph] (NodeType type, const juce::String& id, float x, float y)
    {
        auto node = createNode (type, id);
        node->editorPosition = { x, y };
        graph.addNode (node);
        return node.get();
    };

    // EXPERIMENT: the Oscillator, Envelope and Multiply sit in a voice
    // box, so each note gets its own envelope (see NodeGraph::VoiceBox).
    auto* midiIn = place (NodeType::midiIn, "midi-in", c + 30.0f, c + 160.0f);
    auto* osc = place (NodeType::oscillator, "oscillator", c + 340.0f, c + 70.0f);
    auto* env = place (NodeType::envelope, "envelope", c + 340.0f, c + 400.0f);
    auto* vca = place (NodeType::math, "math", c + 610.0f, c + 250.0f);

    NodeGraph::VoiceBox box;
    box.id = "voicebox-1";
    box.bounds = { c + 300.0f, c + 10.0f, 580.0f, 740.0f };
    box.voices = 16;
    graph.voiceBoxes.push_back (box);

    auto out = std::make_shared<AudioOutputNode> ("out-1");
    out->editorPosition = { c + 940.0f, c + 250.0f };
    auto* outPtr = out.get();
    graph.addNode (out);

    if (auto* oscNode = dynamic_cast<OscillatorNode*> (osc))
    {
        oscNode->setWaveform (OscillatorNode::Waveform::saw);
    }
    if (auto* mathNode = dynamic_cast<MathNode*> (vca))
        mathNode->setOperation (MathNode::Operation::multiply);

    graph.connect (midiIn->id, 0, osc->id, 0);  // MIDI -> MIDI socket (each node's first input)
    graph.connect (midiIn->id, 0, env->id, 0);
    graph.connect (osc->id, 0, vca->id, 0);     // Out -> A
    graph.connect (env->id, 0, vca->id, 1);     // Out -> B
    graph.connect (vca->id, 0, outPtr->id, 0);  // Result -> Left
    graph.connect (vca->id, 0, outPtr->id, 1);  // Result -> Right
    return outPtr;
}

} // namespace gallium
