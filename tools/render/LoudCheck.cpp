#include <JuceHeader.h>

#include "LoudCheck.h"
#include "Graph/EffectLibrary.h"
#include "PluginProcessor.h"

#include <iostream>

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr int blockSize = 512;

    std::unique_ptr<GalliumAudioProcessor> open (const juce::var& patch)
    {
        juce::MemoryBlock state;
        juce::MemoryOutputStream (state, false).writeString (juce::JSON::toString (patch));
        auto p = std::make_unique<GalliumAudioProcessor>();
        p->setRateAndBufferSizeDetails (sampleRate, blockSize);
        p->prepareToPlay (sampleRate, blockSize);
        p->setStateInformation (state.getData(), (int) state.getSize());
        return p;
    }

    /** A saw at `gain`, then silence. The loudest sample of the last quarter second. */
    float play (GalliumAudioProcessor& p, float gain, double soundSeconds, double silentSeconds)
    {
        const int total = (int) ((soundSeconds + silentSeconds) * sampleRate) / blockSize;
        const int sound = (int) (soundSeconds * sampleRate) / blockSize;
        const int end = total - (int) (0.25 * sampleRate) / blockSize;
        juce::AudioBuffer<float> buffer (juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), blockSize);
        double phase = 0.0;
        float last = 0.0f;
        for (int b = 0; b < total; ++b)
        {
            buffer.clear();
            if (b < sound)
                for (int i = 0; i < blockSize; ++i)
                {
                    phase = std::fmod (phase + 110.0 / sampleRate, 1.0);
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.setSample (ch, i, gain * (float) (2.0 * phase - 1.0));
                }
            juce::MidiBuffer none;
            p.processBlock (buffer, none);
            if (b >= end)
                last = juce::jmax (last, buffer.getMagnitude (0, blockSize));
        }
        return last;
    }

    juce::String key (const juce::String& name) { return name.toLowerCase().removeCharacters (" "); }
}

bool runLoudCheck()
{
    bool ok = true;
    const auto fail = [&ok] (const juce::String& what) { std::cerr << "loud check: " << what << "\n"; ok = false; };

    for (const auto& fx : gallium::effects::builtIn())
        for (const bool allUp : { false, true })
        {
            const auto effect = juce::JSON::parse (fx.text);
            const auto root = effect.getProperty ("root", juce::var());

            // Audio In > the effect > Audio Out.
            auto patch = juce::JSON::parse (R"({ "format": "gallium-project", "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
                { "id": "in", "type": "AudioInput" }, { "id": "fx", "type": "Subgraph", "properties": { "graph": "fx" } }, { "id": "out", "type": "AudioOutput" } ],
                "connections": [ { "from": "in.Left", "to": "fx.Left" }, { "from": "in.Right", "to": "fx.Right" }, { "from": "fx.Left", "to": "out.Left" }, { "from": "fx.Right", "to": "out.Right" } ] } })");
            patch.getDynamicObject()->setProperty ("version", effect.getProperty ("version", 1));
            auto graphs = effect.getProperty ("graphs", juce::var()).clone();
            if (! graphs.isObject())
                graphs = juce::var (new juce::DynamicObject());
            auto top = root.clone();
            top.getDynamicObject()->setProperty ("id", "fx");
            graphs.getDynamicObject()->setProperty ("fx", top);
            patch.getDynamicObject()->setProperty ("graphs", graphs);
            auto* knobs = patch["root"]["nodes"][1]["properties"].getDynamicObject();
            if (const auto* macros = root["macros"].getArray())
                for (const auto& m : *macros)
                    knobs->setProperty (key (m["name"].toString()), allUp ? 1.0 : (double) m["value"]);

            auto p = open (patch);
            if (const auto why = p->getUnopenedStateReason(); why.isNotEmpty())
                fail (fx.name + " doesn't open: " + why);
            play (*p, 16.0f, 3.0, 1.0); // 24 dB over full scale
            if (p->getRunaways() > 0)
                fail (fx.name + (allUp ? " with every knob up" : "") + " runs away when the sound is too loud");
        }

    // An echo that gets louder each time round.
    auto p = open (juce::JSON::parse (R"({ "format": "gallium-project", "version": 1, "name": "t", "graphs": {}, "root": { "id": "main", "name": "t", "nodes": [
        { "id": "in", "type": "AudioInput" }, { "id": "sum", "type": "Math", "properties": { "operation": "add" } },
        { "id": "delay", "type": "Delay", "properties": { "timemode": "ms", "time": 20.0 } },
        { "id": "louder", "type": "Math", "properties": { "operation": "multiply", "b": 1.5 } }, { "id": "out", "type": "AudioOutput" } ],
        "connections": [ { "from": "in.Left", "to": "sum.A" }, { "from": "louder.Result", "to": "sum.B" }, { "from": "sum.Result", "to": "delay.In" },
        { "from": "delay.Out", "to": "louder.A" }, { "from": "sum.Result", "to": "out.Left" }, { "from": "sum.Result", "to": "out.Right" } ] } })"));
    if (const auto why = p->getUnopenedStateReason(); why.isNotEmpty())
        fail ("the runaway loop doesn't open: " + why);
    const float after = play (*p, 0.5f, 1.0, 2.0);
    if (p->getRunaways() == 0)
        fail ("a loop that runs away isn't noticed");
    if (after > 0.0f)
        fail ("a loop that ran away is still sounding (" + juce::String (after) + ") after the sound has stopped");
    return ok;
}
