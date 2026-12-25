#include <JuceHeader.h>

#include "FilterCheck.h"
#include "Graph/GraphEngine.h"
#include "Graph/NodeGraph.h"
#include "Graph/TransportState.h"
#include "Nodes/AudioOutputNode.h"
#include "Nodes/FilterNode.h"
#include "Nodes/MidiInNode.h"

#include <cmath>
#include <iostream>
#include <vector>

namespace
{
    using gallium::FilterNode;
    using Type = FilterNode::Type;
    using Slope = FilterNode::Slope;

    bool ok = true;

    void expect (bool condition, const juce::String& what)
    {
        if (condition)
            return;
        std::cerr << "filter check: " << what << "\n";
        ok = false;
    }

    /** Puts out a wave of its own: a single click, or a sine from low to high. */
    struct SourceNode : gallium::Node
    {
        SourceNode (const juce::String& nodeId, double hz, float lowest, float highest)
            : Node (nodeId, "Source"), frequency (hz), low (lowest), high (highest) { addOutput ("Out"); }

        void process (const gallium::BlockContext& ctx) override
        {
            auto* out = outputs[0]->buffer.getWritePointer (0);
            for (int i = 0; i < ctx.numSamples; ++i, ++now)
                out[i] = frequency > 0.0 ? low + (high - low) * (float) (0.5 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * frequency * (double) now / ctx.sampleRate))
                                         : (now == 0 ? 1.0f : 0.0f);
        }

        double frequency;
        float low, high;
        juce::int64 now = 0;
    };

    void checkResponse (double sampleRate, Type type, Slope slope, float cutoff, float resonance)
    {
        SourceNode click ("click", 0.0, 0.0f, 0.0f);
        FilterNode filter ("filter");
        filter.setType (type);
        filter.setSlope (slope);
        filter.cutoffInput.constantValue = cutoff;
        filter.resonanceInput.constantValue = resonance;
        filter.audioInput.sourceNode = &click;
        filter.audioInput.sourceOutputIndex = 0;
        filter.audioInput.mode = gallium::InputSourceMode::connection;

        constexpr int block = 512;
        click.prepare (sampleRate, block);
        filter.prepare (sampleRate, block);

        // The answer to a click holds the gain at every frequency.
        std::vector<float> answer;
        gallium::BlockContext ctx;
        ctx.numSamples = block;
        ctx.sampleRate = sampleRate;
        while ((double) answer.size() < sampleRate)
        {
            click.process (ctx);
            filter.process (ctx);
            const auto* out = filter.audioOutput.buffer.getReadPointer (0);
            answer.insert (answer.end(), out, out + block);
        }

        for (const float hz : { 30.0f, 100.0f, 333.0f, 1000.0f, 3000.0f, 9000.0f, 18000.0f, cutoff })
        {
            double re = 0.0, im = 0.0;
            const double step = juce::MathConstants<double>::twoPi * hz / sampleRate;
            for (size_t i = 0; i < answer.size(); ++i)
            {
                re += answer[i] * std::cos (step * (double) i);
                im += answer[i] * std::sin (step * (double) i);
            }
            const float heard = (float) juce::Decibels::gainToDecibels (std::hypot (re, im), -200.0);
            const float drawn = FilterNode::getResponseDb (type, slope, cutoff, resonance, sampleRate, hz);
            expect (std::abs (heard - drawn) < 0.1f || (heard < -80.0f && drawn < -80.0f),
                    "type " + juce::String ((int) type) + ", slope " + juce::String ((int) slope) + ", cutoff " + juce::String (cutoff)
                        + ", Q " + juce::String (resonance) + " at " + juce::String (sampleRate) + ": " + juce::String (hz) + " Hz comes out at "
                        + juce::String (heard, 2) + " dB, but the curve says " + juce::String (drawn, 2));
        }
    }

    /** What the editor is told about a cutoff that a wave drives, with the filter inside a voice box or not. */
    gallium::InputPort::Shown shownWhile (double hz, bool perVoice)
    {
        gallium::NodeGraph graph;
        auto filter = std::make_shared<FilterNode> ("filter");
        graph.addNode (std::make_shared<SourceNode> ("wave", hz, 200.0f, 5000.0f));
        graph.addNode (filter);
        graph.addNode (std::make_shared<gallium::AudioOutputNode> ("out"));
        graph.connect ("wave", 0, "filter", 1);
        graph.connect ("filter", 0, "out", 0);
        if (perVoice)
        {
            gallium::NodeGraph::VoiceBox box;
            box.id = "voices";
            box.bounds = { 1000.0f, 1000.0f, 600.0f, 600.0f };
            filter->editorPosition = { 1100.0f, 1100.0f };
            graph.voiceBoxes.push_back (box);
        }

        gallium::GraphEngine engine;
        engine.prepare (48000.0, 512);
        engine.rebuild (graph);
        expect (engine.getLastError().isEmpty(), engine.getLastError());

        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer notes;
        gallium::TransportState transport;
        for (int i = 0; i < 8; ++i)
        {
            engine.process (audio, nullptr, notes, transport);
            juce::Thread::sleep (10);
        }
        return filter->cutoffInput.getShown();
    }

    /** The same for a wave of any speed, starting anywhere, with the clock
        turned by hand: how long a block really takes can't change the answer. */
    void checkShownAt (double hz, juce::uint32 msPerBlock)
    {
        constexpr int block = 512;
        SourceNode wave ("wave", hz, 200.0f, 5000.0f);
        FilterNode filter ("filter");
        wave.prepare (48000.0, block);
        filter.prepare (48000.0, block);
        auto& cutoff = filter.cutoffInput;
        cutoff.sourceNode = &wave;
        cutoff.sourceOutputIndex = 0;
        cutoff.mode = gallium::InputSourceMode::connection;

        gallium::BlockContext ctx;
        ctx.numSamples = block;
        ctx.sampleRate = 48000.0;
        int wrong = 0;
        gallium::InputPort::Shown example;
        for (juce::uint32 i = 0; i < 400; ++i)
        {
            wave.process (ctx);
            cutoff.watch (cutoff, block, 1000 + i * msPerBlock);
            if (const auto shown = cutoff.getShown(); i >= 4 && ! (shown.low < 300.0f && shown.high > 4900.0f))
            {
                ++wrong;
                example = shown;
            }
        }
        expect (wrong == 0, "a cutoff sweeping 200 to 5000 Hz " + juce::String (hz) + " times a second, with " + juce::String (msPerBlock) + " ms a block, is shown wrongly "
                                + juce::String (wrong) + " times in 400: from " + juce::String (example.low) + " to " + juce::String (example.high));
    }
}

bool checkFilter()
{
    for (const double rate : { 44100.0, 96000.0 })
        for (const auto type : { Type::lowPass, Type::highPass, Type::bandPass })
            for (const auto slope : { Slope::db6, Slope::db12, Slope::db18, Slope::db24 })
                for (const float cutoff : { 60.0f, 1000.0f, 12000.0f })
                    for (const float resonance : { 0.3f, 0.707f, 12.0f })
                        checkResponse (rate, type, slope, cutoff, resonance);

    ++gallium::OutputPort::watchers; // as if an editor were open
    for (const bool perVoice : { false, true })
    {
        const juce::String where = perVoice ? " in a voice box" : "";
        const auto slow = shownWhile (0.01, perVoice);
        expect (slow.now > 2600.0f && slow.now < 3000.0f && juce::exactlyEqual (slow.low, slow.high),
                "a cutoff moving slowly" + where + " is shown at " + juce::String (slow.now) + ", from " + juce::String (slow.low) + " to " + juce::String (slow.high));
        const auto fast = shownWhile (900.0, perVoice);
        expect (fast.low < 300.0f && fast.high > 4900.0f,
                "a cutoff sweeping 200 to 5000 Hz at audio rate" + where + " is shown from " + juce::String (fast.low) + " to " + juce::String (fast.high));
    }
    --gallium::OutputPort::watchers;

    for (const double hz : { 100.0, 137.0, 440.0, 900.0, 3331.0 })
        for (const juce::uint32 ms : { 5u, 11u, 16u, 40u })
            checkShownAt (hz, ms);
    return ok;
}
