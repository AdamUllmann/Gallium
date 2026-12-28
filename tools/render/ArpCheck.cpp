#include <JuceHeader.h>

#include "ArpCheck.h"
#include "Graph/GraphEngine.h"
#include "Graph/GraphText.h"
#include "Graph/NodeGraph.h"
#include "Graph/TempoSync.h"
#include "Nodes/ArpeggiatorNode.h"
#include "Nodes/AudioOutputNode.h"
#include "Nodes/MidiInNode.h"
#include "Nodes/OscillatorNode.h"

#include <iostream>
#include <map>

using gallium::ArpeggiatorNode;
using Shape = ArpeggiatorNode::Shape;

namespace
{
    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "arpeggiator check: " << what << "\n";
            ok = false;
        }
    }

    struct Played
    {
        int note = 0;
        juce::int64 start = 0, end = -1; // samples since the host started
        int velocity = 0;
    };

    /** Writes down every note its MIDI socket gets, and when. */
    class ProbeNode : public gallium::Node
    {
    public:
        explicit ProbeNode (juce::String id) : Node (std::move (id), "Probe"), midiInput (addMidiInput()) {}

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
            now += ctx.numSamples;
            ++pieces;
        }

        gallium::InputPort& midiInput;
        std::vector<Played> notes;
        std::map<int, size_t> open;
        juce::int64 now = 0;
        int pieces = 0;
    };

    /** MIDI In > Arpeggiator (> another) > a probe, and a host to play it. */
    struct Rig
    {
        double sampleRate = 48000.0, bpm = 120.0, ppq = 0.0;
        int block = 512;
        bool playing = true;
        double loopFrom = 0.0, loopTo = 0.0;    // quarter notes; no loop if they're the same
        bool splitsAtLoop = true;               // or only says where it is at the next block

        gallium::NodeGraph graph;
        gallium::GraphEngine engine;
        std::shared_ptr<ArpeggiatorNode> arp = std::make_shared<ArpeggiatorNode> ("arp");
        std::shared_ptr<ArpeggiatorNode> second;
        std::shared_ptr<ProbeNode> probe = std::make_shared<ProbeNode> ("probe");
        std::multimap<juce::int64, juce::MidiMessage> keys;
        juce::int64 now = 0;
        bool prepared = false;

        explicit Rig (Shape shape = Shape::up, const juce::String& pattern = {}, bool chained = false)
        {
            graph.addNode (std::make_shared<gallium::MidiInNode> ("in"));
            graph.addNode (std::make_shared<gallium::AudioOutputNode> ("out"));
            graph.addNode (arp);
            graph.addNode (probe);
            graph.connect ("in", 0, "arp", 0);
            if (chained)
            {
                second = std::make_shared<ArpeggiatorNode> ("arp-2");
                graph.addNode (second);
                graph.connect ("arp", 0, "arp-2", 0);
            }
            graph.connect (chained ? "arp-2" : "arp", 0, "probe", 0);
            arp->setShape (shape);
            if (pattern.isNotEmpty())
                expect (arp->patternFromText (pattern), "couldn't read the pattern " + pattern);
        }

        Rig& press (juce::int64 at, std::initializer_list<int> notes, int velocity = 100)
        {
            for (const int n : notes)
                keys.emplace (at, juce::MidiMessage::noteOn (1, n, (juce::uint8) velocity));
            return *this;
        }
        Rig& release (juce::int64 at, std::initializer_list<int> notes)
        {
            for (const int n : notes)
                keys.emplace (at, juce::MidiMessage::noteOff (1, n));
            return *this;
        }

        double samplesPerQuarter() const { return 60.0 * sampleRate / bpm; }

        const std::vector<Played>& run (juce::int64 samples)
        {
            if (! prepared)
            {
                engine.prepare (sampleRate, 4096);
                engine.rebuild (graph);
                expect (engine.getLastError().isEmpty(), "the graph doesn't run: " + engine.getLastError());
                prepared = true;
            }

            juce::AudioBuffer<float> audio (2, 4096);
            for (const auto until = now + samples; now < until;)
            {
                int n = (int) juce::jmin ((juce::int64) block, until - now);
                if (playing && loopTo > loopFrom)
                {
                    if (ppq >= loopTo - 1.0e-9)
                        ppq += loopFrom - loopTo;
                    if (splitsAtLoop)
                        n = (int) juce::jmin ((double) n, std::ceil ((loopTo - ppq) * samplesPerQuarter() - 1.0e-6));
                }
                n = juce::jmax (1, n);

                juce::MidiBuffer events;
                for (auto it = keys.lower_bound (now); it != keys.end() && it->first < now + n; ++it)
                    events.addEvent (it->second, (int) (it->first - now));

                gallium::TransportState transport;
                transport.bpm = bpm;
                transport.isPlaying = playing;
                transport.ppqPosition = playing ? ppq : 0.0;
                audio.setSize (2, n, false, false, true);
                engine.process (audio, nullptr, events, transport);

                now += n;
                if (playing)
                    ppq += n / samplesPerQuarter();
            }
            return probe->notes;
        }
    };

    juce::String describe (const std::vector<Played>& notes, size_t most = 24)
    {
        juce::StringArray words;
        for (size_t i = 0; i < notes.size() && i < most; ++i)
            words.add (juce::String (notes[i].note) + "@" + juce::String (notes[i].start) + "-" + juce::String (notes[i].end));
        return words.joinIntoString (" ");
    }

    void expectNotes (const std::vector<Played>& got, std::vector<int> wanted, const juce::String& what)
    {
        bool same = got.size() >= wanted.size();
        for (size_t i = 0; same && i < wanted.size(); ++i)
            same = got[i].note == wanted[i];
        juce::StringArray w;
        for (const int n : wanted) w.add (juce::String (n));
        expect (same, what + ": expected " + w.joinIntoString (" ") + ", got " + describe (got));
    }

    void expectStarts (const std::vector<Played>& got, std::vector<juce::int64> wanted, const juce::String& what)
    {
        bool same = got.size() >= wanted.size();
        for (size_t i = 0; same && i < wanted.size(); ++i)
            same = got[i].start == wanted[i];
        juce::StringArray w;
        for (const auto n : wanted) w.add (juce::String (n));
        expect (same, what + ": expected starts at " + w.joinIntoString (" ") + ", got " + describe (got));
    }

    void checkTiming()
    {
        // Every step on the first whole sample at or after its moment, and
        // held for its gate, at any tempo and block size.
        for (const double bpm : { 120.0, 133.7, 87.3, 171.0 })
            for (const double rate : { 48000.0, 44100.0 })
                for (const int block : { 1, 37, 64, 512, 1000 })
                    for (const char* length : { "1/16", "1/8 t", "1/32", "5/16" })
                    {
                        Rig rig;
                        rig.bpm = bpm; rig.sampleRate = rate; rig.block = block;
                        const double quarters = gallium::TempoSync::lengthFromText (length);
                        rig.arp->rateInput.constantValue = (float) ArpeggiatorNode::rateForLength (quarters);
                        rig.press (0, { 60, 64, 67 });
                        const auto& notes = rig.run ((juce::int64) (4.0 * rate));
                        const double step = quarters * rig.samplesPerQuarter();
                        const auto what = juce::String (length) + " at " + juce::String (bpm) + " bpm, " + juce::String (rate) + " Hz, blocks of " + juce::String (block);
                        expect ((int) notes.size() == (int) std::ceil (4.0 * rate / step - 1.0e-3), what + ": " + juce::String ((int) notes.size()) + " notes");
                        for (size_t i = 0; i + 1 < notes.size(); ++i)
                        {
                            const auto start = (juce::int64) std::ceil ((double) i * step - 1.0e-3);
                            const auto end = (juce::int64) std::ceil ((double) start + 0.8 * ((double) (i + 1) * step - (double) start) - 1.0e-3);
                            if (notes[i].start != start || std::abs (notes[i].end - end) > 1 || notes[i].note != 60 + std::array<int, 3> { 0, 4, 7 }[i % 3])
                            {
                                expect (false, what + ": step " + juce::String ((int) i) + " should be at " + juce::String (start) + "-" + juce::String (end)
                                                   + ", is " + juce::String (notes[i].note) + " at " + juce::String (notes[i].start) + "-" + juce::String (notes[i].end));
                                break;
                            }
                        }
                    }
    }

    void checkLongSong()
    {
        // Two hours in, a triplet still lands where the host's grid is.
        Rig rig;
        rig.ppq = 14400.0;
        rig.arp->rateInput.constantValue = (float) ArpeggiatorNode::rateForLength (1.0 / 3.0);
        rig.press (0, { 60 });
        expectStarts (rig.run (48000), { 0, 8000, 16000, 24000, 32000, 40000 }, "triplets late in a song");
    }

    void checkWhenItStarts()
    {
        // Struck a little late or early: at once, then on the grid.
        {
            Rig rig;
            rig.press (13000, { 60, 64 });                                   // 1000 after a line
            expectStarts (rig.run (48000), { 13000, 18000, 24000, 30000 }, "a late chord");
        }
        {
            Rig rig;
            rig.press (11800, { 60, 64 });                                   // 200 before one
            expectStarts (rig.run (48000), { 11800, 18000, 24000, 30000 }, "an early chord");
            expectNotes (rig.probe->notes, { 60, 64, 60, 64 }, "an early chord");
        }
        {
            // The host stopped: from the moment the chord is struck.
            Rig rig;
            rig.playing = false;
            rig.press (13000, { 60, 64 }).release (40000, { 60, 64 }).press (50001, { 62 });
            expectStarts (rig.run (70000), { 13000, 19000, 25000, 31000, 37000, 50001, 56001, 62001 }, "with the host stopped");
            expect (rig.probe->notes[4].end == 40000, "letting go should end the note at once");
        }
        {
            // Following the song: the step it's on, unless that's nearly over.
            Rig rig (Shape::pattern, "1 2 3 4 5 6 7 8");
            rig.arp->restartOnChord = false;
            rig.press (13000, { 24, 26, 28 }).release (17000, { 24, 26, 28 }).press (28000, { 24, 26, 28 });
            expectStarts (rig.run (48000), { 13000, 30000, 36000, 42000 }, "following the song");
            expectNotes (rig.probe->notes, { 28, 28 + 12, 24 + 24, 26 + 24 }, "following the song");
        }
        {
            // One key for every row: four octaves, then over again. Notes
            // too high to play come down an octave at a time.
            Rig rig (Shape::pattern, "1 2 3 4 5 6 7 8");
            rig.press (0, { 60 }).release (47000, { 60 }).press (48000, { 100 });
            expectNotes (rig.run (72000), { 60, 72, 84, 96, 60, 72, 84, 96, 100, 112, 124, 124 }, "one key over every row");
        }
        {
            // A new chord on the very sample the last one ends starts afresh.
            Rig rig (Shape::pattern, "1 2 3 -");
            rig.press (0, { 60, 64, 67 }).release (12000, { 60, 64, 67 }).press (12000, { 65, 69, 72 });
            expectNotes (rig.run (30000), { 60, 64, 65, 69, 72 }, "one chord straight after another");
            expect (rig.probe->notes[1].end <= 12000, "the old chord's notes should end with it");
        }
        {
            // One key held over: the pattern carries on.
            Rig rig (Shape::pattern, "1 2 3 -");
            rig.press (0, { 60, 64, 67 }).press (11000, { 65 }).release (11500, { 64 });
            expectNotes (rig.run (24000), { 60, 64, 67 }, "a chord changing under the pattern");
        }
        {
            // The host starts with a chord held: from the top.
            Rig rig (Shape::pattern, "1 2 3 -");
            rig.playing = false;
            rig.press (0, { 60, 64, 67 });
            rig.run (15000);
            rig.playing = true;
            rig.ppq = 8.0;
            rig.probe->notes.clear();
            rig.probe->open.clear();
            const auto& notes = rig.run (18000);
            expectNotes (notes, { 60, 64, 67 }, "the host starting");
            expectStarts (notes, { 15000, 21000, 27000 }, "the host starting");
        }
    }

    void checkSwingAndGate()
    {
        {
            Rig rig;
            rig.arp->swingInput.constantValue = 0.5f;
            rig.press (0, { 60 });
            expectStarts (rig.run (48000), { 0, 7500, 12000, 19500, 24000 }, "swing");
        }
        {
            Rig rig;
            rig.arp->gateInput.constantValue = 1.0f;
            rig.press (0, { 60, 64 });
            const auto& notes = rig.run (48000);
            for (size_t i = 0; i + 1 < notes.size(); ++i)
                expect (notes[i].end == notes[i + 1].start, "at a full gate one note should end where the next starts: " + describe (notes));
        }
        {
            Rig rig;
            rig.arp->gateInput.constantValue = 2.0f;
            rig.press (0, { 60, 64, 67 });
            const auto& notes = rig.run (48000);
            expect (notes[0].end == 12000 && notes[1].start == 6000, "a 200% gate should overlap: " + describe (notes));
        }
        {
            // One note over and over, right up against itself.
            Rig rig;
            rig.arp->gateInput.constantValue = 1.5f;
            rig.press (0, { 60 });
            const auto& notes = rig.run (48000);
            expect (notes.size() == 8 && notes[3].end == notes[4].start, "a repeated note: " + describe (notes));
        }
    }

    void checkShapes()
    {
        const auto play = [] (Shape shape, std::initializer_list<int> keys, float octaves, std::vector<int> wanted, const juce::String& what)
        {
            Rig rig (shape);
            rig.arp->octavesInput.constantValue = octaves;
            for (const int k : keys)
                rig.press (0, { k });
            expectNotes (rig.run ((juce::int64) wanted.size() * 6000), wanted, what);
        };
        play (Shape::up, { 67, 60, 64 }, 1.0f, { 60, 64, 67, 60, 64, 67, 60 }, "up");
        play (Shape::down, { 67, 60, 64 }, 1.0f, { 67, 64, 60, 67 }, "down");
        play (Shape::upDown, { 67, 60, 64 }, 1.0f, { 60, 64, 67, 64, 60, 64, 67 }, "up and down");
        play (Shape::upDown, { 60 }, 1.0f, { 60, 60, 60 }, "up and down on one key");
        play (Shape::upDown, { 60, 64 }, 1.0f, { 60, 64, 60, 64 }, "up and down on two");
        play (Shape::asPlayed, { 67, 60, 64 }, 1.0f, { 67, 60, 64, 67 }, "as played");
        play (Shape::up, { 60, 64 }, 2.0f, { 60, 64, 72, 76, 60 }, "up two octaves");
        play (Shape::down, { 60, 64 }, 3.0f, { 88, 84, 76, 72, 64, 60, 88 }, "down three octaves");

        // Random: nothing twice in a row, everything played, and the same every time.
        std::vector<int> first;
        for (int time = 0; time < 2; ++time)
        {
            Rig rig (Shape::random);
            rig.ppq = 16.0;
            rig.press (0, { 60, 62, 64, 65 });
            const auto& notes = rig.run (200 * 6000);
            std::map<int, int> counts;
            for (size_t i = 0; i < notes.size(); ++i)
            {
                ++counts[notes[i].note];
                if (i > 0)
                    expect (notes[i].note != notes[i - 1].note, "random played the same note twice in a row");
                if (time == 0)
                    first.push_back (notes[i].note);
                else
                    expect (notes[i].note == first[i], "random should be the same each time a song plays");
            }
            for (const auto& [note, count] : counts)
                expect (count > 30, "random hardly plays " + juce::String (note));
            expect (counts.size() == 4, "random should play every note");
        }
    }

    void checkPatterns()
    {
        {
            // Rows past the chord are an octave up; lengths, chords and gaps.
            Rig rig (Shape::pattern, "1 4 - 2:3 - - 1+2+3 -");
            rig.arp->gateInput.constantValue = 1.0f;
            rig.press (0, { 60, 64, 67 });
            const auto& notes = rig.run (48000);
            expectNotes (notes, { 60, 72, 64, 60, 64, 67 }, "a pattern");
            expectStarts (notes, { 0, 6000, 18000, 36000, 36000, 36000 }, "a pattern");
            expect (notes[2].end == 36000 && notes[3].end == 42000, "lengths: " + describe (notes));
        }
        {
            // A note never lasts past the end of the pattern.
            Rig rig (Shape::pattern, "1 2:8");
            rig.arp->gateInput.constantValue = 1.0f;
            rig.press (0, { 60, 64 });
            const auto& notes = rig.run (30000);
            expect (notes[1].end == 12000, "a note running past the pattern's end: " + describe (notes));
        }
        {
            // The octave climbs each time round, and a rest is a rest.
            Rig rig (Shape::pattern, "1 2 1 2");
            rig.arp->velocitiesFromText ("100 50 0 25");
            rig.arp->octavesInput.constantValue = 2.0f;
            rig.press (0, { 60, 64 }, 120);
            const auto& notes = rig.run (60000);
            expectNotes (notes, { 60, 64, 64, 72, 76, 76, 60 }, "octaves in a pattern");
            expect (notes[0].velocity == 120 && notes[1].velocity == 60 && notes[2].velocity == 30, "velocities");
        }
        {
            // A rest doesn't use up a note of a shape.
            Rig rig;
            rig.arp->setSteps (4);
            rig.arp->velocitiesFromText ("100 0 100 100");
            rig.press (0, { 60, 64, 67 });
            const auto& notes = rig.run (48000);
            expectNotes (notes, { 60, 64, 67, 60, 64, 67 }, "rests in a shape");
            expectStarts (notes, { 0, 12000, 18000, 24000, 36000, 42000 }, "rests in a shape");
        }
        {
            // Density: the loudest steps stay longest, then the ones on the
            // beat; what's left plays the notes it always did.
            Rig rig;
            rig.arp->setSteps (8);
            rig.arp->densityInput.constantValue = 0.5f;
            rig.press (0, { 60, 64, 67 });
            expectStarts (rig.run (96000), { 0, 12000, 24000, 36000, 48000 }, "half the steps");
            expectNotes (rig.probe->notes, { 60, 67, 64, 60, 67 }, "half the steps");
        }
        {
            Rig rig (Shape::pattern, "1 2 3 4 - 1 2 3");
            rig.arp->velocitiesFromText ("20 100 60 40 100 90 0 80");
            rig.press (0, { 60, 62, 64, 65 });
            const auto left = [&rig] (double density)
            {
                juce::String steps;
                for (int s = 0; s < 8; ++s)
                    if (rig.arp->playsAt (density, s))
                        steps << s;
                return steps;
            };
            expect (left (1.0) == "012357" && left (0.8) == "12357" && left (0.5) == "157" && left (0.1) == "1" && left (0.0) == "1",
                    "which steps Density keeps: " + left (1.0) + " " + left (0.8) + " " + left (0.5) + " " + left (0.0));
        }
        {
            // A chord by hand, a few milliseconds apart: the right notes, as they come.
            Rig rig (Shape::pattern, "1+2+3 -");
            rig.playing = false;
            rig.press (1000, { 64 }).press (1300, { 60 }).press (1700, { 67 });
            const auto& notes = rig.run (6000);
            expectNotes (notes, { 64, 60, 67 }, "a chord by hand");
            expectStarts (notes, { 1000, 1300, 1700 }, "a chord by hand");
            expect (notes.size() == 3, "a chord by hand: " + describe (notes));
        }
        {
            // One key for three rows, by hand: the octaves follow once no more keys have come.
            Rig rig (Shape::pattern, "1+2+3 -");
            rig.playing = false;
            rig.press (1000, { 60 });
            const auto& notes = rig.run (6000);
            expectNotes (notes, { 60, 72, 84 }, "one key for three rows");
            expectStarts (notes, { 1000, 2200, 2200 }, "one key for three rows");
        }
        {
            // The same, played by the host on the grid: all at once.
            Rig rig (Shape::pattern, "1+2+3 -");
            rig.press (24000, { 60 });
            expectStarts (rig.run (48000), { 24000, 24000, 24000, 36000 }, "one key for three rows, from the host");
        }
    }

    void checkLoops()
    {
        // A one-bar loop: nothing missed and nothing doubled at the join,
        // however the host reports it.
        for (const bool splits : { true, false })
            for (const int block : { 64, 441, 512, 1024 })
                for (const double bpm : { 120.0, 133.7 })
                    for (const bool restart : { true, false })
                    {
                        Rig rig (Shape::pattern, "1 2 3 4 5 6 7 8 1 2 3 4 5 6 7 8");
                        rig.arp->restartOnChord = restart;
                        rig.block = block; rig.bpm = bpm; rig.splitsAtLoop = splits;
                        rig.loopTo = 4.0;
                        rig.press (0, { 24, 26, 28, 29, 31, 33, 35, 36 });
                        const double step = 0.25 * rig.samplesPerQuarter();
                        const auto& notes = rig.run ((juce::int64) (step * 64.0) - 10);
                        const auto what = "a loop at " + juce::String (bpm) + " bpm, blocks of " + juce::String (block)
                                        + (splits ? "" : ", not split") + (restart ? "" : ", following the song");
                        expect (notes.size() == 64, what + ": " + juce::String ((int) notes.size()) + " notes instead of 64");
                        const int scale[] = { 24, 26, 28, 29, 31, 33, 35, 36 };
                        for (size_t i = 0; i < notes.size(); ++i)
                            if (std::abs ((double) notes[i].start - (double) i * step) > 6.0 || notes[i].note != scale[i % 8])
                            {
                                expect (false, what + ": step " + juce::String ((int) i) + " is " + juce::String (notes[i].note) + " at "
                                                   + juce::String (notes[i].start) + ", not " + juce::String (scale[i % 8]) + " at " + juce::String ((double) i * step, 1));
                                break;
                            }
                    }

        // Jumping elsewhere in the song with the chord held: on with the pattern, on the new grid.
        Rig rig (Shape::pattern, "1 2 3 4");
        rig.press (0, { 60, 62, 64, 65 });
        rig.run (14000);
        rig.ppq = 100.0 + 0.1;
        const auto& notes = rig.run (20000);
        expectNotes (notes, { 60, 62, 64, 65, 60 }, "a jump");
        expectStarts (notes, { 0, 6000, 12000, 14000 + 3600, 14000 + 9600 }, "a jump");
    }

    void checkRateChanges()
    {
        {
            // A macro on Rate: only the note lengths switched on, on the song's grid.
            Rig rig;
            auto macro = std::make_shared<gallium::Macro>();
            macro->id = "speed";
            macro->value = 0.0f;
            rig.graph.addMacro (macro);
            rig.graph.attachMacroToPort ("speed", "arp", 1, 3.0f, 5.0f);
            rig.press (0, { 60 });
            rig.run (26000);
            macro->value = 0.45f;                                            // 3.9: nearest a 1/16
            rig.run (18000);
            macro->value = 1.0f;
            expectStarts (rig.run (12000), { 0, 12000, 24000, 30000, 36000, 42000, 45000, 48000, 51000, 54000 }, "a macro on Rate");
        }
        expect (gallium::TempoSync::nameOfLength (ArpeggiatorNode::lengthForRate (4.0)) == "1/16", "1/16 by name");
        for (const char* name : { "1/128", "1/128 t", "1/8 t", "1/4.", "4", "4.", "5/16", "7/8", "1/12", "4/63" })
        {
            const double length = gallium::TempoSync::lengthFromText (name);
            const double back = ArpeggiatorNode::lengthForRate ((float) ArpeggiatorNode::rateForLength (length));
            const bool onTheGrid = juce::String (name) != "4/63";
            expect (std::abs (back - length) < (onTheGrid ? 1.0e-11 : 1.0e-6), juce::String (name) + " comes back as " + juce::String (back, 12));
            expect (std::abs (gallium::TempoSync::lengthFromText (gallium::TempoSync::nameOfLength (back)) - length) < 1.0e-6,
                    juce::String (name) + " is called " + gallium::TempoSync::nameOfLength (back));
        }
    }

    void checkChain()
    {
        // One into another: the second climbs octaves of each of the first's notes.
        Rig rig (Shape::up, {}, true);
        rig.arp->rateInput.constantValue = 2.0f;                             // quarter notes
        rig.arp->gateInput.constantValue = 1.0f;
        rig.second->octavesInput.constantValue = 4.0f;
        rig.press (0, { 48, 52 });
        const auto& notes = rig.run (96000);
        expectNotes (notes, { 48, 60, 72, 84, 52, 64, 76, 88, 48, 60, 72, 84 }, "one arpeggiator into another");
        expectStarts (notes, { 0, 6000, 12000, 18000, 24000, 30000, 36000, 42000, 48000 }, "one arpeggiator into another");
    }

    void checkVoices()
    {
        // A voice box following an arpeggiator: one voice per note it plays,
        // each with its own pitch; none left on once the keys are up.
        Rig rig;
        auto osc = std::make_shared<gallium::OscillatorNode> ("osc");
        osc->editorPosition = { 100.0f, 100.0f };
        rig.graph.addNode (osc);
        rig.arp->editorPosition = { 120.0f, 120.0f };                        // in the box, but it still plays once for all of it
        gallium::NodeGraph::VoiceBox box;
        box.id = "box";
        box.bounds = { 0.0f, 0.0f, 400.0f, 400.0f };
        box.voices = 4;
        box.playing = std::make_shared<std::atomic<int>> (0);
        rig.graph.voiceBoxes.push_back (box);
        rig.graph.connect ("arp", 0, "osc", 0);
        rig.arp->gateInput.constantValue = 1.5f;
        rig.press (0, { 60, 64, 67 }).release (48000, { 60, 64, 67 });
        rig.run (20000);
        expect (box.playing->load() == 2, "two notes should overlap, not " + juce::String (box.playing->load()));
        rig.run (40000);
        expect (box.playing->load() == 0, juce::String (box.playing->load()) + " voices left on");
        for (const auto& n : rig.probe->notes)
            expect (n.end >= 0 && n.end <= 48000, "a note was left on");

        // An LFO in the same box turning its Rate runs once, before the voices; it isn't a loop.
        auto lfo = std::make_shared<gallium::OscillatorNode> ("lfo");
        lfo->frequencyInput.constantValue = 1.0f;
        lfo->editorPosition = { 100.0f, 200.0f };
        rig.graph.addNode (lfo);
        rig.graph.connect ("lfo", 0, "arp", 1);
        rig.engine.rebuild (rig.graph);
        expect (rig.engine.getLastError().isEmpty(), "an LFO on its Rate, in the voice box it plays: " + rig.engine.getLastError());
    }

    void checkText()
    {
        const auto read = [] (const juce::String& properties, juce::String& error)
        {
            const auto text = "{ \"nodes\": [ { \"id\": \"arp\", \"type\": \"Arpeggiator\", \"properties\": { " + properties + " } } ], \"connections\": [] }";
            auto parsed = gallium::parseGraphFromText (text, {});
            error = parsed.success ? juce::String() : parsed.error;
            return std::shared_ptr<gallium::NodeGraph> (parsed.graph.release());
        };

        juce::String error;
        const auto graph = read ("\"rate\": \"1/8 t\", \"gate\": 0.5, \"swing\": 0.25, \"octaves\": 3, \"shape\": \"Pattern\", \"restart\": false,"
                                 "\"pattern\": \"1 2:3 - - 1+3+5\", \"steps\": 4, \"velocities\": \"100 0 80\", \"synctriplet\": true", error);
        expect (error.isEmpty(), "couldn't read an arpeggiator: " + error);
        if (graph == nullptr || graph->getNodes().empty())
            return;

        auto* arp = dynamic_cast<ArpeggiatorNode*> (graph->getNodes().front().get());
        expect (arp != nullptr && arp->getSteps() == 4 && arp->getShape() == Shape::pattern && ! arp->restartOnChord
                    && arp->getNote (1, 1) == 3 && arp->getNote (4, 2) == 1 && arp->getNote (4, 4) == 1 && arp->getNote (3, 0) == 0
                    && arp->getStepVelocity (1) == 0 && arp->getStepVelocity (2) == 80 && arp->getStepVelocity (3) == 100
                    && arp->syncTriplet && arp->syncStraight,
                "an arpeggiator's settings didn't come through");

        const auto once = gallium::serializeGraphToText (*graph);
        const auto again = gallium::parseGraphFromText (once, {});
        expect (again.success && gallium::serializeGraphToText (*again.graph) == once, "an arpeggiator doesn't save as it was read:\n" + once);
        expect (once.contains ("\"rate\": \"1/8 t\"") && once.contains ("\"pattern\": \"1 2:3 - - 1+3+5\"") && once.contains ("\"velocities\": \"100 0 80 100\""),
                "an arpeggiator's text:\n" + once);

        for (const char* bad : { "\"pattern\": \"1 9\"", "\"pattern\": \"1 x\"", "\"pattern\": \"1:0\"", "\"shape\": \"sideways\"", "\"velocities\": \"loud\"" })
        {
            read (bad, error);
            expect (error.isNotEmpty(), juce::String ("should refuse ") + bad);
        }
    }

    void checkNoNotesNoCuts()
    {
        // With nothing held it asks for no cuts: only the grid's.
        Rig rig;
        rig.run (64 * 100);
        expect (rig.probe->pieces == 100, "an idle arpeggiator cut " + juce::String (rig.probe->pieces) + " pieces instead of 100");
    }
}

bool checkArpeggiator()
{
    ok = true;
    checkText();
    checkTiming();
    checkLongSong();
    checkWhenItStarts();
    checkSwingAndGate();
    checkShapes();
    checkPatterns();
    checkLoops();
    checkRateChanges();
    checkChain();
    checkVoices();
    checkNoNotesNoCuts();
    return ok;
}
