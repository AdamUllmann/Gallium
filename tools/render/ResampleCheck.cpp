#include <JuceHeader.h>

#include "ResampleCheck.h"
#include "PluginProcessor.h"
#include "Graph/Arrange.h"
#include "Graph/PatchLibrary.h"
#include "Graph/NodeTypes.h"
#include "Graph/Recordings.h"
#include "Graph/Resample.h"
#include "Nodes/DelayNode.h"
#include "Nodes/MathNode.h"
#include "Nodes/MidiInNode.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/RandomNode.h"
#include "Nodes/SamplerNode.h"
#include "Nodes/SubgraphNode.h"

#include <atomic>
#include <cmath>
#include <iostream>
#include <memory>
#include <thread>

using namespace gallium;

namespace
{
    constexpr double rate = 48000.0, bpm = 140.0;
    constexpr int block = 512;
    const int bar = juce::roundToInt (4.0 * 60.0 / bpm * rate);

    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "resample check: " << what << "\n";
            ok = false;
        }
    }

    /** The plugin, played by a host at 140. */
    struct Host : juce::AudioPlayHead
    {
        Host()
        {
            plugin.getRecordings().setTempo (bpm);
            plugin.setPlayHead (this);
            plugin.prepareToPlay (rate, block);
        }

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (tempo);
            info.setPpqPosition (seconds * tempo / 60.0);
            info.setIsPlaying (true);
            return info;
        }

        /** Opens a patch as the host opening its project does. */
        void open (const juce::String& state)
        {
            juce::MemoryBlock data;
            juce::MemoryOutputStream (data, false).writeString (state);
            plugin.setStateInformation (data.getData(), (int) data.getSize());
            expect (plugin.getUnopenedStateReason().isEmpty(), "a patch wouldn't open: " + plugin.getUnopenedStateReason());
        }

        juce::String save()
        {
            juce::MemoryBlock data;
            plugin.getStateInformation (data);
            return juce::MemoryInputStream (data, false).readString();
        }

        /** From the start of the song: a note held for `held` samples, then let go. */
        juce::AudioBuffer<float> play (std::vector<int> notes, int held, int length, int channel = 1)
        {
            plugin.reset();
            juce::AudioBuffer<float> all (2, length);
            for (int at = 0; at < length; at += block)
            {
                const int n = juce::jmin (block, length - at);
                juce::AudioBuffer<float> piece (all.getArrayOfWritePointers(), 2, at, n);
                juce::MidiBuffer midi;
                for (const int note : notes)
                {
                    if (at == 0)
                        midi.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) 100), 0);
                    if (held >= at && held < at + n)
                        midi.addEvent (juce::MidiMessage::noteOff (channel, note), held - at);
                }
                seconds = at / rate;
                plugin.processBlock (piece, midi);
            }
            return all;
        }
        juce::AudioBuffer<float> play (int note) { return play ({ note }, bar * 2, bar); }

        Node* find (const juce::String& id) { return plugin.graph.findNode (id); }
        Node* audioOut()
        {
            for (auto& n : plugin.graph.getNodes())
                if (dynamic_cast<AudioOutputNode*> (n.get()) != nullptr)
                    return n.get();
            return nullptr;
        }

        /** What Resample on Audio Out does. */
        SamplerNode& resampleAll (int key)
        {
            return put (plugin.graph, resample::soundInto (*audioOut(), 0), key);
        }

        SamplerNode& put (NodeGraph& graph, const resample::Sound& sound, int key)
        {
            auto& sampler = resample::insertSampler (graph, sound, key);
            resample::playInstead (sound, sampler);
            settle();
            return sampler;
        }

        void settle()
        {
            plugin.getRecordings().makeNow();
            plugin.notifyGraphChanged();
        }

        /** Lets the background catch up, as it does while a window's open. */
        bool wait (int ms = 3000)
        {
            for (int waited = 0; waited < ms; waited += 5)
            {
                juce::Timer::callPendingTimersSynchronously();
                if (plugin.getRecordings().isUpToDate())
                    return true;
                juce::Thread::sleep (5);
            }
            return false;
        }

        GalliumAudioProcessor plugin;
        double seconds = 0.0, tempo = bpm;
    };

    double levelOf (const juce::AudioBuffer<float>& a, int from = 0, int to = -1)
    {
        double sum = 0.0;
        const int end = to < 0 ? a.getNumSamples() : to;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = from; i < end; ++i)
                sum += juce::square ((double) a.getSample (ch, i));
        return 10.0 * std::log10 (juce::jmax (1.0e-20, sum / juce::jmax (1, 2 * (end - from))));
    }

    /** How far apart two are, in dB below the first; the first 10 ms (each note's click guard) aside. */
    double apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int to = -1)
    {
        juce::AudioBuffer<float> d (a);
        for (int ch = 0; ch < 2; ++ch)
            d.addFrom (ch, 0, b, ch, 0, juce::jmin (a.getNumSamples(), b.getNumSamples()), -1.0f);
        return levelOf (d, 480, to) - levelOf (a, 480, to);
    }

    juce::String demo (const juce::String& name)
    {
        for (const auto& p : patches::demos())
            if (p.name == name)
                return p.builtInText;
        expect (false, "there's no " + name);
        return {};
    }

    void setNumber (Node& n, const juce::String& input, float value)
    {
        for (auto& in : n.inputs)
            if (in->name == input)
                in->constantValue = value;
    }

    // -- the checks ----------------------------------------------------------

    void playsTheSame()
    {
        for (const auto* name : { "FM Growl", "Boom 808", "Hyper Supersaw", "Velvet Strings", "Tine Keys" })
        {
            Host live, recorded;
            live.open (demo (name));
            recorded.open (demo (name));
            auto& sampler = recorded.resampleAll (41);
            expect (sampler.hasRecording() && sampler.rootNote.load() == 41, juce::String (name) + ": there's no recording");

            const auto a = live.play (41), b = recorded.play (41);
            expect (levelOf (a) > -50.0, juce::String (name) + " is silent to begin with");
            const double alike = juce::String (name) == "Boom 808" ? -50.0 : -60.0; // the click in that one is noise, new every time it's played
            expect (apart (a, b) < alike, juce::String (name) + ": the recording is " + juce::String (apart (a, b), 1) + " dB off at its own key");

            // Reopened in a project of its own.
            const auto saved = recorded.save();
            expect (! saved.contains ("\"recordings\"") && ! saved.contains ("\"recording\""), juce::String (name) + ": a linked recording was saved");
            const int version = juce::String (name) == "FM Growl" ? 9 : 8; // that one has an Oscillator's Phase in it too
            expect ((int) juce::JSON::parse (saved).getProperty ("version", 0) == version, juce::String (name) + ": the file's version should be " + juce::String (version));
            Host reopened;
            reopened.open (saved);
            const auto c = reopened.play (41);
            expect (apart (b, c) < -100.0, juce::String (name) + ": reopened, it's " + juce::String (apart (b, c), 1) + " dB off");
        }
    }

    void playsByKey()
    {
        // A sine an octave up from where it was recorded is twice as high.
        Host host;
        host.open (R"({ "nodes": [ { "id": "midi", "type": "MidiIn" }, { "id": "osc", "type": "Oscillator", "properties": { "waveform": "sine", "volume": 1 } }, { "id": "out", "type": "AudioOutput" } ],
                        "connections": [ { "from": "midi.MIDI", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "out.Left" }, { "from": "osc.Out", "to": "out.Right" } ] })");
        auto& sampler = host.resampleAll (48);
        expect (sampler.recordRight.mode.load() != InputSourceMode::connection, "the same sound on both sides was recorded twice");
        const auto cyclesIn = [] (const juce::AudioBuffer<float>& a)
        {
            int up = 0;
            for (int i = 4801; i < 4800 + 24000; ++i)
                up += a.getSample (0, i - 1) < 0.0f && a.getSample (0, i) >= 0.0f ? 1 : 0;
            return up * 2;
        };
        for (const auto& [key, hz] : { std::pair<int, int> { 48, 131 }, { 60, 262 }, { 36, 65 }, { 91, 1568 } })
            expect (std::abs (cyclesIn (host.play (key)) - hz) <= 3, "key " + juce::String (key) + " plays " + juce::String (cyclesIn (host.play (key))) + " Hz, not " + juce::String (hz));

        // Between the samples it's a clean curve: played an octave down, little but the sine is left.
        const auto low = host.play (36);
        double re = 0.0, im = 0.0, all = 0.0;
        const double w = juce::MathConstants<double>::twoPi * 440.0 * std::pow (2.0, (36 - 69) / 12.0) / rate;
        const int n = juce::roundToInt (std::floor (40000.0 * w / juce::MathConstants<double>::twoPi) * juce::MathConstants<double>::twoPi / w);
        for (int i = 0; i < n; ++i)
        {
            const double v = low.getSample (0, 4800 + i);
            re += v * std::cos (w * i); im += v * std::sin (w * i); all += v * v;
        }
        const double sine = 2.0 * (re * re + im * im) / n;
        expect (10.0 * std::log10 (juce::jmax (1.0e-20, all - sine) / all) < -70.0, "a sine played an octave down isn't clean: " + juce::String (10.0 * std::log10 (juce::jmax (1.0e-20, all - sine) / all), 1) + " dB");
    }

    void followsWhatsBehindIt()
    {
        Host live, host;
        live.open (demo ("FM Growl"));
        host.open (demo ("FM Growl"));
        auto& first = host.resampleAll (41);

        // Then a Filter, and that recorded too.
        auto& filter = host.plugin.graph.addNode (createNode (NodeType::filter, "after"));
        for (auto* in : resample::soundInto (*host.audioOut(), 0).into)
        {
            in->sourceNode = &filter;
            in->sourceOutputIndex = 0;
        }
        host.plugin.graph.connect (first.id, 0, filter.id, 0);
        auto& second = host.resampleAll (41);
        expect (first.hasRecording() && second.hasRecording() && first.id != second.id, "it couldn't be resampled twice");
        const auto before = host.play (41);

        // What's behind the first is only for the recording now, and so is the Filter.
        expect (filter.idle && host.find ("sub") != nullptr && ! second.idle && ! first.idle == false, "the wrong nodes are left out");
        for (auto& n : host.plugin.graph.getNodes())
        {
            const bool plays = n.get() == &second || n.get() == host.audioOut() || dynamic_cast<MidiInNode*> (n.get()) != nullptr;
            expect (n->idle != plays || n->displayName == "Comment", n->id + (plays ? " should play" : " needn't play"));
        }

        // A macro turned by hand, behind both.
        const auto firstMade = first.madeFrom, secondMade = second.madeFrom;
        auto& macro = *host.plugin.graph.getMacros().front();
        auto* parameter = host.plugin.macroParameterPool.getParameter (macro.hostSlot);
        parameter->setValueNotifyingHost (0.1f); // the host's automation, first
        (void) host.play (41);
        expect (host.plugin.getRecordings().isUpToDate() && first.madeFrom == firstMade, "automation remade a recording");

        macro.byHand = 0.1f; // what turning its knob does as well
        expect (! host.plugin.getRecordings().isUpToDate(), "a macro turned by hand went unnoticed");
        expect (host.wait(), "a recording wasn't remade in the background");
        expect (first.madeFrom != firstMade && second.madeFrom != secondMade, "turning a macro remade only some of them");
        const auto after = host.play (41);
        expect (apart (before, after) > -20.0, "turning a macro didn't change the sound");

        // The same as if it had been like that all along.
        for (auto& m : live.plugin.graph.getMacros())
            if (m->id == macro.id)
            {
                m->byHand = 0.1f;
                live.plugin.macroParameterPool.setValueFromUI (m->hostSlot, 0.1f);
            }
        live.resampleAll (41);
        const auto alone = live.play (41);
        auto* firstOnly = host.plugin.graph.findNode (first.id);
        for (int side = 0; side < 2; ++side)
        {
            host.audioOut()->inputs[(size_t) side]->sourceOutputIndex = side;
            host.audioOut()->inputs[(size_t) side]->sourceNode = firstOnly;
        }
        host.settle();
        expect (apart (alone, host.play (41)) < -60.0, "a remade recording isn't what a new one would be: " + juce::String (apart (alone, host.play (41)), 1) + " dB");

        // Turned by the host afterwards, saved and opened again: still what it was made at.
        parameter->setValueNotifyingHost (0.9f);
        const auto sound = host.play (41);
        Host reopened;
        reopened.open (host.save());
        expect (apart (sound, reopened.play (41)) < -60.0, "reopening a project with an automated macro changed a recording");

        // The tempo: it's a bar long.
        const int frames = first.getCurrentSample()->numFrames;
        host.tempo = 70.0;
        (void) host.play (41);
        for (int waited = 0; waited < 4000 && first.getCurrentSample()->numFrames == frames; waited += 20)
        {
            (void) host.wait();
            juce::Thread::sleep (20);
        }
        expect (std::abs (first.getCurrentSample()->numFrames - frames * 2) <= 2, "the tempo halved and a bar's recording didn't get twice as long");
    }

    void staysWhenUnplugged()
    {
        Host host;
        host.open (demo ("FM Growl"));
        auto& sampler = host.resampleAll (41);
        const auto before = host.play (41);
        host.plugin.undoHistory.reset (host.plugin.project.toUndoSnapshotText());

        // Everything behind it deleted.
        juce::StringArray others;
        for (auto& n : host.plugin.graph.getNodes())
            if (n.get() != &sampler && n.get() != host.audioOut() && dynamic_cast<MidiInNode*> (n.get()) == nullptr)
                others.add (n->id);
        for (const auto& id : others)
            host.plugin.graph.removeNode (id);
        host.settle();
        expect (! sampler.isLinked() && sampler.getRecordingId().length() == 16, "unplugged, a recording isn't kept");
        expect (apart (before, host.play (41)) < -90.0, "unplugged, a recording changed");
        const auto kept = host.plugin.project.toUndoSnapshotText();
        host.plugin.undoHistory.observe (kept, true, true);
        expect (! kept.contains ("\"flac\""), "undo's steps hold the sound itself");

        const auto saved = host.save();
        expect (saved.contains ("\"flac\"") && (int) juce::JSON::parse (saved).getProperty ("version", 0) == 8, "a kept recording wasn't saved");
        {
            Host reopened;
            reopened.open (saved);
            expect (apart (before, reopened.play (41)) < -90.0, "reopened, a kept recording is different");
            expect (reopened.save().contains ("\"flac\""), "saved again, a kept recording is lost");
        }

        // Deleted, nothing else playing it, and back again.
        const auto id = sampler.getRecordingId();
        host.plugin.graph.removeNode (sampler.id);
        host.settle();
        host.plugin.undoHistory.observe (host.plugin.project.toUndoSnapshotText(), true, true);
        for (int i = 0; i < 3; ++i)
            (void) host.play (41); // so the engine has let go of it too
        juce::Timer::callPendingTimersSynchronously();
        const auto current = host.plugin.undoHistory.getCurrent();
        const auto target = host.plugin.undoHistory.undo();
        expect (host.plugin.restoreUndoSnapshot (current, target), "undo failed");
        expect (recordings::find (id) != nullptr && apart (before, host.play (41)) < -90.0, "undo brought back a Sampler without its recording");

        // And all the way back, to where it was linked.
        const auto now = host.plugin.project.toUndoSnapshotText();
        host.plugin.undoHistory.restored (now);
        expect (host.plugin.restoreUndoSnapshot (now, host.plugin.undoHistory.undo()) && resample::findLinked (host.plugin.graph).size() == 1, "undo didn't plug it back in");
        expect (apart (before, host.play (41)) < -90.0, "undone to where it was linked, it's different");
    }

    void insideSubgraphs()
    {
        // A graph with a knob and a MIDI socket, used twice, the knob set differently.
        const auto text = R"({ "format": "gallium-project", "name": "Two",
          "graphs": { "voice": { "name": "Voice",
            "nodes": [ { "id": "notes", "type": "GraphInput", "properties": { "name": "MIDI", "midi": true, "order": 0 } },
                       { "id": "osc", "type": "Oscillator", "properties": { "waveform": "saw", "volume": 1 } },
                       { "id": "filter", "type": "Filter", "properties": { "cutoff": 500 } },
                       { "id": "left", "type": "GraphOutput", "properties": { "name": "Left", "order": 0 } },
                       { "id": "right", "type": "GraphOutput", "properties": { "name": "Right", "order": 1 } } ],
            "connections": [ { "from": "notes.Out", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "filter.Audio In" }, { "from": "filter.Out", "to": "left.In" }, { "from": "filter.Out", "to": "right.In" } ],
            "macros": [ { "id": "m", "name": "Bright", "value": 0.5, "targets": [ { "node": "filter", "input": "Cutoff", "min": 100, "max": 8000 } ] } ] } },
          "root": { "nodes": [ { "id": "midi", "type": "MidiIn", "properties": { "channel": 3, "transpose": 12 } },
                               { "id": "a", "type": "Subgraph", "properties": { "graph": "voice", "bright": 0.1 } },
                               { "id": "b", "type": "Subgraph", "properties": { "graph": "voice", "bright": 0.9 } },
                               { "id": "out", "type": "AudioOutput" } ],
            "connections": [ { "from": "midi.MIDI", "to": "a.MIDI" }, { "from": "midi.MIDI", "to": "b.MIDI" }, { "from": "a.Left", "to": "out.Left" }, { "from": "b.Left", "to": "out.Right" } ] } })";
        Host live, host;
        live.open (text);
        host.open (text);

        const std::vector<int> key { 41 };
        const auto a = live.play (key, bar * 2, bar, 3);
        expect (levelOf (a) > -40.0, "the subgraph test is silent");

        // Inside both of them, as if resampled in one and saved.
        std::vector<SamplerNode*> samplers;
        for (const auto* id : { "a", "b" })
        {
            auto* sub = dynamic_cast<SubgraphNode*> (host.find (id));
            auto& inner = sub->getInnerGraph();
            const auto sound = resample::soundFrom (inner, *inner.findNode ("filter"), 0);
            expect (sound.into.size() == 2 && resample::whyNot (host.plugin.project, { id }, sound).isEmpty(), "a sound in a subgraph can't be resampled");
            samplers.push_back (&host.put (inner, sound, 53));
            expect (samplers.back()->midiInput.mode.load() == InputSourceMode::connection && samplers.back()->rootNote.load() == 53, "in a subgraph, a Sampler isn't wired to the MIDI input");
        }
        host.settle();
        expect (samplers[0]->hasRecording() && samplers[1]->hasRecording() && samplers[0]->madeFrom != samplers[1]->madeFrom, "two of the same graph with their knobs apart share a recording");
        expect (apart (a, host.play (key, bar * 2, bar, 3)) < -60.0, "recorded in subgraphs, it's " + juce::String (apart (a, host.play (key, bar * 2, bar, 3)), 1) + " dB off");

        // The knob outside.
        auto* sub = dynamic_cast<SubgraphNode*> (host.find ("a"));
        const auto was = samplers[0]->madeFrom, other = samplers[1]->madeFrom;
        setNumber (*sub, "Bright", 0.6f);
        expect (host.wait() && samplers[0]->madeFrom != was && samplers[1]->madeFrom == other, "a knob on a Subgraph node remade the wrong recording");

        // Recorded from outside, through the MIDI In that transposes, on its channel.
        Host outside;
        outside.open (text);
        auto& sampler = outside.resampleAll (41);
        expect (sampler.rootNote.load() == 53, "the key wasn't transposed as the MIDI In does");
        expect (apart (a, outside.play (key, bar * 2, bar, 3)) < -60.0, "through a MIDI In that transposes, it's " + juce::String (apart (a, outside.play (key, bar * 2, bar, 3)), 1) + " dB off");

        Host reopened;
        reopened.open (outside.save());
        expect (apart (a, reopened.play (key, bar * 2, bar, 3)) < -60.0, "a recording of two subgraphs isn't the same reopened");
    }

    void knowsWhetherKeysMatter()
    {
        const auto played = [] (const juce::String& before, const juce::String& cables)
        {
            return R"({ "format": "gallium-project", "version": 8, "root": { "nodes": [ { "id": "out", "type": "AudioOutput" }, )" + before + R"( ], "connections": [ )" + cables + " ] } }";
        };

        // What goes on by itself is the same at any key, so the last one played isn't its note.
        Host drone;
        drone.open (played (R"({ "id": "osc", "type": "Oscillator", "properties": { "volume": 0.5 } })", R"({ "from": "osc.Out", "to": "out.Left" })"));
        auto& on = drone.resampleAll (41);
        expect (on.hasRecording() && ! on.recordingHearsNotes && on.rootNote.load() == SamplerNode::midiRootNote, "a drone was recorded at a key");

        Host keys;
        keys.open (demo ("FM Growl"));
        auto& growl = keys.resampleAll (41);
        expect (growl.recordingHearsNotes && growl.rootNote.load() == 41, "what keys play wasn't recorded at one");

        // Nor does it matter how far in the MIDI In is.
        Host inside;
        inside.open (R"({ "format": "gallium-project", "version": 8, "graphs": { "tone": {
            "nodes": [ { "id": "midi", "type": "MidiIn" }, { "id": "osc", "type": "Oscillator", "properties": { "volume": 0.5 } }, { "id": "go", "type": "GraphOutput", "properties": { "name": "Out" } } ],
            "connections": [ { "from": "midi.MIDI", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "go.In" } ] } },
            "root": { "nodes": [ { "id": "out", "type": "AudioOutput" }, { "id": "sub", "type": "Subgraph", "properties": { "graph": "tone" } } ],
            "connections": [ { "from": "sub.Out", "to": "out.Left" } ] } })");
        auto& tone = inside.resampleAll (41);
        expect (tone.recordingHearsNotes && tone.rootNote.load() == 41, "a subgraph with its own MIDI In wasn't recorded at a key");
        expect (levelOf (inside.play (std::vector<int> {}, 0, bar)) > -30.0, "nor does what was recorded of it play");

        // Any sample plays as it is from its root note, and up and down from there.
        const auto flute = [&played] (int root)
        {
            return played (R"({ "id": "midi", "type": "MidiIn" }, { "id": "s", "type": "Sampler", "properties": { "sample": "Tape Flute", "gate": true, "retrigger": true, "root": )" + juce::String (root) + " } }",
                           R"({ "from": "midi.MIDI", "to": "s.MIDI" }, { "from": "s.Left", "to": "out.Left" }, { "from": "s.Right", "to": "out.Right" })");
        };
        Host middle, low;
        middle.open (flute (SamplerNode::midiRootNote));
        low.open (flute (43));
        for (const int up : { -7, 0, 5 })
        {
            const auto a = middle.play (SamplerNode::midiRootNote + up);
            expect (levelOf (a) > -50.0 && apart (a, low.play (43 + up)) < -100.0, "with its root note moved, a sample is different " + juce::String (up) + " semitones from it");
        }

        // An older Gallium would play it at the wrong pitch, so it has to turn it down. At middle C it needn't.
        const auto saved = low.save();
        Host reopened;
        reopened.open (saved);
        auto* sampler = dynamic_cast<SamplerNode*> (reopened.find ("s"));
        expect (sampler != nullptr && sampler->rootNote.load() == 43, "a sample's root note wasn't saved");
        expect ((int) juce::JSON::parse (saved)["version"] == 8 && (int) juce::JSON::parse (middle.save())["version"] < 8, "a root note is saved in the wrong version of the file");
    }

    void playsChords()
    {
        Host live, host;
        live.open (demo ("Tine Keys")); // a voice box
        host.open (demo ("Tine Keys"));
        auto& sampler = host.resampleAll (60);
        expect (sampler.polyMode.load(), "a patch that plays chords became one that can't");
        const auto chord = host.play ({ 60, 64, 67 }, bar / 2, bar);
        const auto one = host.play ({ 60 }, bar / 2, bar);
        expect (levelOf (chord, 480, bar / 2) > levelOf (one, 480, bar / 2) + 2.0, "three keys are no louder than one");
        expect (levelOf (chord, bar / 2 + 2400) < -100.0, "notes go on after their keys are let go");

        // Between the box and what it plays, it's in the box: still a voice for each note.
        Host boxed;
        boxed.open (demo ("Tine Keys"));
        auto& graph = boxed.plugin.graph;
        expect (! graph.voiceBoxes.empty(), "Tine Keys has no voice box");
        for (auto* n : graph.nodesInVoiceBox (graph.voiceBoxes.front()))
        {
            const auto sound = resample::soundFrom (graph, *n, 0);
            auto* osc = dynamic_cast<OscillatorNode*> (n);
            if (osc == nullptr || osc->midiInput.mode.load() != InputSourceMode::connection || sound.into.empty())
                continue;
            auto& inBox = boxed.put (graph, sound, 60);
            const auto members = graph.nodesInVoiceBox (graph.voiceBoxes.front());
            expect (std::find (members.begin(), members.end(), &inBox) != members.end(), "a Sampler after a node in a voice box isn't in it");
            auto* first = inBox.recordLeft.sourceNode.load();
            expect (first == n, "it records something else");
            break;
        }
        boxed.settle();
        expect (apart (live.play ({ 60 }, bar * 2, bar), boxed.play ({ 60 }, bar * 2, bar)) < -40.0, "resampled inside a voice box, it's different");
    }

    void refusesWhatItCant()
    {
        Host host;
        host.open (R"({ "nodes": [ { "id": "midi", "type": "MidiIn" }, { "id": "in", "type": "AudioInput" }, { "id": "add", "type": "Math", "properties": { "operation": "add" } },
                                   { "id": "echo", "type": "Delay", "properties": { "timemode": "ms", "time": 100 } }, { "id": "less", "type": "Math", "properties": { "operation": "multiply", "b": 0.5 } },
                                   { "id": "osc", "type": "Oscillator", "properties": { "volume": 0.5 } }, { "id": "out", "type": "AudioOutput" } ],
                        "connections": [ { "from": "midi.MIDI", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "add.A" }, { "from": "add.Result", "to": "echo.In" }, { "from": "echo.Out", "to": "less.A" }, { "from": "less.Result", "to": "add.B" },
                                         { "from": "add.Result", "to": "out.Left" }, { "from": "add.Result", "to": "out.Right" } ] })");
        auto& graph = host.plugin.graph;
        const auto why = [&] (const char* id) { return resample::whyNot (host.plugin.project, {}, resample::soundFrom (graph, *graph.findNode (id), 0)); };
        expect (why ("midi").isNotEmpty() && why ("in").isNotEmpty() && why ("add").isEmpty(), "it says the wrong things can be resampled");

        // An echo's loop stays as it is.
        const auto before = host.play (48);
        auto& sampler = host.put (graph, resample::soundFrom (graph, *graph.findNode ("add"), 0), 48);
        expect (graph.findNode ("echo")->inputs[0]->sourceNode.load() == graph.findNode ("add"), "resampling an echo took its loop apart");
        expect (sampler.recordingState == SamplerNode::RecordingState::ready && apart (before, host.play (48)) < -60.0, "an echo's recording is different");

        // Fed back into itself, it can't be made.
        graph.connect (sampler.id, 0, "osc", 5);
        host.settle();
        expect (sampler.recordingState == SamplerNode::RecordingState::goesRound, "a recording made from itself wasn't noticed");
        graph.disconnect ("osc", 5);
        host.settle();
        expect (sampler.recordingState == SamplerNode::RecordingState::ready, "and it isn't fine again once that's undone");
    }

    void isTheSameEveryTime()
    {
        const auto text = R"({ "nodes": [ { "id": "midi", "type": "MidiIn" }, { "id": "noise", "type": "Random" }, { "id": "env", "type": "Envelope" }, { "id": "vca", "type": "Math", "properties": { "operation": "multiply" } }, { "id": "out", "type": "AudioOutput" } ],
                                "connections": [ { "from": "midi.MIDI", "to": "env.MIDI" }, { "from": "noise.Out", "to": "vca.A" }, { "from": "env.Out", "to": "vca.B" }, { "from": "vca.Result", "to": "out.Left" }, { "from": "vca.Result", "to": "out.Right" } ] })";
        Host first, second;
        first.open (text);
        second.open (text);
        auto& sampler = first.resampleAll (60);
        second.resampleAll (60);
        const auto a = first.play (60);
        expect (apart (a, second.play (60)) < -100.0, "noise recorded twice comes out different");
        sampler.recordTake = 1;
        first.settle();
        expect (apart (a, first.play (60)) > -6.0, "another take of noise is the same as the last");
    }

    void loopsWithoutAClick()
    {
        // A sine that doesn't fit a bar: where it goes round, no step bigger than the wave's own.
        Host host;
        host.open (R"({ "nodes": [ { "id": "midi", "type": "MidiIn" }, { "id": "osc", "type": "Oscillator", "properties": { "waveform": "sine", "volume": 1 } }, { "id": "out", "type": "AudioOutput" } ],
                        "connections": [ { "from": "midi.MIDI", "to": "osc.MIDI" }, { "from": "osc.Out", "to": "out.Left" }, { "from": "osc.Out", "to": "out.Right" } ] })");
        host.resampleAll (45);
        const auto played = host.play ({ 45 }, bar * 4, bar * 3);
        float own = 0.0f, joined = 0.0f;
        for (int i = 4800; i < bar * 3 - 1; ++i)
        {
            const float step = std::abs (played.getSample (0, i + 1) - played.getSample (0, i));
            (i < bar - 480 ? own : joined) = juce::jmax (i < bar - 480 ? own : joined, step);
        }
        expect (joined < own * 1.5f, "it clicks where it loops: a step of " + juce::String (joined, 4) + " where the wave's biggest is " + juce::String (own, 4));
        expect (levelOf (played, bar * 2) > levelOf (played, 4800, bar) - 1.0, "it dies away when it loops");
    }

    void keepsWhatWasHeard()
    {
        // Two notes, and the second made into a Sampler: its key plays it again.
        Host host;
        host.open (demo ("FM Growl"));
        host.plugin.getHeard().startListening();
        (void) host.play ({ 36 }, bar / 4, bar / 2);
        const auto before = host.play ({ 41 }, bar * 2, bar);
        const auto take = host.plugin.getHeard().take();
        const auto& pieces = take->getPieces();
        expect (pieces.size() == 2 && pieces.back().keys == std::vector<int> { 41 }, "the notes that were played weren't heard");
        if (pieces.empty())
            return;

        const auto sound = take->getSound (pieces.back().range);
        auto& graph = host.plugin.graph;
        auto* sampler = sound != nullptr ? resample::insertKept (host.plugin.project, graph, *sound, take->keyFor (pieces.back().range)) : nullptr;
        expect (sampler != nullptr, "what was heard couldn't be made into a Sampler");
        if (sampler == nullptr)
            return;
        host.settle();
        expect (! sampler->isLinked() && ! sampler->loop.load() && sampler->rootNote.load() == 41 && sampler->midiInput.mode.load() == InputSourceMode::connection, "the Sampler isn't set up right");
        expect (host.audioOut()->inputs[0]->sourceNode.load() == sampler && host.audioOut()->inputs[1]->sourceNode.load() == sampler, "the Sampler isn't what's heard");
        const auto again = host.play ({ 41 }, bar * 2, bar);
        expect (apart (before, again, bar - 960) < -80.0, "a kept note is " + juce::String (apart (before, again, bar - 960), 1) + " dB off");
        Host reopened;
        reopened.open (host.save());
        expect (apart (again, reopened.play ({ 41 }, bar * 2, bar)) < -90.0, "reopened, a kept note is different");

        // Of something else: into a patch that passes its input on, one with nothing wired up, and a drone.
        Host effect;
        effect.open (R"({ "nodes": [ { "id": "in", "type": "AudioInput" }, { "id": "out", "type": "AudioOutput" } ],
                          "connections": [ { "from": "in.Left", "to": "out.Left" }, { "from": "in.Right", "to": "out.Right" } ] })");
        const auto outAt = effect.audioOut()->editorPosition;
        auto* aside = resample::insertKept (effect.plugin.project, effect.plugin.graph, *sound, 50);
        effect.settle();
        expect (aside != nullptr && effect.audioOut()->inputs[0]->sourceNode.load() == effect.find ("in") && ! aside->loop.load() && ! aside->playOnLoad.load(), "a kept sound took the place of an effect's input");
        expect (aside != nullptr && effect.audioOut()->editorPosition == outAt && aside->editorPosition.y > roughBounds (*effect.find ("in")).getBottom()
                    && aside->editorPosition.y > roughBounds (*effect.audioOut()).getBottom() && aside->rootNote.load() == 50, "a kept sound isn't under an effect");

        Host empty;
        empty.open (R"({ "nodes": [ { "id": "midi", "type": "MidiIn" }, { "id": "out", "type": "AudioOutput" } ], "connections": [] })");
        expect (resample::insertKept (empty.plugin.project, empty.plugin.graph, *sound, 41) != nullptr, "a kept sound can't go in an empty patch");
        empty.settle();
        expect (apart (again, empty.play ({ 41 }, bar * 2, bar)) < -90.0, "in an empty patch, a kept note is different");

        Host drone;
        drone.open (R"({ "nodes": [ { "id": "osc", "type": "Oscillator", "properties": { "volume": 0.5 } }, { "id": "out", "type": "AudioOutput" } ],
                         "connections": [ { "from": "osc.Out", "to": "out.Left" }, { "from": "osc.Out", "to": "out.Right" } ] })");
        auto* on = resample::insertKept (drone.plugin.project, drone.plugin.graph, *sound, 60);
        drone.settle();
        expect (on != nullptr && on->loop.load() && on->playOnLoad.load(), "in place of a drone, a kept sound doesn't go on");
    }

    void survivesBadFiles()
    {
        Host host;
        for (const auto* recordings : { "5", "[]", "{ \"0123456789abcdef\": 3 }", "{ \"0123456789abcdef\": { \"flac\": \"////\", \"rate\": -1, \"after\": 99999999 } }",
                                        "{ \"0123456789abcdef\": { \"flac\": \"ZkxhQwAAACI=\", \"peak\": 1e99 } }" })
        {
            host.open ("{ \"format\": \"gallium-project\", \"version\": 8, \"recordings\": " + juce::String (recordings)
                       + ", \"root\": { \"nodes\": [ { \"id\": \"s\", \"type\": \"Sampler\", \"properties\": { \"recording\": \"0123456789abcdef\", \"root\": 40, \"playonload\": true } }, { \"id\": \"out\", \"type\": \"AudioOutput\" } ],"
                         " \"connections\": [ { \"from\": \"s.Left\", \"to\": \"out.Left\" } ] } }");
            auto* sampler = dynamic_cast<SamplerNode*> (host.find ("s"));
            expect (sampler != nullptr && levelOf (host.play (40)) < -100.0, "a damaged recording made a sound, or lost the patch");
            expect (sampler != nullptr && sampler->getRecordingId() == "0123456789abcdef" && host.save().contains ("0123456789abcdef"), "a missing recording's id was lost");
        }
    }
}

namespace
{
    /** Some hosts restore a project on a thread of their own, while the message
        thread looks through the patch in its own time. */
    void opensOnAnotherThread()
    {
        Host first;
        first.open (demo ("Velvet Strings"));
        first.resampleAll (48);
        const auto state = first.save();
        const auto before = first.play (48);

        Host host;
        std::atomic<bool> done { false };
        std::thread loader ([&]
        {
            for (int i = 0; i < 30; ++i)
                host.open (state);
            done = true;
        });
        while (! done)
            juce::Timer::callPendingTimersSynchronously();
        loader.join();
        expect (host.wait() && apart (before, host.play (48)) < -100.0, "a project restored on another thread sounds different");
    }
}

bool checkResampling()
{
    playsTheSame();
    playsByKey();
    followsWhatsBehindIt();
    staysWhenUnplugged();
    insideSubgraphs();
    playsChords();
    knowsWhetherKeysMatter();
    refusesWhatItCant();
    isTheSameEveryTime();
    loopsWithoutAClick();
    keepsWhatWasHeard();
    survivesBadFiles();
    opensOnAnotherThread();
    return ok;
}
