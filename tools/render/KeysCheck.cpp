#include <JuceHeader.h>

#include "KeysCheck.h"
#include "Graph/GraphEngine.h"
#include "Graph/NodeGraph.h"
#include "Nodes/AudioOutputNode.h"
#include "Nodes/MidiInNode.h"

#include <atomic>
#include <iostream>
#include <map>
#include <thread>

namespace
{
    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
            std::cerr << "keys check: " << what << "\n";
        ok = ok && condition;
    }

    /** The notes that arrive at its MIDI socket: those down at the end of the last piece, and all there have been. */
    class ProbeNode : public gallium::Node
    {
    public:
        explicit ProbeNode (juce::String nodeId) : Node (std::move (nodeId), "Probe"), midiInput (addMidiInput()) {}

        void process (const gallium::BlockContext&) override
        {
            down.clear();
            if (const auto* state = midiInput.midiSource())
                for (const int note : state->getHeldNotes())
                {
                    down[note] = state->getVelocityOf (note);
                    struck += state->wasPressed (note) ? 1 : 0;
                }
        }

        gallium::InputPort& midiInput;
        std::map<int, int> down; // and how hard each was struck
        int struck = 0;
    };

    /** Two MIDI Ins, each into a probe, and a host to play them. */
    struct Rig
    {
        gallium::NodeGraph graph;
        gallium::GraphEngine engine { true };
        std::shared_ptr<gallium::MidiInNode> keys = std::make_shared<gallium::MidiInNode> ("in"), other = std::make_shared<gallium::MidiInNode> ("in-2");
        std::shared_ptr<ProbeNode> probe = std::make_shared<ProbeNode> ("probe"), otherProbe = std::make_shared<ProbeNode> ("probe-2");
        juce::MidiBuffer byHand;
        bool isRender = false;

        Rig()
        {
            graph.addNode (keys);
            graph.addNode (other);
            graph.addNode (probe);
            graph.addNode (otherProbe);
            graph.addNode (std::make_shared<gallium::AudioOutputNode> ("out"));
            graph.connect ("in", 0, "probe", 0);
            graph.connect ("in-2", 0, "probe-2", 0);
            engine.prepare (48000.0, 512);
            engine.rebuild (graph);
            expect (engine.getLastError().isEmpty(), "the graph doesn't run: " + engine.getLastError());
        }

        std::map<int, int>& block (const juce::MidiBuffer& events = {})
        {
            juce::AudioBuffer<float> audio (2, 256);
            byHand.clear();
            engine.process (audio, nullptr, events, {}, isRender ? nullptr : &byHand);
            return probe->down;
        }
        std::map<int, int>& block (const juce::MidiMessage& event)
        {
            juce::MidiBuffer events;
            events.addEvent (event, 0);
            return block (events);
        }

        juce::String heard() const // by hand, in the last block
        {
            juce::StringArray all;
            for (const auto event : byHand)
                all.add ((event.getMessage().isNoteOn() ? "+" : "-") + juce::String (event.getMessage().getNoteNumber()));
            return all.joinIntoString (" ");
        }
    };

    using Down = std::map<int, int>;

    void checkOneAtATime()
    {
        Rig rig;
        auto& in = *rig.keys;

        in.press (60, 0.5f);
        expect (rig.block() == Down { { 60, 64 } } && rig.heard() == "+60" && in.isPressedByHand (60), "a key pressed on the node doesn't play");
        expect (rig.otherProbe->down.empty(), "a key pressed on one MIDI In plays another");
        expect (in.lastIncomingNote.load() == 60 && in.incomingNoteCount.load() == 1, "Learn doesn't hear a key pressed on the node");
        expect (rig.block() == Down { { 60, 64 } } && rig.heard().isEmpty(), "a key that's down doesn't stay down");
        in.release (60);
        expect (rig.block().empty() && rig.heard() == "-60" && ! in.isPressedByHand (60), "a key that was let go of keeps sounding");

        // Its filters, as they are for keys from outside.
        in.lowNote = 48;
        in.highNote = 71;
        in.transpose = 12;
        in.press (60, 1.0f);
        in.press (72, 1.0f);
        expect (rig.block() == Down { { 72, 127 } }, "the range and transpose don't apply to a key pressed on the node");
        in.transpose = -5; // and it's let go of as what it was
        in.lowNote = 65;
        in.releaseAll();
        expect (rig.block().empty(), "a key gets stuck when the range and transpose change while it's down");
        in.lowNote = 0;
        in.highNote = 127;
        in.transpose = 0;

        // Quicker than a block: still heard, for one.
        in.press (64, 0.3f);
        in.release (64);
        const int before = rig.probe->struck;
        expect (rig.block() == Down { { 64, 38 } } && rig.probe->struck == before + 1, "a quick click isn't heard");
        expect (rig.block().empty(), "a quick click gets stuck");
        for (int i = 0; i < 5; ++i)
        {
            in.press (64, 0.3f);
            in.release (64);
        }
        rig.block();
        expect (rig.block().empty(), "several quick clicks get stuck");

        // Down both ways: until both have let go.
        const auto on = juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), off = juce::MidiMessage::noteOff (1, 60);
        for (const bool byHandFirst : { true, false })
        {
            rig.block (on);
            in.press (60, 0.5f);
            rig.block();
            if (byHandFirst)
                in.release (60);
            expect (rig.block (byHandFirst ? juce::MidiMessage::controllerEvent (1, 74, 5) : off).count (60) == 1, "a key that's still down on a keyboard, or on the node, stops");
            in.release (60);
            expect (rig.block (off).empty(), "a key that was down on a keyboard and on the node gets stuck");
        }

        // The host lets go of everything.
        for (const int controller : { 120, 123 })
        {
            in.press (60, 0.5f);
            in.press (67, 0.5f);
            rig.block();
            expect (rig.block (juce::MidiMessage::controllerEvent (1, controller, 0)).empty() && ! in.isPressedByHand (60) && ! in.isPressedByHand (67),
                    "keys on the node stay down when the host lets go of all of them");
        }
        in.press (60, 0.5f);
        rig.block();
        rig.engine.reset();
        expect (rig.block().empty() && ! in.isPressedByHand (60), "a key on the node stays down when the host starts again");

        // Not in a render, whether it was down before that or it's pressed during it.
        in.press (60, 0.5f);
        rig.block();
        rig.isRender = true;
        expect (rig.block().empty(), "a key on the node is still down in a render");
        in.press (62, 0.5f);
        expect (rig.block().empty(), "a key pressed on the node is heard in a render");
        rig.isRender = false;
        expect (rig.block().empty(), "a key from before a render comes back after it");
        in.press (62, 0.5f);
        expect (rig.block().size() == 1, "keys on the node don't play after a render");
    }

    /** Everything at once, at random, and then nothing: nothing's left sounding. */
    void checkNothingSticks()
    {
        Rig rig;
        auto& in = *rig.keys;
        juce::Random random (7);

        for (int round = 0; round < 400; ++round)
        {
            std::map<std::pair<int, int>, bool> onKeyboard; // channel, key
            for (int step = random.nextInt (40); --step >= 0;)
            {
                const int key = 55 + random.nextInt (12);
                switch (random.nextInt (9))
                {
                    case 0: case 1: in.press (key, random.nextFloat()); break;
                    case 2: case 3: in.release (key); break;
                    case 4: in.channel = random.nextInt (4); break;
                    case 5: in.lowNote = 50 + random.nextInt (10); in.highNote = 60 + random.nextInt (10); break;
                    case 6: in.transpose = random.nextInt (25) - 12; break;
                    case 7: rig.isRender = random.nextInt (6) == 0; break;
                    default: break;
                }
                juce::MidiBuffer events;
                for (int n = random.nextInt (3); --n >= 0;)
                {
                    const int channel = 1 + random.nextInt (3), played = 55 + random.nextInt (12);
                    const bool on = random.nextBool();
                    events.addEvent (on ? juce::MidiMessage::noteOn (channel, played, (juce::uint8) 90) : juce::MidiMessage::noteOff (channel, played), random.nextInt (256));
                    onKeyboard[{ channel, played }] = true;
                }
                if (random.nextInt (25) == 0)
                    events.addEvent (juce::MidiMessage::allNotesOff (1 + random.nextInt (3)), 200);
                if (random.nextInt (60) == 0)
                    rig.engine.reset();
                if (random.nextInt (4) != 0)
                    rig.block (events);
            }

            in.releaseAll();
            juce::MidiBuffer offs;
            for (const auto& [which, was] : onKeyboard)
                offs.addEvent (juce::MidiMessage::noteOff (which.first, which.second), 0);
            rig.block (offs);
            const auto& left = rig.block();
            expect (left.empty(), "after round " + juce::String (round) + ", " + juce::String (left.empty() ? 0 : left.begin()->first) + " is stuck");
            if (! left.empty())
                return;
        }
    }

    /** Pressed from the window while the host plays, on another thread. */
    void checkWhilePlaying()
    {
        Rig rig;
        std::atomic<bool> done { false };
        std::thread host ([&]
        {
            while (! done.load())
                rig.block();
        });
        juce::Random random (3);
        for (int i = 0; i < 20000; ++i)
        {
            const int key = 40 + random.nextInt (40);
            if (random.nextBool())
                rig.keys->press (key, 0.7f);
            else
                rig.keys->release (key);
            if (i % 50 == 0)
                juce::Thread::sleep (1);
        }
        rig.keys->releaseAll();
        done = true;
        host.join();
        rig.block();
        expect (rig.block().empty(), "a key pressed while the host plays gets stuck");
        expect (rig.probe->struck > 100, "keys pressed while the host plays aren't heard");
    }
}

bool checkKeys()
{
    checkOneAtATime();
    checkNothingSticks();
    checkWhilePlaying();
    return ok;
}
