#include <JuceHeader.h>

#include "ListenCheck.h"
#include "Graph/GraphEngine.h"
#include "Graph/GraphText.h"
#include "Graph/NodeGraph.h"
#include "Nodes/AudioOutputNode.h"
#include "Nodes/AudioToMidiNode.h"
#include "Nodes/MathNode.h"
#include "Nodes/OscillatorNode.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <set>

using gallium::AudioToMidiNode;
using Scale = AudioToMidiNode::Scale;

namespace
{
    constexpr double sampleRate = 48000.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr int late = AudioToMidiNode::latency;

    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "listening check: " << what << "\n";
            ok = false;
        }
    }

    struct Played
    {
        int note = 0;
        juce::int64 start = 0, end = -1;
        int velocity = 0;
    };

    /** Plays a function of the sample number. */
    class SourceNode : public gallium::Node
    {
    public:
        SourceNode (juce::String nodeId, std::function<double (juce::int64)> f) : Node (std::move (nodeId), "Source"), signal (std::move (f)) { addOutput ("Out"); }
        void process (const gallium::BlockContext& ctx) override
        {
            for (int i = 0; i < ctx.numSamples; ++i)
                outputs[0]->buffer.setSample (0, i, (float) signal (now++));
        }
        std::function<double (juce::int64)> signal;
        juce::int64 now = 0;
    };

    /** Writes down every note it gets and when, and what's on its other socket at the end. */
    class ListNode : public gallium::Node
    {
    public:
        explicit ListNode (juce::String nodeId) : Node (std::move (nodeId), "List"), midiInput (addMidiInput()), valueInput (addInput ("Value")) {}

        void process (const gallium::BlockContext& ctx) override
        {
            static const gallium::MidiState nothing;
            const auto* in = midiInput.midiSource();
            const auto& state = in != nullptr ? *in : nothing;
            for (auto it = open.begin(); it != open.end();)
            {
                const bool stillHeld = state.getHeldNotes().contains (it->first) && ! state.wasPressed (it->first);
                if (! stillHeld)
                    notes[it->second].end = now;
                it = stillHeld ? std::next (it) : open.erase (it);
            }
            for (const int note : state.getHeldNotes())
                if (open.count (note) == 0)
                {
                    open[note] = notes.size();
                    notes.push_back ({ note, now, -1, juce::roundToInt (state.getVelocity() * 127.0f) });
                }
            const float* v = valueInput.resolve (ctx);
            for (int i = 0; i < ctx.numSamples; ++i)
                values.push_back (v[i]);
            now += ctx.numSamples;
            ++pieces;
        }

        gallium::InputPort& midiInput;
        gallium::InputPort& valueInput;
        std::vector<Played> notes;
        std::vector<float> values;
        std::map<int, size_t> open;
        juce::int64 now = 0;
        int pieces = 0;
    };

    /** A signal > Audio to MIDI > a list of what it played. */
    struct Rig
    {
        gallium::NodeGraph graph;
        gallium::GraphEngine engine;
        std::shared_ptr<AudioToMidiNode> node = std::make_shared<AudioToMidiNode> ("listen");
        std::shared_ptr<ListNode> list = std::make_shared<ListNode> ("list");
        bool prepared = false;

        explicit Rig (std::function<double (juce::int64)> signal, int valueOutput = -1)
        {
            graph.addNode (std::make_shared<SourceNode> ("source", std::move (signal)));
            graph.addNode (std::make_shared<gallium::AudioOutputNode> ("out"));
            graph.addNode (node);
            graph.addNode (list);
            for (auto& n : graph.getNodes())
                n->editorPosition = { 900.0f, 900.0f }; // out of the way of any voice box
            graph.connect ("source", 0, "listen", 0);
            graph.connect ("listen", 0, "list", 0);
            if (valueOutput >= 0)
                graph.connect ("listen", valueOutput, "list", 1);
        }

        const std::vector<Played>& run (double seconds, int block = 512)
        {
            if (! prepared)
            {
                engine.prepare (sampleRate, 4096);
                engine.rebuild (graph);
                expect (engine.getLastError().isEmpty(), "the graph doesn't run: " + engine.getLastError());
                prepared = true;
            }
            juce::AudioBuffer<float> audio (2, block);
            for (auto left = (juce::int64) (seconds * sampleRate); left > 0; left -= block)
            {
                audio.setSize (2, (int) juce::jmin ((juce::int64) block, left), false, false, true);
                engine.process (audio, nullptr, {}, {});
            }
            return list->notes;
        }
    };

    juce::String describe (const std::vector<Played>& notes)
    {
        juce::StringArray words;
        for (size_t i = 0; i < notes.size() && i < 16; ++i)
            words.add (juce::String (notes[i].note) + "@" + juce::String (notes[i].start) + "-" + juce::String (notes[i].end));
        return juce::String ((int) notes.size()) + ": " + words.joinIntoString (" ");
    }

    juce::String notesOnly (const std::vector<Played>& notes)
    {
        juce::StringArray words;
        for (const auto& n : notes)
            words.add (juce::String (n.note));
        return words.joinIntoString (" ");
    }

    bool same (const std::vector<Played>& a, const std::vector<Played>& b)
    {
        return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const Played& x, const Played& y)
                                                   { return x.note == y.note && x.start == y.start && x.end == y.end && x.velocity == y.velocity; });
    }

    // Hits every half second: a low drum, dying away.
    double drums (juce::int64 n)
    {
        const double t = std::fmod ((double) n / sampleRate, 0.5) - 0.1;
        return t < 0.0 ? 0.0 : 0.8 * std::exp (-t * 14.0) * std::sin (twoPi * 52.0 * t);
    }

    /** A voice of sorts: a tone with overtones, whose pitch follows `hz`. */
    std::function<double (juce::int64)> singing (std::function<double (double)> hz, double from = 0.0, double to = 1.0e9)
    {
        auto phase = std::make_shared<double> (0.0);
        return [=] (juce::int64 n)
        {
            const double t = (double) n / sampleRate;
            const double f = hz (t);
            *phase += f / sampleRate;
            if (t < from || t >= to)
                return 0.0;
            double y = 0.0;
            for (int h = 1; h <= 12 && h * f < 12000.0; ++h)
                y += std::sin (twoPi * h * *phase) / h;
            return 0.25 * y;
        };
    }

    // -- Checks --------------------------------------------------------------------

    void checkLevel()
    {
        // The first sample past the line, and 20 ms after the last one within 3 dB of it.
        const double line = juce::Decibels::decibelsToGain (-24.0);
        std::vector<Played> wanted;
        bool on = false;
        juce::int64 quiet = 0;
        for (juce::int64 n = 0; n < 48000 * 2; ++n)
        {
            const double level = std::abs ((double) (float) drums (n));
            if (! on && level > line)
            {
                on = true;
                quiet = 0;
                wanted.push_back ({ 60, n + late, -1, 102 });
            }
            else if (on)
            {
                quiet = level > line * 0.7079 ? 0 : quiet + 1;
                if (quiet >= 960)
                {
                    on = false;
                    wanted.back().end = n + late;
                }
            }
        }
        expect (wanted.size() == 4, "the check itself expects 4 hits, not " + juce::String ((int) wanted.size()));

        for (const int block : { 512, 1, 17, 64, 100, 2048, 4096 })
        {
            Rig rig (drums);
            const auto& notes = rig.run (2.0, block);
            expect (same (notes, wanted), "a drum, at a block size of " + juce::String (block) + ": expected " + describe (wanted) + ", got " + describe (notes));
        }

        Rig quieter (drums);
        quieter.node->thresholdInput.constantValue = -1.0f;
        quieter.run (2.0);
        expect (quieter.list->notes.empty(), "nothing is louder than -1 dB, but it played " + describe (quieter.list->notes));

        Rig silent ([] (juce::int64) { return 0.0; });
        silent.run (64.0 * 100.0 / sampleRate, 64);
        expect (silent.list->pieces == 100 && silent.list->notes.empty(), "with nothing to hear it cut " + juce::String (silent.list->pieces) + " pieces instead of 100");

        Rig broken ([] (juce::int64 n) { return n % 100 == 7 ? std::nan ("") : n % 100 == 8 ? (double) INFINITY : 0.0; });
        broken.node->followPitch = true;
        broken.run (0.2);
        expect (broken.list->notes.empty(), "it played from nonsense");
    }

    void checkValue()
    {
        // An LFO: on the sample it goes above the line, off on the one it comes back.
        const auto lfo = [] (juce::int64 n) { return (n / 6000) % 2 == 1 ? 0.2 : -0.2; };
        for (const int block : { 512, 33 })
        {
            Rig rig (lfo);
            rig.node->measure = AudioToMidiNode::Measure::value;
            rig.node->thresholdInput.constantValue = 0.0f;
            const auto& notes = rig.run (0.6, block);
            expect (notes.size() == 2 && notes[0].start == 6000 + late && notes[0].end == 12000 + late && notes[1].start == 18000 + late,
                    "an LFO by value: got " + describe (notes));
        }

        Rig below (lfo);
        below.node->measure = AudioToMidiNode::Measure::value;
        below.node->thresholdInput.constantValue = -0.5f;
        const auto& always = below.run (0.6);
        expect (always.size() == 1 && always[0].start == late && always[0].end < 0, "a line below everything: got " + describe (always));

        Rig tone ([] (juce::int64 n) { return std::sin (twoPi * 5000.0 * (double) n / sampleRate); });
        tone.node->measure = AudioToMidiNode::Measure::value;
        tone.node->thresholdInput.constantValue = 0.0f;
        tone.run (1.0);
        expect (tone.list->notes.size() <= 510, "a 5 kHz tone by value played " + juce::String ((int) tone.list->notes.size()) + " notes in a second");
    }

    void checkWhichNote()
    {
        using N = AudioToMidiNode;
        expect (N::nearestInScale (61.4, 0, Scale::any) == 61 && N::nearestInScale (61.6, 0, Scale::any) == 62, "nearest note");
        expect (N::nearestInScale (61.4, 0, Scale::major) == 62 && N::nearestInScale (60.9, 0, Scale::major) == 60, "nearest in C major");
        expect (N::nearestInScale (61.0, 2, Scale::major) == 61 && N::nearestInScale (60.0, 2, Scale::major) == 59, "nearest in D major");
        expect (N::nearestInScale (0.0, 1, Scale::majorPentatonic) == 1 && N::nearestInScale (127.0, 1, Scale::major) == 126, "the ends of the keyboard");
        expect (N::nearestInScale (std::nan (""), 0, Scale::any) == 60, "a note that isn't a number");
        for (int s = 0; s < N::numScales; ++s)
            for (int k = 0; k < 12; ++k)
                for (int n = 0; n < 128; ++n)
                {
                    const int got = N::nearestInScale (n, k, (Scale) s);
                    expect (std::abs (got - n) <= 3 && N::nearestInScale (got, k, (Scale) s) == got, N::scaleName ((Scale) s) + " moves " + juce::String (n) + " to " + juce::String (got));
                }

        // Note is read as the note goes out, so one that changes along with the signal is the new one.
        Rig rig ([] (juce::int64 n) { return (n / 4800) % 2 == 1 ? 1.0 : 0.0; });
        rig.graph.addNode (std::make_shared<SourceNode> ("which", [] (juce::int64 n) { return 48.0 + (double) (n / 4800); }));
        rig.graph.connect ("which", 0, "listen", 2);
        rig.node->measure = AudioToMidiNode::Measure::value;
        rig.node->thresholdInput.constantValue = 0.5f;
        rig.node->scale = Scale::minor;
        rig.node->velocityInput.constantValue = 1.0f;
        rig.run (0.7);
        expect (notesOnly (rig.list->notes) == "48 51 53" && rig.list->notes[0].velocity == 127, "49, 51 and 53 in C minor: got " + describe (rig.list->notes));

        Rig mute (drums);
        mute.node->velocityInput.constantValue = 0.0f;
        expect (mute.run (1.0).empty(), "a velocity of 0 is no note");
    }

    void checkFollowing()
    {
        // A line sung without a breath: a note for each pitch, and none on the way.
        const double pitches[] = { 220.0, 246.94, 261.63, 220.0 };
        const auto line = [&] (double t) { return pitches[juce::jlimit (0, 3, (int) ((t - 0.1) / 0.4))]; };
        std::vector<Played> first;
        for (const int block : { 512, 50 })
        {
            Rig rig (singing (line, 0.1, 1.7));
            rig.node->followPitch = true;
            const auto& notes = rig.run (2.0, block);
            expect (notesOnly (notes) == "57 59 60 57", "A3 B3 C4 A3 sung: got " + describe (notes));
            if (notes.size() != 4)
                return;
            expect (notes[0].start > 4800 && notes[0].start < 4800 + 1440, "the first note came " + juce::String ((notes[0].start - 4800) / 48.0, 1) + " ms after the voice");
            for (int i = 1; i < 4; ++i)
            {
                const auto after = notes[(size_t) i].start - (juce::int64) (48000.0 * (0.1 + 0.4 * i));
                expect (after > 0 && after < 2880 && notes[(size_t) i - 1].end == notes[(size_t) i].start,
                        "note " + juce::String (i + 1) + " came " + juce::String ((double) after / 48.0, 1) + " ms after the voice moved: " + describe (notes));
            }
            expect (notes[3].end > 48000 * 1.7 && notes[3].end < 48000 * 1.75, "the last note ended at " + juce::String (notes[3].end));
            if (first.empty())
                first = notes;
            else
                expect (same (first, notes), "following a voice depends on the block size: " + describe (first) + " or " + describe (notes));
        }

        // Low, high and as high as a whistle, and with vibrato: still one note.
        for (const double hz : { 55.0, 98.0, 440.0, 1046.5, 2093.0 })
        {
            Rig rig (singing ([hz] (double t) { return hz * std::exp2 (0.4 / 12.0 * std::sin (twoPi * 5.5 * t)); }, 0.1, 1.1));
            rig.node->followPitch = true;
            const auto& notes = rig.run (1.5);
            const int wanted = juce::roundToInt (69.0 + 12.0 * std::log2 (hz / 440.0));
            expect (notesOnly (notes) == juce::String (wanted), juce::String (hz) + " Hz with vibrato: expected one " + juce::String (wanted) + ", got " + describe (notes));
        }

        // A slide from one note to another, a fifth away: those two, and none on the way.
        {
            Rig rig (singing ([] (double t) { return 220.0 * std::exp2 (7.0 / 12.0 * juce::jlimit (0.0, 1.0, (t - 0.5) / 0.1)); }, 0.1, 1.1));
            rig.node->followPitch = true;
            const auto& notes = rig.run (1.5);
            expect (notesOnly (notes) == "57 64", "a slide from A3 to E4: got " + describe (notes));
        }

        // A swinging voice that thins out to one of its overtones for a moment, four times
        // a second, as a real one does between sounds: Heard mustn't leap up to that overtone.
        {
            const auto swing = [] (double t) { return 150.0 * std::exp2 (3.0 / 12.0 * std::sin (twoPi * 2.0 * t)); };
            auto phase = std::make_shared<double> (0.0);
            Rig rig ([swing, phase] (juce::int64 n)
            {
                const double t = (double) n / sampleRate;
                *phase += swing (t) / sampleRate;
                const double p = twoPi * *phase, others = std::fmod (t, 0.25) < 0.02 ? 0.3 : 1.0;
                return 0.3 * std::sin (3.0 * p)
                     + others * (0.15 * std::sin (p) + 0.12 * std::sin (2.0 * p) + 0.1 * std::sin (4.0 * p) + 0.07 * std::sin (5.0 * p));
            }, 5);
            rig.node->followPitch = true;
            rig.run (2.0);
            double worst = 0.0;
            for (int n = 9600; n < 96000; ++n)
                worst = juce::jmax (worst, std::abs (12.0 * std::log2 (rig.list->values[(size_t) n] / swing ((n - 720) / sampleRate))));
            expect (worst < 1.0, "a swinging voice was heard " + juce::String (worst, 1) + " semitones off");
        }

        // Kept in a key: C#4 sung flat is C, sharp is D.
        for (const bool sharp : { false, true })
        {
            Rig rig (singing ([sharp] (double) { return sharp ? 281.0 : 274.0; }, 0.1, 0.6));
            rig.node->followPitch = true;
            rig.node->scale = Scale::major;
            const auto& notes = rig.run (1.0);
            expect (notesOnly (notes) == (sharp ? "62" : "60"), "C#4 in C major: got " + describe (notes));
        }

        juce::Random random (1);
        Rig noise ([&random] (juce::int64 n) { return n < 4800 ? 0.0 : random.nextDouble() - 0.5; });
        noise.node->followPitch = true;
        noise.run (2.0);
        expect (noise.list->notes.size() <= 1, "noise has no pitch, but it played " + describe (noise.list->notes));

        // Heard: Pitch until there's something to hear, then what's sung.
        Rig heard (singing ([] (double) { return 233.0; }, 0.2, 1.0), 5);
        heard.node->followPitch = true;
        heard.run (0.9);
        const auto& v = heard.list->values;
        expect (std::abs (v[4800] - 261.626f) < 0.01f, "Heard starts at " + juce::String (v[4800]));
        expect (std::abs (1200.0 * std::log2 (v[40000] / 233.0)) < 3.0, "233 Hz heard as " + juce::String (v[40000]));
    }

    void checkEveryPitch()
    {
        // Every semitone from a bass's low E to the top of a piano, each heard as it is.
        const auto step = [] (double t) { return 440.0 * std::exp2 ((juce::jlimit (0, 80, (int) (t / 0.15)) + 28 - 69 + 0.2) / 12.0); };
        Rig rig (singing (step), 5);
        rig.node->followPitch = true;
        rig.run (81 * 0.15);
        for (int k = 0; k <= 80; ++k)
        {
            const double t = (k + 1) * 0.15 - 0.002, off = 1200.0 * std::log2 (rig.list->values[(size_t) (t * sampleRate)] / step (t));
            expect (std::abs (off) < 5.0, juce::String (step (t), 1) + " Hz was heard " + juce::String (off, 1) + " cents off");
        }
    }

    /** A sine that slides from one note to another, so many semitones a second,
        but no faster than leaves a few cycles of each: the note it's at, sample by sample. */
    struct Slide
    {
        std::vector<double> notes;

        Slide (double from, double to, double speed)
        {
            const double direction = to > from ? 1.0 : -1.0;
            notes.assign ((size_t) (0.1 * sampleRate), from);
            for (double at = from; (to - at) * direction > 0.0; at += direction * juce::jmin (speed, hz (at) / 6.0) / sampleRate)
                notes.push_back (at);
        }

        static double hz (double note)       { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }
        double at (juce::int64 n) const      { return notes[(size_t) juce::jlimit ((juce::int64) 0, (juce::int64) notes.size() - 1, n)]; }
        double seconds() const               { return (double) notes.size() / sampleRate; }

        std::function<double (juce::int64)> signal() const
        {
            auto phase = std::make_shared<double> (0.0);
            return [this, phase] (juce::int64 n)
            {
                *phase += hz (at (n)) / sampleRate;
                return 0.3 * std::sin (twoPi * *phase);
            };
        }
    };

    void checkSliding()
    {
        // From the lowest note it hears to the end of hearing, and back: Heard is what
        // the sine was, always as long ago.
        const auto behind = (juce::int64) juce::roundToInt (AudioToMidiNode::heardLatency * sampleRate);
        const Slide slides[] = { { 28.5, 135.0, 12.0 }, { 135.0, 28.5, 12.0 }, { 28.5, 135.0, 48.0 }, { 135.0, 28.5, 48.0 } };
        for (const auto& slide : slides)
        {
            Rig rig (slide.signal(), 5);
            rig.node->followPitch = true;
            rig.run (slide.seconds());
            double worst = 0.0, where = 0.0;
            for (auto n = (juce::int64) (0.09 * sampleRate); n < (juce::int64) rig.list->values.size(); ++n)
                if (const double off = std::abs (69.0 + 12.0 * std::log2 (rig.list->values[(size_t) n] / 440.0) - slide.at (n - behind)); off > worst)
                {
                    worst = off;
                    where = slide.at (n - behind);
                }
            expect (worst < 0.2, "a sine sliding from " + juce::String (slide.notes.front(), 0) + " to " + juce::String (slide.notes.back(), 0) + " was heard "
                                     + juce::String (100.0 * worst, 0) + " cents off, near note " + juce::String (where, 1));
        }

        // In every key and scale, In Tune is the nearest of its notes, and all of them come.
        for (int s = 0; s < AudioToMidiNode::numScales; ++s)
            for (int k = 0; k < 12; ++k)
            {
                const auto& slide = slides[2 + (s + k) % 2];
                Rig rig (slide.signal(), 6);
                rig.node->followPitch = true;
                rig.node->scale = (Scale) s;
                rig.node->key = k;
                rig.run (slide.seconds() + 0.03);

                std::set<int> came;
                const auto name = AudioToMidiNode::keyName (k) + " " + AudioToMidiNode::scaleName ((Scale) s);
                bool right = true;
                for (auto n = (juce::int64) (0.09 * sampleRate); right && n < (juce::int64) rig.list->values.size(); n += 7)
                {
                    const double tuned = 69.0 + 12.0 * std::log2 (rig.list->values[(size_t) n] / 440.0), in = slide.at (n - behind);
                    const int note = juce::roundToInt (tuned), nearest = AudioToMidiNode::nearestInScale (in, k, (Scale) s, 144);
                    right = std::abs (tuned - note) < 0.001 && AudioToMidiNode::isInScale (note, k, (Scale) s)
                            && std::abs (note - in) < std::abs (nearest - in) + 0.6; // at the middle of two, it can be either
                    if (! right)
                        expect (false, name + ": near note " + juce::String (in, 2) + ", In Tune was " + juce::String (tuned, 2));
                    came.insert (note);
                }
                for (int n = 30; n < 133; ++n)
                    if ((came.count (n) > 0) != AudioToMidiNode::isInScale (n, k, (Scale) s))
                        expect (false, name + ": note " + juce::String (n) + " was " + (came.count (n) ? "" : "not ") + "there");
            }

        // An S isn't a note: Heard stays where the voice was, and In Tune lets go of it if it's long.
        for (const int output : { 5, 6 })
        {
            juce::Random random (5);
            double last = 0.0, lastButOne = 0.0;
            auto voice = singing ([] (double) { return 233.0; });
            Rig rig ([&, voice] (juce::int64 n)
            {
                const double x = random.nextDouble() - 0.5, hiss = x - 2.0 * last + lastButOne; // mostly near the top
                lastButOne = last;
                last = x;
                const double v = voice (n), t = (double) n / sampleRate;
                return t > 0.4 && t < 0.7 ? 0.2 * hiss : v;
            }, output);
            rig.node->followPitch = true;
            rig.node->scale = Scale::major;
            rig.run (1.0);
            const auto at = [&] (double t) { return rig.list->values[(size_t) (t * sampleRate)]; };
            for (double t = 0.2; t < 0.99; t += 0.01)
            {
                const double wanted = output == 5 || (t > 0.6 && t < 0.7) ? 233.0 : 220.0; // A#3 is as near B, but the lower of two wins
                if (output == 5 || t < 0.45 || (t > 0.6 && t < 0.7) || t > 0.8)
                    expect (std::abs (1200.0 * std::log2 (at (t) / wanted)) < 10.0 || (output == 6 && std::abs (1200.0 * std::log2 (at (t) / 246.94)) < 10.0),
                            juce::String (output == 5 ? "Heard" : "In Tune") + " was " + juce::String (at (t), 1) + " Hz " + juce::String (t, 2) + " s into a voice at 233 Hz with an S in it");
            }
        }
    }

    void checkNothingSticks()
    {
        // Changing how it listens in the middle of a note, or taking the signal away.
        Rig rig (singing ([] (double) { return 220.0; }, 0.1, 1.5));
        rig.run (0.5);
        expect (notesOnly (rig.list->notes) == "60", "a held note: got " + describe (rig.list->notes));
        rig.node->followPitch = true;
        rig.run (0.3);
        rig.node->followPitch = false;
        rig.run (0.3);
        rig.node->followPitch = true;
        rig.run (1.0);
        expect (rig.list->open.empty(), "a note was left on: " + describe (rig.list->notes));

        Rig unplugged (singing ([] (double) { return 220.0; }));
        unplugged.run (0.3);
        unplugged.graph.disconnect ("listen", 0);
        unplugged.engine.rebuild (unplugged.graph);
        unplugged.run (0.3);
        expect (unplugged.list->notes.size() == 1 && unplugged.list->open.empty(), "unplugged, a note was left on: " + describe (unplugged.list->notes));
    }

    void checkVoices()
    {
        // A voice box plays what it hears, and lets go.
        Rig rig (drums);
        auto osc = std::make_shared<gallium::OscillatorNode> ("osc");
        osc->editorPosition = { 100.0f, 100.0f };
        rig.graph.addNode (osc);
        rig.node->editorPosition = { 120.0f, 120.0f }; // it's in the box, but still listens once for all of it
        gallium::NodeGraph::VoiceBox box;
        box.id = "box";
        box.bounds = { 0.0f, 0.0f, 400.0f, 400.0f };
        box.voices = 4;
        box.playing = std::make_shared<std::atomic<int>> (0);
        rig.graph.voiceBoxes.push_back (box);
        rig.graph.connect ("listen", 0, "osc", 0);
        rig.run (0.15);
        expect (box.playing->load() == 1, "one note should be one voice, not " + juce::String (box.playing->load()));
        rig.run (0.4);
        expect (box.playing->load() == 0, juce::String (box.playing->load()) + " voices left on");

        // All of it in the box: an LFO, what listens to it, and what that plays.
        // The LFO has to run once, before any voice; it isn't a loop.
        {
            gallium::NodeGraph graph;
            gallium::GraphEngine engine;
            auto lfo = std::make_shared<gallium::OscillatorNode> ("lfo");
            lfo->frequencyInput.constantValue = 4.0f;
            auto listen = std::make_shared<AudioToMidiNode> ("listen");
            listen->measure = AudioToMidiNode::Measure::value;
            listen->thresholdInput.constantValue = 0.0f;
            auto synth = std::make_shared<gallium::OscillatorNode> ("synth");
            const std::shared_ptr<gallium::Node> all[] = { synth, listen, lfo };
            for (auto& n : all)
            {
                n->editorPosition = { 100.0f, 100.0f };
                graph.addNode (n);
            }
            graph.addNode (std::make_shared<gallium::AudioOutputNode> ("out"));
            box.playing = std::make_shared<std::atomic<int>> (0);
            graph.voiceBoxes.push_back (box);
            graph.connect ("lfo", 0, "listen", 0);
            graph.connect ("listen", 0, "synth", 0);
            graph.connect ("synth", 0, "out", 0);
            engine.prepare (sampleRate, 512);
            engine.rebuild (graph);
            expect (engine.getLastError().isEmpty(), "an LFO, an Audio to MIDI and a synth in one voice box: " + engine.getLastError());
            float loudest = 0.0f;
            juce::AudioBuffer<float> audio (2, 512);
            for (int i = 0; i < 50; ++i)
            {
                engine.process (audio, nullptr, {}, {});
                loudest = juce::jmax (loudest, audio.getMagnitude (0, 0, 512));
            }
            expect (loudest > 0.1f, "an LFO, an Audio to MIDI and a synth in one voice box are silent");
        }

        // Heard is the sound's, not one voice's: it's the same inside a box as out.
        {
            Rig voice (singing ([] (double) { return 233.0; }, 0.1, 1.0));
            voice.node->followPitch = true;
            auto times = std::make_shared<gallium::MathNode> ("times");
            times->setOperation (gallium::MathNode::Operation::multiply);
            times->inputs[1]->constantValue = 1.0f;
            times->editorPosition = { 100.0f, 100.0f };
            voice.graph.addNode (times);
            box.playing = std::make_shared<std::atomic<int>> (0);
            voice.graph.voiceBoxes.push_back (box);
            voice.graph.connect ("listen", 5, "times", 0);
            voice.graph.connect ("times", 0, "list", 1);
            voice.run (0.6);
            expect (std::abs (voice.list->values.back() - 233.0f) < 1.0f, "233 Hz is heard as " + juce::String (voice.list->values.back()) + " in a voice box");
        }
    }

    void checkText()
    {
        const auto read = [] (const juce::String& properties, juce::String& error)
        {
            auto parsed = gallium::parseGraphFromText ("{ \"nodes\": [ { \"id\": \"a\", \"type\": \"AudioToMidi\", \"properties\": { " + properties + " } } ], \"connections\": [] }", {});
            error = parsed.success ? juce::String() : parsed.error;
            return std::shared_ptr<gallium::NodeGraph> (parsed.graph.release());
        };

        juce::String error;
        const auto graph = read ("\"threshold\": -0.25, \"measure\": \"value\", \"note\": 47, \"velocity\": 0.5, \"followpitch\": true, \"key\": \"Bb\", \"scale\": \"Harmonic Minor\", \"values\": true", error);
        expect (error.isEmpty(), "couldn't read one: " + error);
        if (graph == nullptr || graph->getNodes().empty())
            return;
        auto* node = dynamic_cast<AudioToMidiNode*> (graph->getNodes().front().get());
        expect (node != nullptr && juce::approximatelyEqual (node->thresholdInput.constantValue.load(), -0.25f) && node->measure.load() == AudioToMidiNode::Measure::value
                    && node->followPitch.load() && node->key.load() == 10 && node->scale.load() == Scale::harmonicMinor && node->showValues
                    && juce::approximatelyEqual (node->noteInput.constantValue.load(), 47.0f),
                "its settings didn't come through");
        const auto once = gallium::serializeGraphToText (*graph);
        const auto again = gallium::parseGraphFromText (once, {});
        expect (again.success && gallium::serializeGraphToText (*again.graph) == once, "it doesn't save as it was read:\n" + once);

        for (const char* bad : { "\"measure\": \"loudness\"", "\"key\": \"H\"", "\"scale\": \"weird\"" })
        {
            read (bad, error);
            expect (error.isNotEmpty(), juce::String ("should refuse ") + bad);
        }
    }
}

bool checkListening()
{
    ok = true;
    checkText();
    checkLevel();
    checkValue();
    checkWhichNote();
    checkFollowing();
    checkEveryPitch();
    checkSliding();
    checkNothingSticks();
    checkVoices();
    return ok;
}
