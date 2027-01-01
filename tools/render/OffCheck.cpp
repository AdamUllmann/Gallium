#include <JuceHeader.h>

#include "OffCheck.h"
#include "PluginProcessor.h"
#include "Nodes/RandomNode.h"

#include <iostream>

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 480;

    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
            std::cerr << "off check: " << what << "\n";
        ok = ok && condition;
    }

    juce::String cable (const juce::String& from, const juce::String& to) { return R"({ "from": ")" + from + R"(", "to": ")" + to + R"(" })"; }

    /** A patch, played with one key down for a while from its start and another near its end. */
    struct Player
    {
        explicit Player (const juce::String& nodes, const juce::String& cables, const juce::String& more = {})
        {
            gallium::RandomNode::useFixedSeeds (5); // each the same noise as the last
            const auto text = R"({ "format": "gallium-project", "version": 10, "name": "t", "graphs": { "fx": { "id": "fx", "name": "fx",
                "nodes": [ { "id": "i", "type": "GraphInput", "properties": { "name": "In" } }, { "id": "f", "type": "Filter", "properties": { "cutoff": 500 } }, { "id": "o", "type": "GraphOutput" } ],
                "connections": [ { "from": "i.Out", "to": "f.Audio In" }, { "from": "f.Out", "to": "o.In" } ] } },
                "root": { "id": "main", "name": "t", "nodes": [ { "id": "midi", "type": "MidiIn", "x": 20000, "y": 20000 }, { "id": "out", "type": "AudioOutput", "x": 21000, "y": 20000 }, )"
                + nodes + R"( ], "connections": [ )" + cables + " ]" + more + " } }";
            processor.setRateAndBufferSizeDetails (rate, blockSize);
            processor.prepareToPlay (rate, blockSize);
            juce::MemoryBlock state;
            juce::MemoryOutputStream (state, false).writeString (text);
            processor.setStateInformation (state.getData(), (int) state.getSize());
            expect (processor.getUnopenedStateReason().isEmpty() && processor.graph.findNode ("out") != nullptr, "a patch doesn't open: " + processor.getUnopenedStateReason());
        }

        gallium::Node* node (const juce::String& id = "n") { return processor.graph.findNode (id); }

        /** What comes out, with `switchAt` called at the start of every block. */
        juce::AudioBuffer<float> play (int blocks, const std::function<void (int)>& switchAt = {})
        {
            juce::AudioBuffer<float> all (2, blocks * blockSize);
            all.clear();
            for (int b = 0; b < blocks; ++b)
            {
                if (switchAt)
                    switchAt (b);
                juce::MidiBuffer midi;
                if (b == 2)  for (const int key : { 60, 64 }) midi.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 0);
                if (b == 60) for (const int key : { 60, 64 }) midi.addEvent (juce::MidiMessage::noteOff (1, key), 0);
                if (b == 80) midi.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0);
                juce::AudioBuffer<float> block (all.getArrayOfWritePointers(), 2, b * blockSize, blockSize);
                processor.processBlock (block, midi);
            }
            return all;
        }

        juce::String saved()
        {
            juce::MemoryBlock state;
            processor.getStateInformation (state);
            return state.toString();
        }

        GalliumAudioProcessor processor;
    };

    /** The most that two are apart, over some blocks. */
    float apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from, int to)
    {
        float most = 0.0f;
        for (int side = 0; side < 2; ++side)
            for (int i = from * blockSize; i < to * blockSize; ++i)
                most = juce::jmax (most, std::abs (a.getSample (side, i) - b.getSample (side, i)));
        return most;
    }

    float loudest (const juce::AudioBuffer<float>& a, int from, int to) { return a.getMagnitude (from * blockSize, (to - from) * blockSize); }

    /** The biggest step from one sample to the next. */
    float biggestStep (const juce::AudioBuffer<float>& a, int from, int to)
    {
        float most = 0.0f;
        for (int side = 0; side < 2; ++side)
            for (int i = from * blockSize + 1; i < to * blockSize; ++i)
                most = juce::jmax (most, std::abs (a.getSample (side, i) - a.getSample (side, i - 1)));
        return most;
    }

    const juce::String osc = R"({ "id": "osc", "type": "Oscillator", "x": 20300, "y": 20000, "properties": { "frequency": 220, "waveform": "sine" } })";
    const juce::String wide = R"({ "id": "osc", "type": "Oscillator", "x": 20300, "y": 20000, "properties": { "frequency": 220, "waveform": "sine", "unison": 5 } })";

    juce::String node (const juce::String& type, const juce::String& properties = {})
    {
        return R"(, { "id": "n", "type": ")" + type + R"(", "x": 20600, "y": 20000, "properties": { )" + properties + " } }";
    }

    juce::String toOut (const juce::String& from) { return cable (from, "out.Left") + ", " + cable (from, "out.Right"); }

    struct Case
    {
        juce::String name, nodes, cables;
        juce::String withoutNodes, withoutCables; // what it should sound like while it's off: a patch of its own, or none at all
        juce::String more {};
        bool leavesNoTrace = true;                // once it's on again it's as if it had been all along
    };

    void check (const Case& c)
    {
        const auto with = [&c] { return std::make_unique<Player> (c.nodes, c.cables, c.more); };
        constexpr int blocks = 100, offAt = 20, onAt = 40, offAgainAt = 58, onAgainAt = 90;
        expect (with()->node() != nullptr && with()->node()->canBeOff(), c.name + " has no switch");

        const auto on = with()->play (blocks);
        auto player = with();
        const auto switched = player->play (blocks, [&] (int b)
        {
            if (b == offAt || b == offAgainAt) player->node()->off = true;
            if (b == onAt || b == onAgainAt)   player->node()->off = false;
        });
        player = with();
        const auto off = player->play (blocks, [&] (int b) { if (b == 0) player->node()->off = true; });

        // Off, it's what the patch would be without it.
        juce::AudioBuffer<float> without (2, blocks * blockSize);
        without.clear();
        if (c.withoutCables.isNotEmpty())
            without = Player (c.withoutNodes, c.withoutCables, c.more).play (blocks);
        expect (apart (off, without, 0, blocks) < 1.0e-6f, c.name + " isn't what it should be while it's off: " + juce::String (apart (off, without, 0, blocks)) + " apart");
        expect (apart (on, off, 5, 55) > 0.01f, c.name + " sounds the same on and off, so there's nothing to check");

        // Turned off and on again while it plays. A fade takes a block.
        expect (apart (switched, on, 0, offAt) <= 0.0f, c.name + " differs before it's turned off");
        if (c.leavesNoTrace)
        {
            expect (apart (switched, off, offAt + 2, onAt) < 1.0e-6f, c.name + " isn't off soon after it's turned off");
            expect (apart (switched, on, onAt + 2, offAgainAt) <= 0.0f, c.name + " isn't as if it had been on all along once it's on again: "
                                                                            + juce::String (apart (switched, on, onAt + 2, offAgainAt)) + " apart");
            expect (apart (switched, off, offAgainAt + 2, onAgainAt) < 1.0e-6f, c.name + " isn't off the second time");
            expect (apart (switched, on, onAgainAt + 2, blocks) <= 0.0f, c.name + " isn't as if it had been on all along the second time");
        }

        // And nothing jumps. The fade itself moves it by up to the difference, in 480 steps.
        const float usual = juce::jmax (biggestStep (on, 5, blocks), biggestStep (off, 5, blocks)), fade = 2.5f * juce::jmax (loudest (on, 0, blocks), loudest (off, 0, blocks)) / 480.0f;
        for (const int at : { offAt, onAt, offAgainAt, onAgainAt })
            expect (biggestStep (switched, at - 1, at + 2) <= usual + fade, c.name + " clicks when it's turned " + (at == offAt || at == offAgainAt ? "off: " : "on: ")
                                                                                + juce::String (biggestStep (switched, at - 1, at + 2)) + ", usually up to " + juce::String (usual));

        // Saved as it is, by a version that knows what that means.
        player = with();
        const auto before = player->saved();
        expect (! before.contains ("\"off\"") && ! before.contains ("\"bypass\""), c.name + " says something about its switch when it's on");
        player->node()->off = true;
        const auto after = player->saved();
        const bool isSubgraph = after.contains ("\"bypass\": true");
        expect (after.contains ("\"off\": true") || isSubgraph, c.name + " isn't saved as off");
        expect (isSubgraph || (int) juce::JSON::parse (after)["version"] >= 10, c.name + " turned off is saved as a version that would drop that");
        GalliumAudioProcessor again;
        again.setStateInformation (after.toRawUTF8(), (int) after.getNumBytesAsUTF8());
        expect (again.graph.findNode ("n") != nullptr && again.graph.findNode ("n")->off.load(), c.name + " isn't off when the patch is opened again");
    }
}

bool checkOff()
{
    const auto dry = toOut ("osc.Out");
    const auto through = [&] (const juce::String& input) { return cable ("osc.Out", "n." + input) + ", " + toOut ("n.Out"); };
    const juce::String midi = cable ("midi.MIDI", "n.MIDI") + ", ";
    const juce::String box = R"(, "voiceboxes": [ { "id": "v", "voices": 4, "x": 20250, "y": 19900, "w": 700, "h": 700 } ])";
    const juce::String played = R"({ "id": "osc", "type": "Oscillator", "x": 20300, "y": 20000, "properties": { "waveform": "sine" } })";
    const auto playing = cable ("midi.MIDI", "osc.MIDI") + ", ";

    const Case cases[] = {
        // What comes in goes straight out.
        { "a Filter", osc + node ("Filter", R"("cutoff": 300)"), through ("Audio In"), osc, dry },
        { "a Shaper", osc + node ("Shaper", R"("drive": 30)"), through ("Audio In"), osc, dry },
        { "a Delay", osc + node ("Delay", R"("time": 3.3)"), through ("In"), osc, dry },
        { "a Feedback", osc + node ("Feedback", R"("time": 7, "feedback": 0.7)"), through ("In"), osc, dry },
        { "a Math", osc + node ("Math", R"("operation": "multiply", "b": 0.3)"), cable ("osc.Out", "n.A") + ", " + toOut ("n.Result"), osc, dry },
        { "a Range", osc + node ("Range", R"("min": 0.2, "max": 0.4)"), through ("Input"), osc, dry },
        { "a Filter with stereo in it", wide + node ("Filter", R"("cutoff": 300)"), through ("Audio In"), wide, dry },
        { "a Subgraph", osc + node ("Subgraph", R"("graph": "fx")"), through ("In"), osc, dry },
        { "a Filter in a voice box", played + node ("Filter", R"("cutoff": 300)"), playing + through ("Audio In"), played, playing + dry, box },

        // Silent.
        { "an Oscillator", osc.replace ("\"id\": \"osc\"", "\"id\": \"n\""), toOut ("n.Out"), {}, {} },
        { "an Oscillator playing chords", osc.replace ("\"id\": \"osc\"", "\"id\": \"n\"").replace ("\"frequency\": 220", "\"poly\": true"), midi + toOut ("n.Out"), {}, {} },
        { "an Oscillator with Unison", wide.replace ("\"id\": \"osc\"", "\"id\": \"n\""), toOut ("n.Out"), {}, {} },
        { "an Oscillator with warps", osc.replace ("\"id\": \"osc\"", "\"id\": \"n\"").replace ("\"properties\": {", "\"properties\": { \"warps\": [\"bend\", \"mirror\"], \"warp1\": 0.7, \"warp2\": 0.5,"), toOut ("n.Out"), {}, {} },
        { "an Oscillator in a voice box", osc.replace ("\"id\": \"osc\"", "\"id\": \"n\""), midi + toOut ("n.Out"), {}, {}, box },
        { "a Sampler", osc + node ("Sampler", R"("sample": "Drum Loop", "loop": true, "playonload": true)"), toOut ("n.Left"), {}, {} },
        { "a Random", osc + node ("Random", R"("time": 40, "smooth": 1)"), toOut ("n.Out"), {}, {} },
        { "a Constant", osc + node ("Constant", R"("value": 0.4)"), toOut ("n.Out"), {}, {} },
        { "a Delay in a loop", osc + node ("Delay", R"("time": 11)") + R"(, { "id": "sum", "type": "Math", "properties": { "operation": "add" } }, { "id": "less", "type": "Math", "properties": { "operation": "multiply", "b": 0.6 } })",
              cable ("osc.Out", "sum.A") + ", " + cable ("sum.Result", "n.In") + ", " + cable ("n.Out", "less.A") + ", " + cable ("less.Result", "sum.B") + ", " + toOut ("sum.Result"), osc, dry, {}, false },

        // Notes: they stop, or go through as they're played.
        { "an Arpeggiator", played.replace ("\"waveform\"", "\"poly\": true, \"waveform\"") + node ("Arpeggiator"), cable ("midi.MIDI", "n.MIDI") + ", " + cable ("n.MIDI", "osc.MIDI") + ", " + dry,
              played.replace ("\"waveform\"", "\"poly\": true, \"waveform\""), playing + dry, {}, false },
    };
    for (const auto& c : cases)
        check (c);

    // A MIDI In: silent until the next key.
    {
        Player player (played, playing + dry);
        const auto sound = player.play (100, [&] (int b)
        {
            if (b == 20) player.node ("midi")->off = true;
            if (b == 40) player.node ("midi")->off = false;
        });
        expect (loudest (sound, 5, 20) > 0.05f && loudest (sound, 21, 80) <= 0.0f && loudest (sound, 82, 100) > 0.05f, "a MIDI In doesn't stop playing while it's off, and only then");
        expect (biggestStep (sound, 19, 22) < 0.02f, "a MIDI In clicks when it's turned off");
    }

    // Audio Out: silent, and as it was.
    {
        Player on (osc, dry), player (osc, dry);
        const auto all = on.play (60), sound = player.play (60, [&] (int b)
        {
            if (b == 20) player.node ("out")->off = true;
            if (b == 40) player.node ("out")->off = false;
        });
        expect (loudest (sound, 21, 40) <= 0.0f && apart (sound, all, 41, 60) <= 0.0f && biggestStep (sound, 0, 60) < biggestStep (all, 0, 60) + 0.01f, "Audio Out isn't silent while it's off, or not as it was after that");
    }

    // An Envelope: all the way up while a key is down. As a cable, and in a Volume, where each note has its own.
    {
        const auto envelope = node ("Envelope", R"("attack": 100, "decay": 200, "sustain": 0.3, "release": 300)");
        const auto flat = node ("Envelope", R"("attack": 0, "decay": 0, "sustain": 1, "release": 0)");
        struct Use { juce::String name, nodes, cables; };
        const juce::String vca = R"(, { "id": "vca", "type": "Math", "properties": { "operation": "multiply" } })";
        const auto inVolume = midi + playing + cable ("n.Out", "osc.Volume") + ", " + dry;
        const auto poly = [] (const juce::String& nodes) { return nodes.replace ("\"waveform\"", "\"poly\": true, \"waveform\""); };
        const Use uses[] = {
            { "an Envelope", osc + envelope + vca, midi + cable ("osc.Out", "vca.A") + ", " + cable ("n.Out", "vca.B") + ", " + toOut ("vca.Result") },
            { "an Envelope in a Volume", played + envelope, inVolume },
            { "an Envelope in the Volume of chords", poly (played) + envelope, inVolume },
            { "an Envelope in the Volume of Unison", poly (wide) + envelope, inVolume },
            { "an Envelope in a voice box", played + envelope, inVolume },
        };
        for (const auto& use : uses)
        {
            const auto more = use.name.contains ("box") ? box : juce::String();
            const auto on = Player (use.nodes, use.cables, more).play (100), open = Player (use.nodes.replace (envelope, flat), use.cables, more).play (100);
            Player player (use.nodes, use.cables, more), starts (use.nodes, use.cables, more);
            const auto switched = player.play (100, [&] (int b)
            {
                if (b == 30 || b == 85) player.node()->off = true;
                if (b == 45) player.node()->off = false;
            });
            const auto off = starts.play (100, [&] (int b) { if (b == 0) starts.node()->off = true; });
            const float full = loudest (off, 5, 60), held = loudest (on, 35, 60);
            expect (full > 0.05f && apart (off, open, 3, 60) < 1.0e-6f && apart (off, open, 81, 100) < 1.0e-6f,
                    use.name + " that's off isn't all the way up while a key is down: " + juce::String (apart (off, open, 3, 60)) + " and " + juce::String (apart (off, open, 81, 100)) + " apart");
            expect (loudest (off, 61, 80) <= 0.0f, use.name + " that's off doesn't close when the key goes up");
            expect (held < full * 0.5f, use.name + " has no shape when it's on");
            expect (apart (switched, on, 0, 30) <= 0.0f && apart (switched, off, 32, 45) < 1.0e-5f && apart (switched, on, 47, 85) <= 0.0f, use.name + " doesn't go from one to the other and back");
            const float usual = juce::jmax (biggestStep (on, 5, 100), biggestStep (off, 5, 59));
            expect (biggestStep (switched, 0, 100) <= usual + 2.5f * full / 480.0f, use.name + " clicks when it's switched: " + juce::String (biggestStep (switched, 0, 100)) + ", usually up to " + juce::String (usual));
        }
    }

    // One that has no switch won't be turned off by a file.
    {
        GalliumAudioProcessor processor;
        const juce::String text = R"({ "version": 10, "nodes": [ { "id": "c", "type": "Comment", "properties": { "off": true } } ], "connections": [] })";
        const auto parsed = gallium::Project::load (text, {});
        expect (! parsed.success, "a Comment can be turned off");
    }
    return ok;
}
