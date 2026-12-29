#include <JuceHeader.h>

#include "TuneCheck.h"
#include "Graph/EffectChain.h"
#include "Graph/EffectLibrary.h"
#include "Nodes/AudioToMidiNode.h"
#include "Nodes/SubgraphNode.h"
#include "PluginProcessor.h"

#include <cmath>
#include <complex>
#include <iostream>

using gallium::AudioToMidiNode;
using Scale = AudioToMidiNode::Scale;

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr int block = 512;

    int wrong = 0, steps = 0;
    void fail (const juce::String& what)
    {
        if (++wrong <= 20)
            std::cerr << "tuning check: " << what << "\n";
    }

    double noteToHz (double note) { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }

    /** The same patch with its Audio to MIDI set to a key and a scale. */
    juce::String inKey (const juce::String& text, int key, Scale scale)
    {
        auto patch = juce::JSON::parse (text);
        if (auto* nodes = patch["root"]["nodes"].getArray())
            for (auto& n : *nodes)
                if (n["type"].toString() == "AudioToMidi")
                    if (auto* properties = n["properties"].getDynamicObject())
                    {
                        properties->setProperty ("key", AudioToMidiNode::keyName (key));
                        properties->setProperty ("scale", AudioToMidiNode::scaleToText (scale));
                    }
        return juce::JSON::toString (patch);
    }

    std::unique_ptr<GalliumAudioProcessor> open (const juce::String& text)
    {
        auto p = std::make_unique<GalliumAudioProcessor>();
        p->setPlayConfigDetails (2, 2, sampleRate, block);
        p->prepareToPlay (sampleRate, block);
        juce::MemoryBlock state;
        juce::MemoryOutputStream (state, false).writeString (text);
        p->setStateInformation (state.getData(), (int) state.getSize());
        if (p->getUnopenedStateReason().isNotEmpty())
            fail ("the patch doesn't load: " + p->getUnopenedStateReason());
        return p;
    }

    /** Nothing but the effect between Audio In and Audio Out. */
    std::unique_ptr<GalliumAudioProcessor> openEffect (const juce::String& text)
    {
        auto p = open (R"({ "format": "gallium-project", "version": 7, "name": "Empty", "graphs": {}, "root": { "id": "main", "name": "Empty",
            "nodes": [ { "id": "in", "type": "AudioInput", "x": 25000, "y": 25000 }, { "id": "out", "type": "AudioOutput", "x": 25300, "y": 25000 } ],
            "connections": [ { "from": "in.Left", "to": "out.Left" }, { "from": "in.Right", "to": "out.Right" } ] } })");
        juce::String id, error;
        if (! p->project.importGraphText (text, id, error))
            fail ("the effect doesn't load: " + error);
        else if (auto node = p->project.addLinkedNode (p->graph, id, {}, error); node == nullptr || ! gallium::chain::insert (p->graph, *node, -1))
            fail ("the effect doesn't go in: " + error);
        p->notifyGraphChanged();
        return p;
    }

    /** A sine from one note to another: quickly, but not so quickly that a low
        note isn't there for a few cycles. */
    struct Slide
    {
        std::vector<float> sound;
        std::vector<float> note; // at each sample

        Slide (double from, double to)
        {
            double at = from, phase = 0.0;
            const double direction = to > from ? 1.0 : -1.0;
            for (int n = 0; (to - at) * direction > 0.0; ++n)
            {
                if (n > sampleRate * 0.1)
                    at += direction * juce::jmin (24.0, noteToHz (at) / 6.0) / sampleRate;
                phase += noteToHz (at) / sampleRate;
                sound.push_back ((float) (0.35 * std::sin (twoPi * phase)));
                note.push_back ((float) at);
            }
        }
    };

    std::vector<float> play (GalliumAudioProcessor& p, const std::vector<float>& sound, int extra)
    {
        std::vector<float> out (sound.size() + (size_t) extra);
        juce::AudioBuffer<float> audio (2, block);
        for (size_t at = 0; at < out.size(); at += block)
        {
            const int n = (int) juce::jmin ((size_t) block, out.size() - at);
            audio.setSize (2, n, false, false, true);
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                    audio.setSample (c, i, at + (size_t) i < sound.size() ? sound[at + (size_t) i] : 0.0f);
            juce::MidiBuffer midi;
            p.processBlock (audio, midi);
            for (int i = 0; i < n; ++i)
                out[at + (size_t) i] = audio.getSample (0, i);
        }
        return out;
    }

    /** How far from `hz` this stretch of a sine is, in cents, or 1000 if most of it isn't near at all. */
    double centsOff (const float* x, int length, double hz)
    {
        // Turned back by hz, a sine at hz stands still. So: how far has it turned
        // between one part of the stretch and a later one?
        const int part = length * 2 / 3, later = length - part;
        std::complex<double> sums[2];
        double power = 0.0, weight = 0.0;
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < part; ++i)
            {
                const int at = i + k * later;
                const double w = 0.5 - 0.5 * std::cos (twoPi * (i + 0.5) / part);
                sums[k] += w * x[at] * std::polar (1.0, -twoPi * hz * at / sampleRate);
                power += w * x[at] * x[at];
                weight += w;
            }
        const double loudest = std::sqrt (power / weight * 2.0) * weight * 0.25;
        if (loudest < 1.0e-6 || std::abs (sums[0]) < 0.9 * loudest || std::abs (sums[1]) < 0.9 * loudest)
            return 1000.0;
        const double turned = std::arg (sums[1] * std::conj (sums[0])) / twoPi;
        return 1200.0 * std::log2 (1.0 + turned * sampleRate / later / hz);
    }

    void check (const juce::String& name, GalliumAudioProcessor& p, int key, Scale scale, const Slide& slide)
    {
        const int behind = juce::roundToInt (AudioToMidiNode::heardLatency * sampleRate);
        const auto out = play (p, slide.sound, behind);
        const bool up = slide.note.back() > slide.note.front();
        const double lowest = juce::jmin (slide.note.front(), slide.note.back()), highest = juce::jmax (slide.note.front(), slide.note.back());

        const auto inScale = [&] (int n) { return AudioToMidiNode::nearestInScale (n, key, scale) == n; };
        for (int n = (int) std::ceil (lowest); n < highest; ++n)
        {
            if (! inScale (n))
                continue;
            int below = n - 1, above = n + 1;
            while (! inScale (below)) --below;
            while (! inScale (above)) ++above;

            // While what goes in is nearest this note, and not so near the middle of
            // two that either would do, this note is what has to come out.
            const float from = 0.5f * (float) (below + n) + 0.2f, to = 0.5f * (float) (n + above) - 0.2f;
            if (from < lowest || to > highest)
                continue;
            const auto first = [&] (float target) { return (int) (std::find_if (slide.note.begin(), slide.note.end(), [&] (float v) { return up ? v >= target : v <= target; }) - slide.note.begin()); };
            const int settling = 150, start = first (up ? from : to) + behind + settling, end = first (up ? to : from) + behind - settling;
            const double off = centsOff (out.data() + start, end - start, noteToHz (n));
            ++steps;
            if (std::abs (off) > 6.0)
                fail (name + " in " + AudioToMidiNode::keyName (key) + " " + AudioToMidiNode::scaleName (scale) + ", a sine sliding " + (up ? "up" : "down")
                      + ": note " + juce::String (n) + (std::abs (off) > 900.0 ? juce::String (" never comes") : " is " + juce::String (off, 1) + " cents off"));
        }
    }
}

bool checkTuning (const juce::String& patchText)
{
    const Slide up (28.5, 111.5), down (111.5, 28.5);

    const gallium::effects::Effect* effect = nullptr;
    for (const auto& e : gallium::effects::builtIn())
        if (e.name == "Pitch Correction")
            effect = &e;
    if (effect == nullptr)
    {
        fail ("there's no built-in effect called Pitch Correction");
        return false;
    }

    for (int s = 0; s < AudioToMidiNode::numScales; ++s)
        for (int key = 0; key < 12; ++key)
        {
            const auto scale = (Scale) s;
            check ("The patch", *open (inKey (patchText, key, scale)), key, scale, up);
            check ("The effect", *openEffect (inKey (effect->text, key, scale)), key, scale, down);
        }

    if (wrong > 0)
        std::cerr << "tuning check: " << wrong << " of " << steps << " notes are wrong\n";
    return wrong == 0 && steps > 5000;
}
