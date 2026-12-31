#include <JuceHeader.h>

#include "MoveCheck.h"
#include "PluginProcessor.h"
#include "Graph/Arrange.h"
#include "Graph/Modulation.h"
#include "Graph/NodeTypes.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Project.h"
#include "Nodes/EnvelopeNode.h"
#include "Nodes/FilterNode.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/RangeNode.h"

#include <iostream>
#include <map>
#include <set>

namespace
{
    using namespace gallium;

    /** Which nodes each voice box holds, by their ids. */
    std::vector<std::set<juce::String>> heldBy (const NodeGraph& graph)
    {
        std::vector<std::set<juce::String>> held;
        for (auto& box : graph.voiceBoxes)
        {
            held.emplace_back();
            for (const auto* n : graph.nodesInVoiceBox (box))
                held.back().insert (n->id);
        }
        return held;
    }

    /** Every cable, as text. */
    std::set<juce::String> cablesIn (const NodeGraph& graph)
    {
        std::set<juce::String> cables;
        for (auto& n : graph.getNodes())
            for (auto& in : n->inputs)
                if (in->mode.load() == InputSourceMode::connection && in->sourceNode.load() != nullptr)
                    cables.insert (in->sourceNode.load()->id + "." + juce::String (in->sourceOutputIndex.load()) + ">" + n->id + "." + in->name);
        return cables;
    }

    /** Pairs of nodes that overlap. */
    std::set<juce::String> overlapsIn (const NodeGraph& graph)
    {
        std::set<juce::String> found;
        const auto& nodes = graph.getNodes();
        for (size_t i = 0; i < nodes.size(); ++i)
            for (size_t j = i + 1; j < nodes.size(); ++j)
                if (roughBounds (*nodes[i]).intersects (roughBounds (*nodes[j])))
                    found.insert (nodes[i]->id + "/" + nodes[j]->id);
        return found;
    }
}

bool checkMoving()
{
    bool ok = true;
    int complaints = 0;
    const auto expect = [&] (bool condition, const juce::String& what)
    {
        if (! condition && ++complaints <= 25)
            std::cerr << "move check: " << what << "\n";
        ok = ok && condition;
    };

    // Along a slider that starts at 20 and has 1000 in the middle, as Cutoff's does.
    juce::NormalisableRange<double> travel (20.0, 20000.0);
    travel.setSkewForCentre (1000.0);

    int moved = 0;
    for (const auto& patch : patches::demos())
    {
        const auto open = [&patch] { return Project::load (patch.builtInText, {}); };
        const auto original = open();
        if (original.root == nullptr)
            continue;
        const auto& before = *original.root;
        const auto cables = cablesIn (before);
        const auto held = heldBy (before);
        const auto overlaps = overlapsIn (before);
        std::set<juce::String> tried; // each kind of knob once a patch, wired and not, in a voice box and not: opening it again takes a while

        for (auto& n : before.getNodes())
            for (int i = 0; i < (int) n->inputs.size(); ++i)
                for (const auto kind : { modulation::Kind::lfo, modulation::Kind::envelope })
                {
                    if (! modulation::canMove (*n, i))
                        continue;
                    const bool isBoxed = std::any_of (held.begin(), held.end(), [&n] (const auto& box) { return box.count (n->id) != 0; });
                    if (! tried.insert (nodeTypeToString (identifyNodeType (*n)) + juce::String (i) + juce::String ((int) kind) + juce::String ((int) n->inputs[(size_t) i]->mode.load()) + (isBoxed ? "in" : "out")).second)
                        continue;
                    const auto* movedBy = n->inputs[(size_t) i]->mode.load() == InputSourceMode::connection ? n->inputs[(size_t) i]->sourceNode.load() : nullptr;
                    const auto project = open();
                    auto& graph = *project.root;
                    auto& target = *graph.findNode (n->id);
                    const bool isEnvelope = kind == modulation::Kind::envelope;
                    const auto what = patch.name + ", " + n->id + "'s " + n->inputs[(size_t) i]->name + (isEnvelope ? ", envelope: " : ", LFO: ");
                    ++moved;

                    const auto chain = modulation::add (graph, kind, target, i, travel);
                    expect (! chain.empty() && target.inputs[(size_t) i]->mode.load() == InputSourceMode::connection && target.inputs[(size_t) i]->sourceNode.load() == chain.back(), what + "nothing moves it");
                    if (chain.empty())
                        continue;
                    expect (graph.compile()->valid, what + "it's a loop");

                    auto now = cablesIn (graph), wanted = cables;
                    if (movedBy != nullptr) // that goes through a Math now
                    {
                        const auto from = movedBy->id + "." + juce::String (n->inputs[(size_t) i]->sourceOutputIndex.load()) + ">";
                        wanted.erase (from + n->id + "." + n->inputs[(size_t) i]->name);
                        wanted.insert (from + chain.back()->id + ".A");
                    }
                    expect (std::includes (now.begin(), now.end(), wanted.begin(), wanted.end()), what + "a cable that was there is gone");

                    std::set<juce::String> fresh;
                    for (const auto* added : chain)
                        fresh.insert (added->id);
                    auto inBoxes = heldBy (graph);
                    for (size_t b = 0; b < held.size(); ++b)
                    {
                        std::set<juce::String> kept, extra;
                        for (const auto& id : inBoxes[b])
                            if (movedBy == nullptr || id != chain.back()->id) // that Math is wherever the knob is
                                (fresh.count (id) != 0 ? extra : kept).insert (id);
                        expect (kept == held[b], what + "voice box " + juce::String (b + 1) + " doesn't hold what it did");
                        const bool belongs = isEnvelope && held[b].count (n->id) != 0;
                        expect (belongs ? ! extra.empty() : extra.empty(), what + (belongs ? "it's not in the voice box" : "it's in a voice box"));
                    }

                    for (const auto& pair : overlapsIn (graph))
                        if (overlaps.count (pair) == 0)
                            expect (false, what + pair + " overlap");
                }
    }
    expect (moved > 200, "only " + juce::String (moved) + " knobs were tried");

    // What it does to a sound: a Filter's Cutoff, at 1 kHz.
    for (const auto kind : { modulation::Kind::lfo, modulation::Kind::envelope })
    {
        constexpr double rate = 48000.0;
        constexpr int blockSize = 64;
        GalliumAudioProcessor processor;
        processor.setRateAndBufferSizeDetails (rate, blockSize);
        processor.prepareToPlay (rate, blockSize);
        const juce::String text = R"({ "format": "gallium-project", "version": 9, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
            { "id": "midi", "type": "MidiIn" }, { "id": "osc", "type": "Oscillator", "properties": { "waveform": "saw" } },
            { "id": "f", "type": "Filter", "properties": { "cutoff": 1000 } }, { "id": "out", "type": "AudioOutput" } ],
            "connections": [ { "from": "midi.MIDI", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "f.Audio In" }, { "from": "f.Out", "to": "out.Left" } ] } })";
        juce::MemoryBlock state;
        juce::MemoryOutputStream (state, false).writeString (text);
        processor.setStateInformation (state.getData(), (int) state.getSize());

        auto& filter = dynamic_cast<FilterNode&> (*processor.graph.findNode ("f"));
        int cutoff = 0;
        while (&filter.cutoffInput != filter.inputs[(size_t) cutoff].get())
            ++cutoff;
        const auto chain = modulation::add (processor.graph, kind, filter, cutoff, travel);
        const auto* range = chain.empty() ? nullptr : dynamic_cast<const RangeNode*> (chain.back());
        processor.notifyGraphChanged();

        float lowest = 1.0e9f, highest = 0.0f;
        for (int b = 0; b < 1500; ++b) // two seconds
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 48, 0.8f), 0);
            juce::AudioBuffer<float> block (2, blockSize);
            processor.processBlock (block, midi);
            if (range != nullptr)
            {
                const float at = range->output.buffer.getSample (0, blockSize - 1);
                lowest = juce::jmin (lowest, at);
                highest = juce::jmax (highest, at);
            }
        }
        const auto isNear = [] (float a, float b) { return std::abs (a / b - 1.0f) < 0.02f; };
        if (range == nullptr)
            expect (false, "nothing's added to move a Cutoff");
        else if (kind == modulation::Kind::lfo)
            expect (isNear (lowest, range->minInput.constantValue.load()) && isNear (highest, range->maxInput.constantValue.load())
                        && isNear (range->midInput.constantValue.load(), 1000.0f) && lowest < 400.0f && highest > 2500.0f,
                    "an LFO takes a Cutoff at 1 kHz from " + juce::String (lowest) + " to " + juce::String (highest));
        else
            expect (isNear (range->minInput.constantValue.load(), 1000.0f) && isNear (highest, range->maxInput.constantValue.load()) && highest > 5000.0f,
                    "an Envelope takes a Cutoff at 1 kHz up to " + juce::String (highest));
    }
    return ok;
}
