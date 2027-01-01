#include <JuceHeader.h>

#include "WarpCheck.h"
#include "PluginProcessor.h"
#include "Graph/Project.h"
#include "Graph/WarpEdits.h"
#include "Nodes/OscillatorNode.h"

#include <iostream>
#include <numeric>

using gallium::OscillatorNode;
using gallium::Warps;

namespace
{
    constexpr double rate = 48000.0;
    constexpr const char* modeNames[] = { "none", "bend", "sync", "mirror", "squeeze", "steps" };

    juce::String patch (const juce::String& properties, const juce::String& nodes = {}, const juce::String& cables = {}, int version = 10)
    {
        return R"({ "format": "gallium-project", "version": )" + juce::String (version) + R"(, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
            { "id": "midi", "type": "MidiIn" }, { "id": "out", "type": "AudioOutput" }, )" + nodes + R"({ "id": "n", "type": "Oscillator", "properties": { )" + properties + R"( } } ],
            "connections": [ { "from": "midi.MIDI", "to": "n.MIDI" }, )" + cables + R"({ "from": "n.Out", "to": "out.Left" }, { "from": "n.Out", "to": "out.Right" } ] } })";
    }

    /** One of them, turned to `amount`, as a patch says it. */
    juce::String warp (Warps::Mode mode, float amount)
    {
        return juce::String (R"("warps": [")") + modeNames[(int) mode] + R"("], "warp1": )" + juce::String (amount, 4);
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

        OscillatorNode& oscillator() { return dynamic_cast<OscillatorNode&> (*processor.graph.findNode ("n")); }

        juce::String saved()
        {
            juce::MemoryBlock state;
            processor.getStateInformation (state);
            return state.toString();
        }

        GalliumAudioProcessor processor;
        const int blockSize;
    };

    /** How much of the end of `sound` isn't a harmonic of `hz` (a whole number), up to 18 kHz, against
        how loud a plain wave is, in dB. What's folded back is at a multiple of what `hz` and the sample
        rate can both be divided by, so that's where it's looked for; the rest is what isn't the same each time. */
    double notHarmonic (const juce::AudioBuffer<float>& sound, int hz, int side = 0)
    {
        const int apart = std::gcd ((int) rate, hz), n = (int) rate / apart, times = 20, from = sound.getNumSamples() - n * times;
        std::vector<double> once ((size_t) n), turn ((size_t) n);
        double other = 0.0;
        for (int i = 0; i < n * times; ++i)
            once[(size_t) (i % n)] += (double) sound.getSample (side, from + i) / times;
        for (int i = 0; i < n * times; ++i)
            other += juce::square ((double) sound.getSample (side, from + i) - once[(size_t) (i % n)]) / (n * times);
        for (int i = 0; i < n; ++i)
            turn[(size_t) i] = std::cos (juce::MathConstants<double>::twoPi * i / n);
        for (int b = 1; b * apart < 18000; ++b)
        {
            if (b * apart % hz == 0)
                continue;
            double re = 0.0, im = 0.0;
            for (int i = 0; i < n; ++i)
            {
                re += once[(size_t) i] * turn[(size_t) ((juce::int64) b * i % n)];
                im += once[(size_t) i] * turn[(size_t) (((juce::int64) b * i + 3 * n / 4) % n)];
            }
            other += 2.0 * (re * re + im * im) / ((double) n * n);
        }
        return 10.0 * std::log10 (juce::jmax (1.0e-16, other) / 0.02);
    }

    /** How loud each harmonic of `hz` is, up to 15 kHz. */
    std::vector<double> harmonicsOf (const juce::AudioBuffer<float>& sound, int hz)
    {
        const int n = (int) rate / std::gcd ((int) rate, hz) * 20, from = sound.getNumSamples() - n;
        std::vector<double> levels;
        for (int h = 1; h * hz < 15000; ++h)
        {
            double re = 0.0, im = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double turn = juce::MathConstants<double>::twoPi * std::fmod ((double) h * hz / rate * i, 1.0);
                re += sound.getSample (0, from + i) * std::cos (turn);
                im += sound.getSample (0, from + i) * std::sin (turn);
            }
            levels.push_back (2.0 * std::hypot (re, im) / n);
        }
        return levels;
    }

    /** The most `sound` moves from one sample to the next. */
    float steepest (const juce::AudioBuffer<float>& sound)
    {
        float most = 0.0f;
        for (int side = 0; side < 2; ++side)
            for (int i = 1; i < sound.getNumSamples(); ++i)
                most = juce::jmax (most, std::abs (sound.getSample (side, i) - sound.getSample (side, i - 1)));
        return most;
    }

    /** Once the first note has started, which takes a moment longer with them. */
    float furthestApart (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int from = 0)
    {
        float most = 0.0f;
        for (int side = 0; side < 2; ++side)
            for (int i = from; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
                most = juce::jmax (most, std::abs (a.getSample (side, i) - b.getSample (side, i)));
        return most;
    }
}

bool checkWarps()
{
    bool ok = true;
    const auto expect = [&ok] (bool condition, const juce::String& what)
    {
        if (! condition)
            std::cerr << "warp check: " << what << "\n";
        ok = ok && condition;
    };
    constexpr int length = 60000;
    const juce::String table = R"("waveform": "wavetable", "table": "Growl", "wtposition": 0.45)", drawn = R"("waveform": "custom", "wave": [0, 0.8, 1, 0.3, -0.5, 0.9, -1, -0.2])";

    // -- Nothing that isn't a harmonic -----------------------------------------
    for (const juce::String wave : { juce::String (R"("waveform": "sine")"), juce::String (R"("waveform": "saw")"), juce::String (R"("waveform": "square")"), juce::String (R"("waveform": "triangle")"), table, drawn })
        for (const juce::String how : { "", R"(, "poly": true)", R"(, "unison": 5, "spread": 0, "phasespread": 0.3, "wtspread": 0.2)" })
            for (const auto& [key, hz, most] : std::initializer_list<std::tuple<int, int, double>> { { 69, 440, -65.0 }, { 93, 1760, -40.0 } })
            {
                const bool bright = wave == table || wave == drawn;
                const auto plain = Player (patch (wave + how)).play ({ key }, length);
                const auto plainLevels = harmonicsOf (plain, hz);
                for (int m = 1; m < Warps::numModes; ++m)
                {
                    const auto mode = (Warps::Mode) m;
                    const juce::String what = wave + how + ", " + juce::String (hz) + " Hz, " + modeNames[m];
                    for (const float amount : { 0.02f, 0.3f, 0.66f, 1.0f })
                    {
                        const auto sound = Player (patch (wave + how + ", " + warp (mode, amount))).play ({ key }, length);
                        const double folded = notHarmonic (sound, hz), limit = most - (bright || hz > 440 ? 0.0 : 10.0);
                        expect (folded < limit, what + " at " + juce::String (amount, 2) + ": what isn't a harmonic is at " + juce::String (folded, 1) + " dB");
                        expect (std::abs (sound.getMagnitude (0, length - 24000, 24000)) < 1.0f, what + " at " + juce::String (amount, 2) + ": too loud");
                        double middle = 0.0;
                        for (int i = length - 24000; i < length; ++i)
                            middle += sound.getSample (0, i) / 24000.0;
                        expect (std::abs (middle) < 0.006, what + " at " + juce::String (amount, 2) + ": it's " + juce::String (middle, 4) + " off centre");
                    }

                    // As it comes, it does nothing.
                    const auto added = Player (patch (wave + how + R"(, "warps": [")" + modeNames[m] + R"("])")).play ({ key }, length);
                    const auto levels = harmonicsOf (added, hz);
                    double furthest = 0.0;
                    for (size_t h = 0; h < levels.size(); ++h)
                        if (plainLevels[h] > 1.0e-4)
                            furthest = juce::jmax (furthest, std::abs (juce::Decibels::gainToDecibels (levels[h] / plainLevels[h])));
                    expect (furthest < 0.25, what + ", just added: a harmonic changes by " + juce::String (furthest, 2) + " dB");
                    if (wave.contains ("sine"))
                        expect (furthestApart (plain, added, 2000) < (hz == 440 ? 2.0e-4f : 2.0e-3f) || how.isNotEmpty(), what + ", just added: it's " + juce::String (furthestApart (plain, added, 2000), 5) + " away from what it was");
                }
            }

    // -- All at once, and whatever the block size ---------------------------------
    {
        const juce::String four = R"(, "warps": ["sync", "bend", "mirror", "steps"], "warp1": 0.3, "warp2": 0.7, "warp3": 0.4, "warp4": 0.5)";
        for (const juce::String wave : { juce::String (R"("waveform": "saw")"), table })
            for (const juce::String how : { "", R"(, "poly": true)", R"(, "unison": 7)" })
            {
                const auto text = patch (wave + how + four);
                const auto whole = Player (text).play ({ 45 }, length);
                const float apart = furthestApart (whole, Player (text, 37).play ({ 45 }, length));
                expect (apart < 1.0e-5f, wave + how + ": four of them depend on the block size, by " + juce::String (apart, 8)); // some compilers round a loop's last few differently
                expect (whole.getMagnitude (0, length) > 0.05f && whole.getMagnitude (0, length) < 1.0f, wave + how + ": four of them are " + juce::String (whole.getMagnitude (0, length), 3) + " loud");
            }
        const auto sound = Player (patch (R"("waveform": "saw")" + four)).play ({ 69 }, length);
        expect (notHarmonic (sound, 440) < -60.0, "four of them: what isn't a harmonic is at " + juce::String (notHarmonic (sound, 440), 1) + " dB");

        // Any two: the second may play the first backwards.
        for (int first = 1; first < Warps::numModes; ++first)
            for (int second = 1; second < Warps::numModes; ++second)
                for (const auto* wave : { "sine", "saw", "square" })
                {
                    const auto both = Player (patch (juce::String (R"("waveform": ")") + wave + R"(", "warps": [")" + modeNames[first] + R"(", ")" + modeNames[second] + R"("], "warp1": 0.35, "warp2": 0.6)")).play ({ 69 }, length);
                    expect (notHarmonic (both, 440) < -65.0, juce::String (wave) + ", " + modeNames[first] + " and then " + modeNames[second] + ": what isn't a harmonic is at " + juce::String (notHarmonic (both, 440), 1) + " dB");
                }
    }

    // -- No clicks -----------------------------------------------------------------
    // A sine moves the least from one sample to the next, so a click shows.
    for (const juce::String how : { "", R"(, "poly": true)", R"(, "unison": 7)" })
    {
        Player p (patch (R"("waveform": "sine")" + how));
        auto& osc = p.oscillator();
        const auto keys = how.contains ("poly") ? std::vector<int> { 48, 55 } : std::vector<int> { 48 };
        p.play (keys, 9600);
        using M = Warps::Mode;
        const float still = steepest (p.play ({}, 9600));
        const auto change = [&] (const OscillatorNode::WarpModes& modes, const std::array<float, 4>& amounts, float room, const juce::String& what)
        {
            for (size_t i = 0; i < 4; ++i)
                osc.warpInputs[i]->constantValue = amounts[i];
            osc.setWarps (modes);
            const auto now = p.play ({}, 4800);
            const float most = steepest (now) / still;
            expect (most < room, how + " " + what + ": it clicks: " + juce::String (most, 2) + " times as much as a sine moves");
        };
        const float all = how.contains ("unison") ? 1.8f : 1.5f; // its copies drift
        change ({ M::bend }, { 0.5f }, all, "a Bend is added");
        change ({ M::bend, M::sync, M::mirror, M::squeeze }, { 0.5f, 0.0f, 0.0f, 0.0f }, all, "three more are");
        change ({ M::squeeze, M::bend, M::sync, M::steps }, { 0.0f, 0.5f, 0.0f, 0.0f }, all, "they're put in another order");
        change ({ M::bend }, { 0.5f }, all, "three are taken out");
        change ({ M::bend }, { 0.8f }, 4.0f * all, "it's turned up"); // that much steeper
        change ({ M::bend }, { 0.2f }, 4.0f * all, "it's turned down");
        change ({ M::mirror }, { 0.7f }, 5.0f * all, "it's made a Mirror");
        change ({}, {}, 5.0f * all, "that's taken out");
        expect (steepest (p.play ({}, 4800)) < still * all, how + ": once they're all gone, it isn't what it was");
    }

    // A cable that jumps is followed without one, and so is a wave that's moving with FM.
    {
        const juce::String lfo = R"({ "id": "lfo", "type": "Oscillator", "properties": { "waveform": "square", "frequency": 7 } },
                                     { "id": "range", "type": "Range", "properties": { "min": -0.617, "max": 1.617 } }, )";
        const auto wired = Player (patch (R"("waveform": "sine", "warps": ["bend"])", lfo, cable ("lfo.Out", "range.Input") + ", " + cable ("range.Out", "n.Warp 1") + ", ")).play ({ 48 }, length);
        const auto high = Player (patch (R"("waveform": "sine", )" + warp (Warps::Mode::bend, 0.75f))).play ({ 48 }, length);
        expect (steepest (wired) < 1.4f * steepest (high) && furthestApart (wired, high) > 0.05f, "a square LFO into Warp 1 clicks, or does nothing: " + juce::String (steepest (wired) / steepest (high), 2));

        const juce::String fm = R"({ "id": "m", "type": "Oscillator", "properties": { "waveform": "sine" } }, )", into = cable ("midi.MIDI", "m.MIDI") + ", " + cable ("m.Out", "n.FM") + ", ";
        const auto without = Player (patch (R"("waveform": "sine")", fm, into)).play ({ 57 }, length);
        const auto with = Player (patch (R"("waveform": "sine", "warps": ["sync"])", fm, into)).play ({ 57 }, length);
        juce::AudioBuffer<float> sooner (2, length - Warps::Line::early / 2); // what's in FM can't be known ahead, so then it's that much later
        for (int side = 0; side < 2; ++side)
            sooner.copyFrom (side, 0, with, side, Warps::Line::early / 2, sooner.getNumSamples());
        expect (furthestApart (without, sooner, 2000) < 1.0e-4f, "with FM, one that's just been added changes it by " + juce::String (furthestApart (without, sooner, 2000), 5));
        for (int m = 1; m < Warps::numModes; ++m)
        {
            const auto sound = Player (patch (R"("waveform": "saw", )" + warp ((Warps::Mode) m, 0.7f), fm, into)).play ({ 69 }, length);
            expect (notHarmonic (sound, 440) < -55.0, juce::String ("with FM, ") + modeNames[m] + ": what isn't a harmonic is at " + juce::String (notHarmonic (sound, 440), 1) + " dB");
        }
    }

    // -- An LFO's edges stay exact ---------------------------------------------------
    {
        const auto sound = Player (patch (R"("waveform": "square", "freqmode": "bpm", "frequency": 4, )" + warp (Warps::Mode::squeeze, 0.5f))).play ({ 60 }, length);
        int others = 0, seen = 0;
        const float top = sound.getMagnitude (0, length - 48000, 48000);
        for (int i = length - 48000; i < length; ++i)
        {
            const float v = sound.getSample (0, i) / top;
            others += std::abs (v) > 1.0e-4f && std::abs (std::abs (v) - 1.0f) > 1.0e-4f ? 1 : 0;
            seen |= v > 0.5f ? 1 : v < -0.5f ? 2 : 4;
        }
        expect (others == 0 && seen == 7, "a square LFO that's been squeezed is anything but up, down and nothing: " + juce::String (others) + " samples");
    }

    // -- Put in another order, and taken out, with what sets each -------------------------
    {
        Player p (patch (R"("warps": ["bend", "sync", "steps"], "warp1": 0.9, "warp3": 0.4)", R"({ "id": "c", "type": "Constant" }, )", cable ("c.Out", "n.Warp 2") + ", "));
        auto& osc = p.oscillator();
        const auto is = [&osc] (const OscillatorNode::WarpModes& modes, int wired, std::array<float, 4> amounts)
        {
            bool same = osc.getWarps() == modes;
            for (int i = 0; i < 4; ++i)
            {
                const auto& in = *osc.warpInputs[(size_t) i];
                const bool isWired = in.mode.load() == gallium::InputSourceMode::connection && in.sourceNode.load() != nullptr && in.sourceOutputIndex.load() == 0;
                same = same && isWired == (i == wired) && (isWired || std::abs (in.constantValue.load() - amounts[(size_t) i]) < 1.0e-6f);
            }
            return same;
        };
        using M = Warps::Mode;
        gallium::warpedits::move (osc, 0, 2);
        expect (is ({ M::sync, M::steps, M::bend }, 0, { 0.0f, 0.4f, 0.9f, 0.0f }), "the first doesn't go to the end as it was");
        gallium::warpedits::move (osc, 1, 0);
        expect (is ({ M::steps, M::sync, M::bend }, 1, { 0.4f, 0.0f, 0.9f, 0.0f }), "the second doesn't go to the top as it was");
        expect (gallium::warpedits::suggest (osc) == M::mirror && gallium::warpedits::add (osc, M::bend) && ! gallium::warpedits::add (osc, M::bend)
                    && is ({ M::steps, M::sync, M::bend, M::bend }, 1, { 0.4f, 0.0f, 0.9f, 0.5f }), "a fourth isn't added as it comes, or a fifth is");
        gallium::warpedits::remove (osc, 1);
        expect (is ({ M::steps, M::bend, M::bend }, -1, { 0.4f, 0.9f, 0.5f, 0.0f }), "the one with the cable doesn't go, cable and all");
        gallium::warpedits::change (osc, 2, M::squeeze);
        gallium::warpedits::change (osc, 0, M::mirror);
        expect (is ({ M::mirror, M::bend, M::squeeze }, -1, { 0.4f, 0.9f, 0.0f, 0.0f }), "one that does nothing does something as another kind, or the other way round");
    }

    // -- Saved, and only when there are any --------------------------------------------
    {
        const auto versionOf = [] (const juce::String& text) { return (int) juce::JSON::parse (text)["version"]; };
        const auto without = Player (patch (R"("waveform": "saw")", {}, {}, 9)).saved();
        expect (versionOf (without) < 10 && ! without.contains ("warp"), "a patch without any is saved as version " + juce::String (versionOf (without)));

        const auto text = Player (patch (R"("warp3": 0.3, "warp1": 0.9, "warps": ["steps", "bend", "sync"], "waveform": "saw")")).saved();
        expect (versionOf (text) == 10, "a patch with some is saved as version " + juce::String (versionOf (text)));
        Player again (text);
        const auto& osc = again.oscillator();
        const auto is = [&osc] (size_t i, float wanted) { return std::abs (osc.warpInputs[i]->constantValue.load() - wanted) < 1.0e-6f; };
        expect (osc.getWarps() == OscillatorNode::WarpModes { Warps::Mode::steps, Warps::Mode::bend, Warps::Mode::sync, Warps::Mode::none } && is (0, 0.9f) && is (1, 0.5f) && is (2, 0.3f),
                "they aren't what they were once they're saved and opened again");
        expect (! text.contains ("warp4"), "one that isn't there is saved");
        for (const auto* wrong : { R"("warps": ["bend", "fold"])", R"("warps": ["bend", "bend", "bend", "bend", "bend"])", R"("warps": "bend")" })
            expect (! gallium::Project::load (patch (wrong), {}).success, juce::String (wrong) + " opens");
        const auto into = [] (const juce::String& warps) { return gallium::Project::load (patch (R"("warps": [)" + warps + "]", R"({ "id": "c", "type": "Constant" }, )", cable ("c.Out", "n.Warp 2") + ", "), {}).success; };
        expect (into (R"("bend", "sync")") && ! into (R"("bend")"), "a cable goes into a warp that isn't there, or not into one that is");
    }
    return ok;
}
