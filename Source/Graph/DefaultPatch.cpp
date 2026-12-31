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

    // The Envelope goes into the Oscillator's
    // Volume socket, so every note runs its own copy of it.
    auto* midiIn = place (NodeType::midiIn, "midi-in", c + 30.0f, c + 140.0f);
    auto* env = place (NodeType::envelope, "envelope", c + 310.0f, c + 260.0f);
    auto* osc = place (NodeType::oscillator, "oscillator", c + 630.0f, c + 60.0f);

    auto out = std::make_shared<AudioOutputNode> ("out-1");
    out->editorPosition = { c + 900.0f, c + 120.0f };
    auto* outPtr = out.get();
    graph.addNode (out);

    if (auto* oscNode = dynamic_cast<OscillatorNode*> (osc))
    {
        oscNode->setWaveform (OscillatorNode::Waveform::saw);
        oscNode->setPolyMode (true);
    }
    graph.connect (midiIn->id, 0, osc->id, 0);  // MIDI -> MIDI socket (each node's first input)
    graph.connect (midiIn->id, 0, env->id, 0);
    for (int i = 0; i < (int) osc->inputs.size(); ++i)
        if (osc->inputs[(size_t) i]->name == "Volume") // by name: where it comes in the list has changed before
            graph.connect (env->id, 0, osc->id, i);
    graph.connect (osc->id, 0, outPtr->id, 0);  // Out -> Left
    graph.connect (osc->id, 0, outPtr->id, 1);  // Out -> Right
    return outPtr;
}

AudioOutputNode* resetGraphToEmptyPatch (NodeGraph& graph, bool withAudioInput)
{
    graph.clear();

    const float c = canvasWorldCenter;
    // In the middle of where the starter synth would be, so it's in view.
    auto out = std::make_shared<AudioOutputNode> ("out-1");
    out->editorPosition = { withAudioInput ? c + 560.0f : c + 420.0f, c + 160.0f };
    auto* outPtr = out.get();
    graph.addNode (out);

    if (withAudioInput)
    {
        auto in = createNode (NodeType::audioInput, "audio-in");
        in->editorPosition = { c + 220.0f, c + 160.0f };
        graph.addNode (in);
        graph.connect (in->id, 0, outPtr->id, 0);  // Left -> Left
        graph.connect (in->id, 1, outPtr->id, 1);  // Right -> Right
    }
    return outPtr;
}

} // namespace gallium
