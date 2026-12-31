#include <JuceHeader.h>

#include "UnisonCheck.h"
#include "PluginProcessor.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/SamplerNode.h"

#include <iostream>

namespace
{
    constexpr double rate = 48000.0;

    juce::String patch (const juce::String& nodes, const juce::String& cables, int version = 10)
    {
        return R"({ "format": "gallium-project", "version": )" + juce::String (version) + R"(, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
            { "id": "midi", "type": "MidiIn" }, { "id": "out", "type": "AudioOutput" }, )" + nodes + R"( ], "connections": [ )" + cables + " ] } }";
    }

    juce::String cable (const juce::String& from, const juce::String& to) { return R"({ "from": ")" + from + R"(", "to": ")" + to + R"(" })"; }

    struct Player
    {
        explicit Player (const juce::String& text, int size = 480) : blockSize (size)
        {
            processor.setRateAndBufferSizeDetails (rate, blockSize);
            processor.prepareToPlay (rate, blockSize);
            juce::MemoryBlock state;
            juce::MemoryOutputStream (state, false).writeString (text);
            processor.setStateInformation (state.getData(), (int) state.getSize());
        }

        /** Plays `keys`, held from then on, for `samples`. */
        juce::AudioBuffer<float> play (const std::vector<int>& keys, int samples)
        {
            juce::AudioBuffer<float> all (2, samples);
            all.clear();
            for (int at = 0; at < samples; at += blockSize)
            {
                juce::MidiBuffer midi;
                if (at == 0)
                    for (const int key : keys)
                        midi.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 0);
                juce::AudioBuffer<float> block (all.getArrayOfWritePointers(), 2, at, juce::jmin (blockSize, samples - at));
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
        const int blockSize;
    };

    /** The most two sounds differ by, on either side. */
    float apart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int sideOfB0 = 0, int sideOfB1 = 1)
    {
        float most = 0.0f;
        for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
            most = juce::jmax (most, std::abs (a.getSample (0, i) - b.getSample (sideOfB0, i)), std::abs (a.getSample (1, i) - b.getSample (sideOfB1, i)));
        return most;
    }

    double levelOf (const juce::AudioBuffer<float>& sound, int side)
    {
        const int from = 4800;
        return juce::Decibels::gainToDecibels ((double) sound.getRMSLevel (side, from, sound.getNumSamples() - from));
    }
}

bool checkUnison()
{
    bool ok = true;
    const auto expect = [&ok] (bool condition, const juce::String& what)
    {
        if (! condition)
            std::cerr << "unison check: " << what << "\n";
        ok = ok && condition;
    };

    // -- One stereo cable against two mono ones ------------------------------
    {
        auto noise = std::make_shared<gallium::SamplerNode::LoadedSample>();
        noise->sampleRate = rate;
        noise->numFrames = (int) rate;
        noise->numChannels = 2;
        noise->recording = true;
        noise->buffer.setSize (2, noise->numFrames);
        juce::Random random (7);
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < noise->numFrames; ++i)
                noise->buffer.setSample (side, i, 0.4f * (2.0f * random.nextFloat() - 1.0f));

        struct Through { const char* type; const char* properties; const char* input; };
        for (const auto& t : std::initializer_list<Through> {
                 { "Filter", R"("cutoff": 900, "resonance": 3, "slope": 24, "filtertype": "lowpass")", "Audio In" },
                 { "Filter", R"("cutoff": 700, "resonance": 1, "slope": 18, "filtertype": "highpass")", "Audio In" },
                 { "Filter", R"("cutoff": 1500, "resonance": 2, "slope": 6, "filtertype": "lowpass")", "Audio In" },
                 { "Shaper", R"("curve": "tube", "drive": 24, "bias": 0.2)", "Audio In" },
                 { "Shaper", R"("curve": "fold", "drive": 12)", "Audio In" },
                 { "Delay", R"("time": 37.3)", "In" },
                 { "Feedback", R"("time": 90, "feedback": 0.7)", "In" },
                 { "Math", R"("operation": "multiply", "b": 0.37)", "A" } })
        {
            const auto node = [&t] (const juce::String& id) { return R"({ "id": ")" + id + R"(", "type": ")" + t.type + R"(", "properties": { )" + t.properties + " } }"; };
            const juce::String sampler = R"({ "id": "s", "type": "Sampler", "properties": { "sample": "Tape Flute", "gate": false } }, )", in = juce::String (".") + t.input,
                               out = juce::String (t.type) == "Math" ? ".Result" : ".Out", keys = cable ("midi.MIDI", "s.MIDI") + ", ";
            const auto play = [&noise] (const juce::String& text)
            {
                Player p (text);
                dynamic_cast<gallium::SamplerNode&> (*p.processor.graph.findNode ("s")).setRecording (noise, {});
                return p.play ({ 60 }, 24000);
            };
            const auto one = play (patch (sampler + node ("a"), keys + cable ("s.Stereo", "a" + in) + ", " + cable ("a" + out, "out.Left") + ", " + cable ("a" + out, "out.Right")));
            const auto two = play (patch (sampler + node ("a") + ", " + node ("b"),
                                          keys + cable ("s.Left", "a" + in) + ", " + cable ("s.Right", "b" + in) + ", " + cable ("a" + out, "out.Left") + ", " + cable ("b" + out, "out.Right")));
            const juce::String what = juce::String (t.type) + " (" + t.properties + ")";
            expect (one.getMagnitude (0, one.getNumSamples()) > 0.01f && apart (one, one, 1, 0) > 0.01f, what + ": a stereo cable through it comes out the same on both sides, or silent");
            expect (juce::exactlyEqual (apart (one, two), 0.0f), what + ": a stereo cable through it isn't what two cables through two of it are");
        }
    }

    // -- Unison ----------------------------------------------------------------
    const auto oscillator = [] (const juce::String& properties, int version = 10)
    {
        return patch (R"({ "id": "n", "type": "Oscillator", "properties": { "waveform": "saw")" + properties + " } }",
                      cable ("midi.MIDI", "n.MIDI") + ", " + cable ("n.Out", "out.Left") + ", " + cable ("n.Out", "out.Right"), version);
    };
    const int length = 4 * (int) rate;
    const auto plain = Player (oscillator ("", 9)).play ({ 45 }, length);
    expect (juce::exactlyEqual (apart (plain, plain, 1, 0), 0.0f), "without it, the sides aren't the same");
    expect (juce::exactlyEqual (apart (plain, Player (oscillator (R"(, "unison": 1, "spread": 40, "width": 1)")).play ({ 45 }, length)), 0.0f), "1 copy isn't what none is");

    for (const int copies : { 2, 3, 5, 7, 8, 12, 16 })
        for (const bool poly : { false, true })
        {
            const auto with = [&] (const juce::String& more) { return oscillator (R"(, "unison": )" + juce::String (copies) + R"(, "poly": )" + (poly ? "true" : "false") + more); };
            const juce::String what = juce::String (copies) + (poly ? " copies, Poly" : " copies");
            const auto wide = Player (with ("")).play ({ 45 }, length), narrow = Player (with (R"(, "width": 0)")).play ({ 45 }, length);
            expect (juce::exactlyEqual (apart (narrow, narrow, 1, 0), 0.0f), what + ": at no Width the sides aren't the same");
            expect (apart (wide, wide, 1, 0) > 0.02f, what + ": the sides are the same");
            expect (std::abs (levelOf (wide, 0) - levelOf (wide, 1)) < 1.0, what + ": one side is louder: " + juce::String (levelOf (wide, 0) - levelOf (wide, 1), 2) + " dB");
            for (const auto* sound : { &wide, &narrow })
                expect (std::abs (levelOf (*sound, 0) - levelOf (plain, 0)) < 2.5, what + ": it's " + juce::String (levelOf (*sound, 0) - levelOf (plain, 0), 2) + " dB louder than none");
            expect (juce::exactlyEqual (apart (wide, Player (with (""), 37).play ({ 45 }, length)), 0.0f), what + ": it depends on the block size");
        }

    // Turned up and down while a note plays, on its own and with others: no click. A sine moves the least from
    // one sample to the next, so a click shows; as many copies as there can be move by as much as they're louder.
    for (const bool poly : { false, true })
    {
        Player p (patch (juce::String (R"({ "id": "n", "type": "Oscillator", "properties": { "waveform": "sine", "poly": )") + (poly ? "true" : "false") + " } }",
                         cable ("midi.MIDI", "n.MIDI") + ", " + cable ("n.Out", "out.Left") + ", " + cable ("n.Out", "out.Right")));
        auto& osc = dynamic_cast<gallium::OscillatorNode&> (*p.processor.graph.findNode ("n"));
        const auto jumpIn = [] (const juce::AudioBuffer<float>& sound)
        {
            float most = 0.0f;
            for (int side = 0; side < 2; ++side)
                for (int i = 1; i < sound.getNumSamples(); ++i)
                    most = juce::jmax (most, std::abs (sound.getSample (side, i) - sound.getSample (side, i - 1)));
            return most;
        };
        const auto keys = poly ? std::vector<int> { 48, 55 } : std::vector<int> { 48 };
        p.play (keys, 9600);
        const float still = jumpIn (p.play ({}, 9600));
        for (const int copies : { 7, 1, 2, 16, 3, 1 })
        {
            osc.setUnison (copies);
            const float most = jumpIn (p.play ({}, 9600));
            expect (most < 3.0f * still, juce::String (poly ? "Poly" : "one note") + ": it clicks as it goes to " + juce::String (copies) + " copies: " + juce::String (most / still, 2) + " times as much as a sine moves");
        }
    }

    // The copies the editor draws are the ones that are played.
    for (const auto spacing : { gallium::Unison::Spacing::smooth, gallium::Unison::Spacing::even, gallium::Unison::Spacing::close })
        for (const auto stack : { gallium::Unison::Stack::none, gallium::Unison::Stack::fifthAndOctave, gallium::Unison::Stack::octaveBelow })
            for (int copies = 2; copies <= gallium::Unison::maxCopies; ++copies)
            {
                gallium::Unison unison (1);
                const std::vector<float> spread (64, 30.0f), one (64, 1.0f), none (64, 0.0f);
                gallium::Unison::Settings s;
                s.copies = copies;
                s.spacing = spacing;
                s.stack = stack;
                s.spread = spread.data();
                s.width = s.blend = one.data();
                s.tables = none.data();
                unison.plan (s, 64, 48000.0);
                std::array<double, gallium::Unison::maxCopies> ratio {};
                unison.ratios ({}, 30.0f, ratio);
                const auto drawn = gallium::Unison::copiesOf (copies, spacing, stack);
                for (size_t k = 0; k < (size_t) copies; ++k)
                    expect (std::abs (std::exp2 (drawn[k].place * 30.0 / 1200.0 + drawn[k].semitones / 12.0) - ratio[k]) < 1.0e-6, "a copy isn't drawn where it's played");
            }

    // Saved, and only when it's there: an older version still opens a patch without it.
    {
        const auto versionOf = [] (const juce::String& text) { return (int) juce::JSON::parse (text)["version"]; };
        const auto without = Player (oscillator ("", 9)).saved();
        expect (versionOf (without) < 10 && ! without.contains ("unison"), "a patch without it is saved as version " + juce::String (versionOf (without)));

        const juce::String all = R"(, "unison": 9, "spacing": "close", "stack": "fifthandoctave", "spread": 33, "width": 0.4, "blend": 0.6, "wtspread": 0.3, "phasespread": 0.2)";
        const auto text = Player (oscillator (all)).saved();
        expect (versionOf (text) == 10, "a patch with it is saved as version " + juce::String (versionOf (text)));
        Player again (text);
        const auto& osc = dynamic_cast<const gallium::OscillatorNode&> (*again.processor.graph.findNode ("n"));
        const auto is = [] (const gallium::InputPort& in, float wanted) { return std::abs (in.constantValue.load() - wanted) < 1.0e-6f; };
        expect (osc.getUnison() == 9 && osc.getSpacing() == gallium::Unison::Spacing::close && osc.getStack() == gallium::Unison::Stack::fifthAndOctave
                    && is (osc.spreadInput, 33.0f) && is (osc.widthInput, 0.4f) && is (osc.blendInput, 0.6f) && is (osc.tableSpreadInput, 0.3f) && is (osc.phaseSpreadInput, 0.2f),
                "its settings aren't what they were once they're saved and opened again");
    }
    return ok;
}
