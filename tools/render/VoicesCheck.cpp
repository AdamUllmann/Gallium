#include <JuceHeader.h>

#include "VoicesCheck.h"
#include "PluginProcessor.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/SamplerNode.h"

#include <iostream>

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 480;

    juce::String patchWith (const juce::String& type, const juce::String& properties, int version)
    {
        const bool isSampler = type == "Sampler";
        return R"({ "format": "gallium-project", "version": )" + juce::String (version) + R"(, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
            { "id": "midi", "type": "MidiIn" }, { "id": "n", "type": ")" + type + R"(", "properties": { )"
            + (isSampler ? R"("sample": "Tape Flute", "gate": true, "loop": true, )" : R"("waveform": "sine", )") + properties + R"( } },
            { "id": "out", "type": "AudioOutput" } ],
            "connections": [ { "from": "midi.MIDI", "to": "n.MIDI" }, { "from": "n.)" + (isSampler ? "Left" : "Out") + R"(", "to": "out.Left" } ] } })";
    }

    struct Player
    {
        explicit Player (const juce::String& patch)
        {
            processor.setRateAndBufferSizeDetails (rate, blockSize);
            processor.prepareToPlay (rate, blockSize);
            juce::MemoryBlock state;
            juce::MemoryOutputStream (state, false).writeString (patch);
            processor.setStateInformation (state.getData(), (int) state.getSize());
        }

        /** Plays `keys` down (or up) one after another, a block apart, and then for a while. */
        juce::AudioBuffer<float> play (const std::vector<int>& keys, bool down = true, int blocksAfter = 50)
        {
            juce::AudioBuffer<float> all (2, ((int) keys.size() + blocksAfter) * blockSize);
            for (int b = 0; b * blockSize < all.getNumSamples(); ++b)
            {
                juce::MidiBuffer midi;
                if (b < (int) keys.size())
                    midi.addEvent (down ? juce::MidiMessage::noteOn (1, keys[(size_t) b], 0.8f) : juce::MidiMessage::noteOff (1, keys[(size_t) b]), 0);
                juce::AudioBuffer<float> block (all.getArrayOfWritePointers(), 2, b * blockSize, blockSize);
                processor.processBlock (block, midi);
            }
            return all;
        }

        gallium::Node* node() { return processor.graph.findNode ("n"); }

        juce::String saved()
        {
            juce::MemoryBlock state;
            processor.getStateInformation (state);
            return state.toString();
        }

        GalliumAudioProcessor processor;
    };

    /** How much of a key's own pitch is at the end of a sound. */
    double levelOf (const juce::AudioBuffer<float>& sound, int key)
    {
        constexpr int length = 19200;
        const double hz = 440.0 * std::exp2 ((key - 69) / 12.0);
        double re = 0.0, im = 0.0, squares = 0.0;
        for (int i = 0; i < length; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / length), angle = juce::MathConstants<double>::twoPi * hz * i / rate;
            const double v = sound.getSample (0, sound.getNumSamples() - length + i) * w;
            re += v * std::cos (angle);
            im += v * std::sin (angle);
            squares += w;
        }
        return 2.0 * std::sqrt (re * re + im * im) / squares;
    }

    /** The most a sound moves in one sample, which is how a click shows. */
    float jumpIn (const juce::AudioBuffer<float>& sound)
    {
        float most = 0.0f;
        for (int i = 1; i < sound.getNumSamples(); ++i)
            most = juce::jmax (most, std::abs (sound.getSample (0, i) - sound.getSample (0, i - 1)));
        return most;
    }
}

bool checkVoices()
{
    bool ok = true;
    const auto expect = [&ok] (bool condition, const juce::String& what)
    {
        if (! condition)
            std::cerr << "voices check: " << what << "\n";
        ok = ok && condition;
    };

    std::vector<int> keys; // far enough apart to tell by ear or by numbers
    for (int i = 0; i < 40; ++i)
        keys.push_back (40 + i);
    const auto first = [&keys] (int n) { return std::vector<int> (keys.begin(), keys.begin() + n); };

    // The Oscillator: every key by its pitch.
    const auto sounding = [&keys] (const juce::AudioBuffer<float>& sound)
    {
        std::vector<int> found;
        for (const int key : keys)
            if (levelOf (sound, key) > 0.5 * gallium::OscillatorNode::outputGain)
                found.push_back (key);
        return found;
    };
    struct Case { const char* properties; int version, voices; };
    using Cases = std::initializer_list<Case>;
    for (const auto& c : Cases { { R"("poly": true)", 9, 8 }, { R"("poly": true)", 10, 8 }, { R"("poly": true, "voices": 8)", 10, 8 }, { R"("poly": true, "voices": 16)", 10, 16 },
                           { R"("poly": true, "voices": 3)", 10, 3 }, { R"("poly": true, "voices": 32)", 10, 32 }, { R"("poly": true, "voices": 500)", 10, 32 },
                           { R"("poly": true, "voices": 0)", 10, 1 }, { R"("poly": false, "voices": 16)", 10, 1 } })
        for (const int pressed : { c.voices, juce::jmin (40, c.voices + 5) })
        {
            const juce::String what = juce::String ("an Oscillator with ") + c.properties + " and " + juce::String (pressed) + " keys down";
            Player p (patchWith ("Oscillator", c.properties, c.version));
            const auto found = sounding (p.play (first (pressed)));
            const auto wanted = std::vector<int> (keys.begin() + (pressed - juce::jmin (pressed, c.voices)), keys.begin() + pressed); // the newest
            expect (found == wanted, what + " plays " + juce::String ((int) found.size()) + " of them, not the newest " + juce::String ((int) wanted.size()));
            expect (sounding (p.play (first (pressed), false)).empty(), what + " goes on playing once they're up");
        }

    // The Sampler counts its voices the same way: by its playheads.
    for (const auto& c : Cases { { R"("poly": true)", 9, 8 }, { R"("poly": true, "voices": 20)", 10, 20 }, { R"("poly": true, "voices": 2)", 10, 2 } })
    {
        Player p (patchWith ("Sampler", c.properties, c.version));
        p.play (first (30));
        auto& sampler = dynamic_cast<gallium::SamplerNode&> (*p.node());
        const auto playing = [&sampler] { return (int) std::count_if (sampler.playheads.begin(), sampler.playheads.end(), [] (const auto& at) { return at.load() >= 0.0f; }); };
        expect (playing() == c.voices, juce::String ("a Sampler with ") + c.properties + " and 30 keys down plays " + juce::String (playing()) + " of them");
        p.play (first (30), false);
        expect (playing() == 0, juce::String ("a Sampler with ") + c.properties + " goes on playing once the keys are up");
    }

    // Given fewer while more are playing: those play on, and new keys only take from the ones that are left.
    {
        Player p (patchWith ("Oscillator", R"("poly": true, "voices": 12)", 10));
        const auto before = p.play (first (12));
        auto& osc = dynamic_cast<gallium::OscillatorNode&> (*p.node());
        osc.setPolyVoices (4);
        const auto after = p.play ({});
        expect (sounding (after) == first (12), "given fewer voices, an Oscillator cuts off notes that are held");
        expect (jumpIn (after) <= 1.1f * jumpIn (before), "given fewer voices, an Oscillator clicks");
        const auto more = p.play ({ 60, 61 });
        expect (sounding (more).size() == 12, "with fewer voices than notes, two new keys leave " + juce::String ((int) sounding (more).size()) + " notes");
        p.play (first (12), false);
        p.play ({ 60, 61 }, false);
        expect (sounding (p.play (first (10))).size() == 4, "given fewer voices, an Oscillator plays as many as before");
    }

    // Saved only when it's not 8, so that nothing else about a patch changes, and older versions still open it.
    for (const auto* type : { "Oscillator", "Sampler" })
    {
        const auto versionOf = [] (const juce::String& text) { return (int) juce::JSON::parse (text)["version"]; };
        const auto same = Player (patchWith (type, R"("poly": true)", 9)).saved(), more = Player (patchWith (type, R"("poly": true, "voices": 20)", 10)).saved();
        expect (! same.contains ("\"voices\"") && versionOf (same) < 10, juce::String (type) + ": 8 voices are written, as version " + juce::String (versionOf (same)));
        expect (more.contains ("\"voices\"") && versionOf (more) == 10, juce::String (type) + ": 20 voices aren't written, as version " + juce::String (versionOf (more)));
        Player again (more);
        const int voices = juce::String (type) == "Sampler" ? dynamic_cast<gallium::SamplerNode&> (*again.node()).getPolyVoices() : dynamic_cast<gallium::OscillatorNode&> (*again.node()).getPolyVoices();
        expect (voices == 20, juce::String (type) + ": 20 voices are " + juce::String (voices) + " once they're saved and opened again");
    }
    return ok;
}
