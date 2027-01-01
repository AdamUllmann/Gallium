#include <JuceHeader.h>

#include "StressCheck.h"
#include "PluginProcessor.h"
#include "Graph/CanvasGeometry.h"
#include "Graph/EffectLibrary.h"
#include "Graph/GraphText.h"
#include "Graph/Modulation.h"
#include "Graph/NodeTypes.h"
#include "Graph/PatchLibrary.h"
#include "Graph/RecentEdits.h"
#include "Nodes/SubgraphNode.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <mutex>
#include <thread>

namespace
{
    using namespace gallium;

    /** What a host does: blocks of any size, with keys, wheels and pedals. */
    struct Host
    {
        Host (GalliumAudioProcessor& p, int seed) : processor (p), random (seed) {}

        void block()
        {
            const int size = random.nextInt (4) == 0 ? 1 + random.nextInt (maxBlock) : juce::jmin (maxBlock, 64 << random.nextInt (4));
            buffer.setSize (2, size, false, false, true);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < size; ++i)
                    buffer.setSample (ch, i, 0.2f * (2.0f * random.nextFloat() - 1.0f));
            midi.clear();
            for (int n = random.nextInt (4); --n >= 0;)
            {
                const int at = random.nextInt (size), channel = 1 + random.nextInt (16), key = random.nextInt (128);
                switch (random.nextInt (9))
                {
                    case 0: case 1: case 2: midi.addEvent (juce::MidiMessage::noteOn (channel, key, (juce::uint8) (1 + random.nextInt (127))), at); held = key; break;
                    case 3: case 4: midi.addEvent (juce::MidiMessage::noteOff (channel, random.nextBool() ? held : key), at); break;
                    case 5: midi.addEvent (juce::MidiMessage::controllerEvent (channel, random.nextBool() ? 64 : random.nextInt (128), random.nextInt (128)), at); break;
                    case 6: midi.addEvent (juce::MidiMessage::pitchWheel (channel, random.nextInt (16384)), at); break;
                    case 7: midi.addEvent (juce::MidiMessage::channelPressureChange (channel, random.nextInt (128)), at); break;
                    default: midi.addEvent (random.nextBool() ? juce::MidiMessage::allNotesOff (channel) : juce::MidiMessage::allSoundOff (channel), at); break;
                }
            }
            processor.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < size; ++i)
                    if (! std::isfinite (buffer.getSample (ch, i)))
                        ++notNumbers;
            ++blocks;
        }

        static constexpr int maxBlock = 1024;
        GalliumAudioProcessor& processor;
        juce::Random random;
        juce::AudioBuffer<float> buffer { 2, maxBlock };
        juce::MidiBuffer midi;
        int held = 60;
        std::atomic<int> notNumbers { 0 }, blocks { 0 };
    };

    /** Beside the system's other temporary files: what a mismatch was between. */
    juce::File fileNamed (const char* name) { return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name); }

    float anyNumber (juce::Random& random)
    {
        static constexpr float odd[] { 0.0f, 1.0f, -1.0f, 1.0e-9f, 1.0e9f, -1.0e9f, 0.5f, 20000.0f, -20000.0f, 0.001f, 100.0f, 1.0e30f, 440.0f, 2.0f, 64.0f };
        return random.nextInt (3) == 0 ? odd[random.nextInt (juce::numElementsInArray (odd))] : (random.nextFloat() * 2.0f - 1.0f) * std::pow (10.0f, (float) random.nextInt (5));
    }

    /** The same text, or the same things in another order (as the sockets of a damaged subgraph can be). */
    bool matches (const juce::var& a, const juce::var& b)
    {
        if (const auto *x = a.getArray(), *y = b.getArray(); x != nullptr && y != nullptr)
            return x->size() == y->size() && std::is_permutation (x->begin(), x->end(), y->begin(), [] (const juce::var& p, const juce::var& q) { return matches (p, q); });
        // What a Sampler played before it was given something to record goes once that's been recorded.
        if (a.hasProperty ("beats") && b.hasProperty ("beats") && a.hasProperty ("sample") != b.hasProperty ("sample"))
            return true;
        if (const auto *x = a.getDynamicObject(), *y = b.getDynamicObject(); x != nullptr && y != nullptr)
            return x->getProperties().size() == y->getProperties().size()
                && std::all_of (x->getProperties().begin(), x->getProperties().end(), [y] (const auto& p)
                   {
                       const auto name = p.name.toString();
                       return name == "x" || name == "y" // which a wild one of throws all the others off
                           || (name == "value" && y->hasProperty ("color")) // a macro's, which a cable may be turning
                           || (y->hasProperty (p.name) && matches (p.value, y->getProperty (p.name)));
                   });
        return a == b;
    }

    bool matches (const juce::String& a, const juce::String& b) { return a == b || matches (juce::JSON::parse (a), juce::JSON::parse (b)); }

    /** Changes one thing in a patch's text to something that shouldn't be there, as a damaged file or a slip in the Text view would. */
    void damage (juce::var& v, juce::Random& random)
    {
        const auto wrong = [&]() -> juce::var
        {
            switch (random.nextInt (9))
            {
                case 0:  return {};
                case 1:  return random.nextBool();
                case 2:  return -1;
                case 3:  return 2147483647;
                case 4:  return (double) anyNumber (random);
                case 5:  return juce::String();
                case 6:  return "n1";
                case 7:  return juce::var (juce::Array<juce::var>());
                default: return juce::var (new juce::DynamicObject());
            }
        };

        // Down into it, at random, and something wrong in place of what's there.
        auto* at = &v;
        for (;;)
        {
            juce::var* next = nullptr;
            if (auto* array = at->getArray(); array != nullptr && ! array->isEmpty())
            {
                const int i = random.nextInt (array->size());
                if (random.nextInt (12) == 0)
                    return random.nextBool() ? array->remove (i) : array->add (juce::var (array->getReference (i))); // a copy: adding may move the rest
                next = &array->getReference (i);
            }
            else if (auto* object = at->getDynamicObject(); object != nullptr && ! object->getProperties().isEmpty())
            {
                const auto name = object->getProperties().getName (random.nextInt (object->getProperties().size()));
                if (random.nextInt (12) == 0)
                    return object->removeProperty (name);
                next = object->getProperties().getVarPointer (name);
            }
            if (next == nullptr || random.nextInt (10) == 0)
                break;
            at = next;
        }
        *at = wrong();
    }
}

bool runStress (int seed, int steps, bool threads)
{
    juce::Random random (seed);
    const auto demos = patches::demos();
    GalliumAudioProcessor processor;
    processor.setRateAndBufferSizeDetails (48000.0, Host::maxBlock);
    processor.prepareToPlay (48000.0, Host::maxBlock);
    Host host (processor, seed + 1);
    bool ok = true;
    juce::String last;
    const auto complain = [&] (const juce::String& what)
    {
        std::cerr << "stress " << seed << ": " << what << " (after: " << last << ")\n";
        ok = false;
    };

    std::mutex notWhilePreparing; // the one thing a host doesn't do while it's playing
    std::atomic<bool> stop { false };
    std::thread audio;
    if (threads)
        audio = std::thread ([&]
        {
            while (! stop)
            {
                {
                    const std::lock_guard<std::mutex> guard (notWhilePreparing);
                    host.block();
                }
                std::this_thread::yield();
            }
        });

    // The graph being edited: the main one, or one inside it.
    GraphPath path;
    const auto edited = [&]
    {
        if (! path.isEmpty())
            processor.project.detectEdits (path);
        processor.notifyGraphChanged();
    };
    const auto graphNow = [&]() -> NodeGraph& { auto* g = processor.project.resolve (path); return g != nullptr ? *g : processor.graph; };
    const auto anyNode = [&]() -> Node* { return graphNow().getNodes().empty() ? nullptr : graphNow().getNodes()[(size_t) random.nextInt ((int) graphNow().getNodes().size())].get(); };
    const auto snapshotOf = [] (GalliumAudioProcessor& p) { return p.project.toUndoSnapshotText(); };
    std::vector<juce::String> snapshots;

    for (int step = 0; step < steps && ok; ++step)
    {
        path.clear();
        while (random.nextInt (2) == 0)
        {
            juce::StringArray inside;
            for (const auto& n : graphNow().getNodes())
                if (dynamic_cast<SubgraphNode*> (n.get()) != nullptr)
                    inside.add (n->id);
            if (inside.isEmpty())
                break;
            path.add (inside[random.nextInt (inside.size())]);
        }
        auto& graph = graphNow();

        const int what = random.nextInt (103);
        if (what < 3)
        {
            const auto& patch = demos[(size_t) random.nextInt ((int) demos.size())];
            last = "opening " + patch.name;
            juce::MemoryBlock state;
            juce::MemoryOutputStream (state, false).writeString (patch.builtInText);
            processor.setStateInformation (state.getData(), (int) state.getSize());
            snapshots.clear();
        }
        else if (what < 18 && graph.getNodes().size() < 60)
        {
            const auto type = (NodeType) random.nextInt ((int) NodeType::subgraph);
            last = "adding " + nodeTypeToString (type);
            if (type == NodeType::audioOutput || (path.isEmpty() && (type == NodeType::graphInput || type == NodeType::graphOutput)))
                continue;
            auto node = createNode (type, graph.generateUniqueId ("n"));
            node->editorPosition = { canvasWorldCenter + (float) random.nextInt (3000), canvasWorldCenter + (float) random.nextInt (2000) };
            graph.addNode (node);
            edited();
        }
        else if (what < 23)
        {
            if (auto* n = anyNode(); n != nullptr && identifyNodeType (*n) != NodeType::audioOutput)
            {
                last = "deleting " + n->id;
                graph.removeNode (n->id);
                edited();
            }
        }
        else if (what < 48)
        {
            auto *a = anyNode(), *b = anyNode();
            if (a == nullptr || a->outputs.empty() || b->inputs.empty())
                continue;
            const int out = random.nextInt ((int) a->outputs.size()), in = random.nextInt ((int) b->inputs.size());
            last = "wiring " + a->id + " to " + b->id + "'s " + b->inputs[(size_t) in]->name;
            graph.connect (a->id, out, b->id, in);
            edited();
        }
        else if (what < 52)
        {
            if (auto* n = anyNode(); n != nullptr && ! n->inputs.empty())
            {
                last = "unwiring " + n->id;
                graph.disconnect (n->id, random.nextInt ((int) n->inputs.size()));
                edited();
            }
        }
        else if (what < 64)
        {
            if (auto* n = anyNode(); n != nullptr && ! n->inputs.empty())
            {
                auto& in = *n->inputs[(size_t) random.nextInt ((int) n->inputs.size())];
                const float to = anyNumber (random);
                last = "setting " + n->id + "'s " + in.name + " to " + juce::String (to);
                in.constantValue = to;
                RecentEdits::note();
            }
        }
        else if (what < 78)
        {
            // One of its settings, as text would have it.
            if (auto* n = anyNode())
            {
                const auto props = serializeNodeProperties (*n);
                auto* all = props.getDynamicObject();
                if (all == nullptr || all->getProperties().isEmpty())
                    continue;
                const auto& chosen = *(all->getProperties().begin() + random.nextInt (all->getProperties().size()));
                juce::var to = chosen.value;
                if (chosen.value.isBool())
                    to = random.nextBool();
                else if (chosen.value.isInt() || chosen.value.isInt64())
                    to = random.nextInt (3) == 0 ? (int) juce::jlimit (-1.0e9f, 1.0e9f, anyNumber (random)) : random.nextInt (40);
                else if (chosen.value.isDouble())
                    to = (double) anyNumber (random);
                juce::DynamicObject::Ptr one = new juce::DynamicObject();
                one->setProperty (chosen.name, to);
                if (identifyNodeType (*n) == NodeType::oscillator && random.nextInt (3) == 0)
                    one->setProperty ("unison", 1 + random.nextInt (16));
                if (identifyNodeType (*n) == NodeType::oscillator && random.nextInt (2) == 0)
                {
                    juce::Array<juce::var> warps;
                    for (int i = random.nextInt (6); --i >= 0;)
                        warps.add (juce::StringArray { "bend", "sync", "mirror", "squeeze", "steps" } [random.nextInt (5)]);
                    one->setProperty ("warps", warps); // five are too many, and do nothing
                    one->setProperty ("sockets", juce::Array<juce::var> { random.nextBool() ? "spread" : "phasespread" });
                }
                last = "setting " + n->id + "'s " + chosen.name.toString() + " to " + to.toString().substring (0, 40);
                juce::String error;
                applyNodeProperties (*n, juce::var (one.get()), error);
                RecentEdits::note();
                if (random.nextBool())
                    edited();
            }
        }
        else if (what < 82)
        {
            last = "a voice box";
            if (graph.voiceBoxes.size() < 3 && random.nextInt (3) != 0)
            {
                NodeGraph::VoiceBox box;
                box.id = "box-" + juce::String (step);
                box.bounds = { canvasWorldCenter + (float) random.nextInt (2000), canvasWorldCenter + (float) random.nextInt (1200), 200.0f + (float) random.nextInt (1500), 200.0f + (float) random.nextInt (1200) };
                box.voices = 1 + random.nextInt (32);
                graph.voiceBoxes.push_back (box);
            }
            else if (! graph.voiceBoxes.empty())
            {
                graph.voiceBoxes.pop_back();
            }
            edited();
        }
        else if (what < 87)
        {
            if (auto* n = anyNode(); n != nullptr && ! n->inputs.empty())
            {
                const int in = random.nextInt ((int) n->inputs.size());
                const auto kind = random.nextBool() ? modulation::Kind::lfo : modulation::Kind::envelope;
                last = "moving " + n->id + "'s " + n->inputs[(size_t) in]->name;
                modulation::add (graph, kind, *n, in, random.nextBool() ? modulation::Travel (juce::NormalisableRange<double> (0.0, 1.0)) : modulation::Travel());
                edited();
            }
        }
        else if (what < 90 && path.isEmpty())
        {
            last = "a macro";
            if (graph.getMacros().size() < 6)
            {
                auto macro = std::make_shared<Macro>();
                macro->id = graph.generateUniqueMacroId();
                macro->name = "Macro";
                graph.addMacro (macro);
                processor.macroParameterPool.reconcileSlots (graph);
            }
            if (auto* n = anyNode(); n != nullptr && ! n->inputs.empty())
                graph.attachMacroToPort (graph.getMacros()[(size_t) random.nextInt ((int) graph.getMacros().size())]->id, n->id, random.nextInt ((int) n->inputs.size()), anyNumber (random), anyNumber (random));
            if (auto* p = processor.macroParameterPool.getParameter (random.nextInt (6)))
                p->setValueNotifyingHost (random.nextFloat());
            edited();
        }
        else if (what < 93)
        {
            snapshots.push_back (snapshotOf (processor));
            if (snapshots.size() > 2)
            {
                last = "undoing";
                const auto to = snapshots[(size_t) random.nextInt ((int) snapshots.size())];
                if (! processor.restoreUndoSnapshot (snapshotOf (processor), to))
                    complain ("undo couldn't go back");
                if (! matches (snapshotOf (processor), to))
                {
                    complain ("undo didn't go back to what was there");
                    fileNamed ("stress-a.json").replaceWithText (to);
                    fileNamed ("stress-b.json").replaceWithText (snapshotOf (processor));
                }
            }
        }
        else if (what < 95)
        {
            last = "another sample rate";
            const std::lock_guard<std::mutex> guard (notWhilePreparing);
            const double rates[] { 44100.0, 48000.0, 96000.0, 22050.0, 192000.0 };
            const double rate = rates[random.nextInt (5)];
            processor.setRateAndBufferSizeDetails (rate, Host::maxBlock);
            processor.prepareToPlay (rate, Host::maxBlock);
        }
        else if (what < 97)
        {
            // Saved, and opened by another one.
            if (processor.getUnopenedStateReason().isNotEmpty())
                continue; // what it couldn't open is what it saves
            last = "saving";
            juce::MemoryBlock state;
            processor.getStateInformation (state);
            const auto before = snapshotOf (processor);
            GalliumAudioProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            if (const auto reason = other.getUnopenedStateReason(); reason.isNotEmpty())
            {
                complain ("what's saved doesn't open: " + reason);
                fileNamed ("stress-a.json").replaceWithText (before);
            }
            else if (! matches (snapshotOf (other), before))
            {
                complain ("what's saved isn't what opens");
                fileNamed ("stress-a.json").replaceWithText (before);
                fileNamed ("stress-b.json").replaceWithText (snapshotOf (other));
            }
        }
        else if (what < 98)
        {
            last = "opening something damaged";
            auto patch = juce::JSON::parse (random.nextBool() ? snapshotOf (processor) : demos[(size_t) random.nextInt ((int) demos.size())].builtInText);
            for (int n = 1 + random.nextInt (6); --n >= 0;)
                damage (patch, random);
            juce::MemoryBlock state;
            juce::MemoryOutputStream (state, false).writeString (juce::JSON::toString (patch));
            fileNamed ("stress-damaged.json").replaceWithText (juce::JSON::toString (patch));
            processor.setStateInformation (state.getData(), (int) state.getSize());
            snapshots.clear();
        }
        else if (what < 101)
        {
            juce::String error, id;
            const juce::Point<float> at { canvasWorldCenter + (float) random.nextInt (2000), canvasWorldCenter + (float) random.nextInt (1200) };
            if (graph.getNodes().size() > 60 || path.size() > 3)
                continue;
            if (random.nextInt (3) == 0)
            {
                last = "a new subgraph";
                processor.project.addNewGraphNode (graph, "Graph " + juce::String (step), at, error);
            }
            else
            {
                const auto& effect = effects::builtIn()[(size_t) random.nextInt ((int) effects::builtIn().size())];
                last = "adding the effect " + effect.name;
                if (processor.project.importGraphText (effect.text, id, error))
                    processor.project.addLinkedNode (graph, id, at, error);
            }
            if (error.isNotEmpty())
                complain (error);
            edited();
        }
        else
        {
            last = "starting again";
            const std::lock_guard<std::mutex> guard (notWhilePreparing);
            processor.reset();
        }

        if (threads)
            std::this_thread::sleep_for (std::chrono::milliseconds (random.nextInt (4)));
        else
            for (int n = random.nextInt (4); --n >= 0;)
                host.block();
        if (step % 8 == 0)
            juce::Timer::callPendingTimersSynchronously();
        if (host.notNumbers.exchange (0) > 0)
            complain ("what comes out isn't a number");
    }

    stop = true;
    if (audio.joinable())
        audio.join();
    std::cout << "stress " << seed << ": " << steps << " edits, " << host.blocks.load() << " blocks, silenced " << processor.getRunaways() << " times\n";
    return ok;
}
