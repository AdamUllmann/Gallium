#include <JuceHeader.h>

#include "WavetableCheck.h"
#include "PluginProcessor.h"
#include "Editor/Settings.h"
#include "Graph/GraphText.h"
#include "Graph/PackLibrary.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Recordings.h"
#include "Graph/WavetableLibrary.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/Wavetable.h"

#include <cmath>
#include <complex>
#include <iostream>

namespace sounds = gallium::sounds;
namespace wavetables = gallium::wavetables;
using gallium::Wavetable;
using gallium::WavetableScan;

namespace
{
    constexpr int waveSize = Wavetable::waveSize;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    bool ok = true;
    void expect (bool condition, const juce::String& what)
    {
        if (! condition)
        {
            std::cerr << "wavetable check: " << what << "\n";
            ok = false;
        }
    }

    double toDb (double ratio) { return 20.0 * std::log10 (juce::jmax (1.0e-12, ratio)); }

    /** One wave, by the levels of its harmonics. */
    std::vector<float> waveOf (const std::function<double (int)>& level)
    {
        std::vector<double> sum ((size_t) waveSize);
        for (int h = 1; h < waveSize / 2; ++h)
            if (const double a = level (h); std::abs (a) > 0.0)
                for (int i = 0; i < waveSize; ++i)
                    sum[(size_t) i] += a * std::sin (twoPi * (double) ((juce::int64) h * i % waveSize) / waveSize);
        double peak = 0.0;
        for (double v : sum)
            peak = juce::jmax (peak, std::abs (v));
        std::vector<float> wave ((size_t) waveSize);
        for (size_t i = 0; i < wave.size(); ++i)
            wave[i] = (float) (sum[i] / peak);
        return wave;
    }
    double saw (int h) { return 1.0 / h; }
    double square (int h) { return h % 2 == 1 ? 1.0 / h : 0.0; }
    double bright (int h) { return h <= 700 ? 1.0 / std::sqrt ((double) h) : 0.0; } // much more at the top than any instrument

    std::vector<float> joined (std::initializer_list<std::vector<float>> waves)
    {
        std::vector<float> all;
        for (const auto& w : waves)
            all.insert (all.end(), w.begin(), w.end());
        return all;
    }

    /** The level of one frequency in some sound, through a window that hides its neighbours. */
    double levelAt (const std::vector<double>& windowed, double hz, double rate, double windowSum)
    {
        std::complex<double> sum;
        const auto turn = std::polar (1.0, -twoPi * hz / rate);
        std::complex<double> at = 1.0;
        for (double v : windowed)
        {
            sum += v * at;
            at *= turn;
        }
        return 2.0 * std::abs (sum) / windowSum;
    }

    //==========================================================================
    void everyPitch()
    {
        // Each harmonic at the level it should have, and nothing in between.
        double worstLevel = 0.0, worstNoise = -200.0;
        juce::String where, whereNoise;
        for (const auto& [name, level] : { std::pair<const char*, double (*) (int)> { "saw", saw }, { "square", square }, { "bright", bright } })
        {
            const auto wave = waveOf (level);
            const auto table = Wavetable::make (wave.data(), 1);
            const double scale = 1.0 / [&] { double p = 0.0; for (int i = 0; i < waveSize; ++i) { double v = 0.0; for (int h = 1; h < waveSize / 2; ++h) v += level (h) * std::sin (twoPi * (double) ((juce::int64) h * i % waveSize) / waveSize); p = juce::jmax (p, std::abs (v)); } return p; }();

            for (const double rate : { 44100.0, 48000.0, 96000.0 })
                for (const double hz : { 27.5, 61.7, 110.3, 311.1, 987.8, 2217.5, 5274.0, 11175.3 })
                {
                    const int length = hz < 100.0 ? 1 << 16 : 1 << 14;
                    std::vector<double> out ((size_t) length);
                    double sum = 0.0, phase = 0.123;
                    const double increment = hz / rate, allowed = Wavetable::harmonicsFor (increment, rate);
                    double energy = 0.0;
                    for (int i = 0; i < length; ++i)
                    {
                        // Blackman-Harris: 92 dB down four bins away.
                        const double t = twoPi * i / length, w = 0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t);
                        const double v = table->sample (0.0f, phase, allowed);
                        out[(size_t) i] = v * w;
                        energy += v * v * w * w;
                        sum += w;
                        phase += increment;
                        phase -= std::floor (phase);
                    }

                    // The harmonics.
                    double found = 0.0;
                    const double squares = [&] { double s = 0.0; for (int i = 0; i < length; ++i) { const double t = twoPi * i / length, w = 0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t); s += w * w; } return s; }();
                    for (int h = 1; h < 1023 && h * hz < rate / 2 - 200.0; ++h)
                    {
                        if (hz < 100.0 && h > 40 && h % 7 != 0)
                        {
                            // Every one would take a while: the rest are taken as they should be.
                            found += juce::square (level (h) * scale) * 0.5;
                            continue;
                        }
                        const double got = levelAt (out, h * hz, rate, sum), should = level (h) * scale;
                        found += got * got * 0.5;
                        if (should > 1.0e-4 && h * hz < 17500.0)
                            if (const double off = std::abs (toDb (got / should)); off > worstLevel)
                            {
                                worstLevel = off;
                                where = juce::String (name) + " at " + juce::String (hz) + " Hz, " + juce::String (rate) + ": harmonic " + juce::String (h) + ", " + juce::String (off, 2) + " dB off";
                            }
                    }

                    // What's between them, where it can be heard.
                    double noise = 0.0;
                    for (int k = 0; k < 40; ++k)
                    {
                        const double at = (k + 0.5) * hz;
                        if (at < 19500.0 && hz > 8.0 * rate / length)
                            noise = juce::jmax (noise, levelAt (out, at, rate, sum), levelAt (out, (k + 0.31) * hz, rate, sum));
                    }
                    if (const double db = toDb (noise / std::sqrt (energy / squares)); noise > 0.0 && db > worstNoise)
                    {
                        worstNoise = db;
                        whereNoise = juce::String (name) + " at " + juce::String (hz) + " Hz, " + juce::String (rate);
                    }
                }
        }
        std::cerr << "  levels within " << juce::String (worstLevel, 2) << " dB (" << where << "); between harmonics at most " << juce::String (worstNoise, 1) << " dB (" << whereNoise << ")\n";
        expect (worstLevel < 0.3, "a harmonic isn't at its level: " + where);
        expect (worstNoise < -70.0, "there's something between the harmonics: " + juce::String (worstNoise, 1) + " dB, " + whereNoise);
    }

    void gliding()
    {
        // Sliding up five octaves, the wave never jumps: compared with the same
        // phases played by a table that has only a sine, whose steps are smooth.
        const auto wave = waveOf (bright);
        const auto table = Wavetable::make (wave.data(), 1);
        const double rate = 48000.0;
        double phase = 0.0, worst = 0.0, at = 0.0;
        for (int i = 0; i < 20 * (int) rate; ++i)
        {
            const double hz = 60.0 * std::exp2 (5.0 * i / (20.0 * rate)), increment = hz / rate;
            const double allowed = Wavetable::harmonicsFor (increment, rate);
            // The same place in the cycle, just before and after the pitch moves on.
            const double here = table->sample (0.0f, phase, allowed);
            const double next = table->sample (0.0f, phase, Wavetable::harmonicsFor (increment * (1.0 + 1.0e-6), rate));
            if (std::abs (next - here) > worst)
            {
                worst = std::abs (next - here);
                at = hz;
            }
            phase += increment;
            phase -= std::floor (phase);
        }
        expect (worst < 1.0e-3, "the wave jumps by " + juce::String (worst, 5) + " as a note glides past " + juce::String (at, 1) + " Hz");
    }

    //==========================================================================
    /** Plays a table whose waves are all different while the position does something, and returns the sound. */
    std::vector<float> played (const Wavetable& table, const std::function<float (int)>& position, bool steady, float smooth, double hz, int length, int block = 64)
    {
        constexpr double rate = 48000.0;
        WavetableScan scan;
        scan.prepare (block);
        std::vector<float> out, positions ((size_t) block);
        double phase = 0.0;
        for (int i = 0; i < length; i += block)
        {
            for (int k = 0; k < block; ++k)
                positions[(size_t) k] = position (steady ? i : i + k);
            scan.run (positions.data(), steady, &smooth, true, table.getNumWaves(), rate, block);
            for (int k = 0; k < block; ++k)
            {
                out.push_back (scan.play (table, k, phase, Wavetable::harmonicsFor (hz / rate, rate)));
                phase += hz / rate;
                phase -= std::floor (phase);
            }
        }
        return out;
    }

    /** The sharpest corner in a sound: how far any sample is from the middle of its neighbours. */
    float sharpest (const std::vector<float>& v)
    {
        float most = 0.0f;
        for (size_t i = 1; i + 1 < v.size(); ++i)
            most = juce::jmax (most, std::abs (v[i] - 0.5f * (v[i - 1] + v[i + 1])));
        return most;
    }

    void moving()
    {
        // Where it is, once it has settled.
        const auto at = [] (float position, float smooth, int waves) { return WavetableScan::settled (position, smooth, waves); };
        expect (std::abs (at (0.0f, 1.0f, 5)) < 1.0e-5f && std::abs (at (1.0f, 1.0f, 5) - 4.0f) < 1.0e-5f && std::abs (at (0.55f, 1.0f, 5) - 2.2f) < 1.0e-5f, "smooth, WT Position isn't where it should be");
        const auto is = [] (float a, float b) { return std::abs (a - b) < 1.0e-5f; };
        expect (is (at (0.55f, 0.0f, 5), 2.0f) && is (at (0.64f, 0.0f, 5), 3.0f) && is (at (0.0f, 0.0f, 5), 0.0f) && is (at (1.0f, 0.0f, 5), 4.0f), "snapping, WT Position isn't on the nearest wave");
        expect (is (at (0.55f, 0.5f, 5), 2.0f) && is (at (0.625f, 0.5f, 5), 2.5f) && is (at (0.69f, 0.5f, 5), 3.0f), "half smooth, it doesn't hold each wave and blend in between");
        expect (is (at (0.7f, 1.0f, 1), 0.0f) && is (at (std::nanf (""), 0.3f, 7), 0.0f) && is (at (99.0f, 1.0f, 7), 6.0f) && is (at (-3.0f, 0.0f, 7), 0.0f), "a position that isn't from 0 to 1 is somewhere odd");

        // Four sines of one pitch, each louder than the last or upside down:
        // stepping between them, any click is a sharp corner.
        const auto sine = waveOf ([] (int h) { return h == 1 ? 1.0 : 0.0; });
        auto waves = joined ({ sine, sine, sine, sine });
        for (int i = 0; i < waveSize; ++i)
        {
            waves[(size_t) i] *= 0.3f;
            waves[(size_t) (waveSize + i)] *= -1.0f;
            waves[(size_t) (3 * waveSize + i)] *= -0.5f;
        }
        const auto table = Wavetable::make (waves.data(), 4);
        const double hz = 200.0;
        const float still = sharpest (played (*table, [] (int) { return 0.33333f; }, true, 0.0f, hz, 48000));
        struct Case { const char* what; std::function<float (int)> position; bool steady; };
        const Case cases[] {
            { "a slow LFO", [] (int i) { return 0.5f - 0.5f * (float) std::cos (twoPi * 0.5 * i / 48000.0); }, false },
            { "a fast LFO", [] (int i) { return 0.5f - 0.5f * (float) std::cos (twoPi * 9.0 * i / 48000.0); }, false },
            { "a saw LFO", [] (int i) { return (float) std::fmod (i / 6000.0, 1.0); }, false },
            { "sample and hold", [] (int i) { return juce::Random ((juce::int64) (i / 4800) * 7919 + 13).nextFloat(); }, false },
            { "a knob", [] (int i) { return i < 10000 ? 0.0f : i < 20000 ? 1.0f : i < 20500 ? 0.4f : 0.6f; }, true },
            { "automation", [] (int i) { return (float) std::fmod (i / 40000.0, 1.0); }, true },
        };
        for (const auto& c : cases)
            for (const float smooth : { 0.0f, 0.3f, 1.0f })
            {
                // A sine that fades into another turns a little sharper. A step would be a thousand times as sharp.
                const float s = sharpest (played (*table, c.position, c.steady, smooth, hz, 96000));
                expect (s < still * 40.0f, juce::String (c.what) + " moving WT Position clicks, at Smooth " + juce::String (smooth) + ": " + juce::String (s / still, 1) + " times as sharp as the wave");
            }

        // Moved as fast as sound, it follows every sample.
        const auto fast = [] (int i) { return 0.5f + 0.5f * (float) std::sin (twoPi * 700.0 * i / 48000.0); };
        const auto wild = played (*table, fast, false, 1.0f, hz, 4800);
        double off = 0.0, phase = 0.0;
        for (int i = 0; i < 4800; ++i)
        {
            off = juce::jmax (off, (double) std::abs (wild[(size_t) i] - table->sample (fast (i) * 3.0f, phase, 100.0)));
            phase += hz / 48000.0;
            phase -= std::floor (phase);
        }
        expect (off < 1.0e-4, "moved at 700 Hz, WT Position lags behind");
    }

    //==========================================================================
    juce::File temp;

    /** A WAV file as other programs write them, with whatever chunks before its sound. */
    juce::File writeWav (const juce::String& name, const std::vector<float>& samples, const juce::String& clm = {})
    {
        juce::MemoryOutputStream data, out;
        for (float v : samples)
            data.writeShort ((short) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, v) * 32767.0f));
        juce::MemoryOutputStream chunks;
        chunks.write ("fmt ", 4);
        chunks.writeInt (16);
        chunks.writeShort (1);
        chunks.writeShort (1);
        chunks.writeInt (44100);
        chunks.writeInt (88200);
        chunks.writeShort (2);
        chunks.writeShort (16);
        if (clm.isNotEmpty())
        {
            chunks.write ("clm ", 4);
            chunks.writeInt (clm.length());
            chunks.write (clm.toRawUTF8(), (size_t) ((clm.length() + 1) & ~1));
        }
        chunks.write ("data", 4);
        chunks.writeInt ((int) data.getDataSize());
        chunks << data.getMemoryBlock();
        out.write ("RIFF", 4);
        out.writeInt (4 + (int) chunks.getDataSize());
        out.write ("WAVE", 4);
        out << chunks.getMemoryBlock();
        const auto file = temp.getChildFile (name);
        file.getParentDirectory().createDirectory();
        file.replaceWithData (out.getData(), out.getDataSize());
        return file;
    }

    /** How different two waves are, in dB below the first. */
    double apart (const float* a, const float* b)
    {
        double difference = 0.0, energy = 0.0;
        for (int i = 0; i < waveSize; ++i)
        {
            difference += juce::square ((double) a[i] - b[i]);
            energy += juce::square ((double) a[i]);
        }
        return 10.0 * std::log10 (juce::jmax (1.0e-20, difference / juce::jmax (1.0e-20, energy)));
    }

    std::vector<float> cycles (const std::function<double (int)>& level, int size, int count, int harmonics)
    {
        std::vector<float> v;
        for (int c = 0; c < count; ++c)
            for (int i = 0; i < size; ++i)
            {
                double s = 0.0;
                for (int h = 1; h <= harmonics; ++h)
                    s += level (h) * std::sin (twoPi * h * i / size) * (c + 1.0) / count;
                v.push_back ((float) (0.5 * s));
            }
        return v;
    }

    void files()
    {
        const auto same = [] (const juce::File& file, int waves, int harmonics, const juce::String& what)
        {
            const auto table = wavetables::from (sounds::open (file));
            expect (table != nullptr && table->getNumWaves() == waves, what + " has " + juce::String (table != nullptr ? table->getNumWaves() : 0) + " waves, not " + juce::String (waves));
            if (table == nullptr)
                return;
            const auto should = cycles (saw, waveSize, waves, harmonics);
            const auto scaled = Wavetable::make (should.data(), waves);
            for (int w = 0; w < waves; ++w)
                expect (apart (scaled->getWave (w), table->getWave (w)) < -55.0, what + ": wave " + juce::String (w + 1) + " isn't what's in the file");
            expect (wavetables::isWavetable (sounds::open (file)), what + " isn't taken for a wavetable");
        };
        same (writeWav ("plain.wav", cycles (saw, 2048, 7, 30)), 7, 30, "a file of 2048-sample waves");
        same (writeWav ("serum.wav", cycles (saw, 2048, 3, 30), "<!>2048 01000000 wavetable (www.xferrecords.com)"), 3, 30, "a file that says its waves have 2048 samples");
        same (writeWav ("short.wav", cycles (saw, 256, 9, 30), "<!>256 00000000 wavetable"), 9, 30, "a file that says its waves have 256 samples");
        same (writeWav ("long.wav", cycles (saw, 4096, 5, 30), "<!>4096 x"), 5, 30, "a file that says its waves have 4096 samples");
        same (writeWav ("single.wav", cycles (saw, 600, 1, 30)), 1, 30, "a file with one cycle of 600 samples");
        same (writeWav ("odd.wav", cycles (saw, 337, 4, 30), "<!>337 "), 4, 30, "a file of 337-sample waves");
        {
            std::vector<float> many = cycles (saw, 2048, 1, 3);
            std::vector<float> all;
            for (int i = 0; i < 300; ++i)
                all.insert (all.end(), many.begin(), many.end());
            const auto table = wavetables::from (sounds::open (writeWav ("too many.wav", all, "<!>2048 ")));
            expect (table != nullptr && table->getNumWaves() == Wavetable::maxWaves, "a file with 300 waves doesn't stop at 256");
        }
        expect (! wavetables::isWavetable (sounds::open (writeWav ("sound.wav", std::vector<float> (50000, 0.1f)))), "a sound is taken for a wavetable");
        for (const auto* bad : { "<!>", "<!>0 ", "<!>-5", "<!>99999999999", "hello", "<!>abc" })
            expect (wavetables::from (sounds::open (writeWav ("bad.wav", cycles (saw, 2048, 2, 30), bad))) != nullptr, "a file with \"" + juce::String (bad) + "\" in it can't be read");
        expect (wavetables::from (sounds::open (writeWav ("silent.wav", std::vector<float> (4096, 0.0f)))) != nullptr, "a silent table isn't one");
        expect (wavetables::from (nullptr) == nullptr, "no file has a table in it");

        // One we write, read by us.
        const auto waves = joined ({ waveOf (saw), waveOf (square) });
        const auto file = temp.getChildFile ("ours.wav");
        const auto data = wavetables::toWav (waves.data(), 2);
        file.replaceWithData (data.getData(), data.getSize());
        const auto back = wavetables::from (sounds::open (file)), was = Wavetable::make (waves.data(), 2);
        expect (back != nullptr && back->getNumWaves() == 2 && apart (was->getWave (1), back->getWave (1)) < -120.0, "a table we save isn't the same when it's opened");

        // Written out.
        const auto lists = [] (const char* json) { return wavetables::fromLists (juce::JSON::parse (json)); };
        const auto two = lists ("[[0, 1, 0, -1], [1, 1, -1, -1]]"), one = lists ("[0, 1, 0, -1]");
        expect (two != nullptr && two->getNumWaves() == 2 && one != nullptr && one->getNumWaves() == 1 && apart (one->getWave (0), two->getWave (0)) < -100.0, "a table written out in a patch isn't one");
        expect (one != nullptr && std::abs (one->getWave (0)[512] - 1.0f) < 1.0e-4f && std::abs (one->getWave (0)[256] - 0.5f) < 1.0e-4f, "a table written out isn't joined by straight lines");
        for (const auto* bad : { "[]", "{}", "5", "[[]]", "[[0, 1], 5]" })
            expect (lists (bad) == nullptr, juce::String (bad) + " is taken for a table");

        // The built-in ones.
        expect (! wavetables::builtIn().empty(), "there are no built-in wavetables");
        juce::StringArray names, categories;
        for (const auto& e : wavetables::builtIn())
        {
            const auto table = wavetables::builtIn (e.name);
            expect (table != nullptr && table->getNumWaves() > 1, e.name + " can't be loaded");
            expect (! names.contains (e.name) && ! e.name.containsChar ('.') && e.category.isNotEmpty() && e.description.isNotEmpty(), e.name + " isn't listed properly");
            expect (categories.isEmpty() || categories[categories.size() - 1] == e.category || ! categories.contains (e.category), e.name + "'s category is in two places");
            names.add (e.name);
            categories.add (e.category);
        }
    }

    //==========================================================================
    juce::String patchWith (const juce::String& properties, const juce::String& extraNodes = {}, const juce::String& extraCables = {})
    {
        return "{ \"format\": \"gallium-project\", \"version\": 10, \"name\": \"Table\", \"graphs\": {}, \"root\": { \"id\": \"main\", \"name\": \"Table\", \"nodes\": ["
               " { \"id\": \"osc\", \"type\": \"Oscillator\", \"x\": 25000, \"y\": 25000, \"properties\": { \"frequency\": 110, " + properties + " } }," + extraNodes
             + " { \"id\": \"out\", \"type\": \"AudioOutput\", \"x\": 25400, \"y\": 25000 } ],"
               " \"connections\": [ " + extraCables + " { \"from\": \"osc.Out\", \"to\": \"out.Left\" } ], \"macros\": [] } }";
    }

    std::unique_ptr<GalliumAudioProcessor> open (const juce::String& state)
    {
        auto p = std::make_unique<GalliumAudioProcessor>();
        juce::MemoryBlock data;
        juce::MemoryOutputStream (data, false).writeString (state);
        p->setStateInformation (data.getData(), (int) data.getSize());
        expect (p->getUnopenedStateReason().isEmpty(), "a patch won't open: " + p->getUnopenedStateReason());
        return p;
    }

    juce::String save (GalliumAudioProcessor& p)
    {
        juce::MemoryBlock data;
        p.getStateInformation (data);
        return juce::MemoryInputStream (data, false).readString();
    }

    std::vector<float> play (GalliumAudioProcessor& p, int length = 9600, int block = 480)
    {
        p.setPlayConfigDetails (2, 2, 48000.0, block);
        p.prepareToPlay (48000.0, block);
        std::vector<float> all;
        for (int at = 0; at < length; at += block)
        {
            juce::AudioBuffer<float> piece (2, block);
            piece.clear();
            juce::MidiBuffer none;
            p.processBlock (piece, none);
            all.insert (all.end(), piece.getReadPointer (0), piece.getReadPointer (0) + block);
        }
        return all;
    }
    float loudest (const std::vector<float>& v) { float m = 0.0f; for (float x : v) m = juce::jmax (m, std::abs (x)); return m; }

    void patches()
    {
        const auto osc = [] (GalliumAudioProcessor& p) -> gallium::OscillatorNode& { return dynamic_cast<gallium::OscillatorNode&> (*p.graph.findNode ("osc")); };
        const auto name = wavetables::defaultName();

        // A built-in one, by name.
        {
            auto p = open (patchWith ("\"waveform\": \"wavetable\", \"table\": \"" + name + "\", \"wtposition\": 0.4, \"wtsmooth\": 0.25"));
            const auto before = play (*p);
            const auto text = save (*p);
            expect (loudest (before) > 0.1f && text.contains ("\"table\": \"" + name + "\"") && text.contains ("\"wtposition\"") && ! text.contains ("\"sounds\""), "a built-in table isn't saved by its name");
            expect (play (*open (text)) == before, "reopened, a wavetable sounds different");
            expect (std::abs (osc (*p).getShownTablePosition() - WavetableScan::settled (0.4f, 0.25f, osc (*p).getTable()->getNumWaves())) < 1.0e-4f, "the position shown isn't where it is");
        }
        // With no table said, there's one to start with. Without a wavetable, nothing's saved that an older Gallium can't read.
        expect (loudest (play (*open (patchWith ("\"waveform\": \"wavetable\"")))) > 0.1f, "a wavetable Oscillator without a table is silent");
        expect ((int) juce::JSON::parse (save (*open (patchWith ("\"waveform\": \"saw\""))))["version"] == 4, "a patch without a wavetable isn't saved as it always was");
        expect ((int) juce::JSON::parse (save (*open (patchWith ("\"waveform\": \"saw\"", " { \"id\": \"lfo\", \"type\": \"Oscillator\" },", " { \"from\": \"lfo.Out\", \"to\": \"osc.WT Position\" },"))))["version"] == 10, "a cable into WT Position isn't version 10");

        // Written out, it stays written out.
        {
            auto p = open (patchWith ("\"waveform\": \"wavetable\", \"table\": [[0, 1, 0, -1], [1, 1, -1, -1]], \"wtposition\": 1"));
            const auto text = juce::JSON::toString (juce::JSON::parse (save (*p)), true).removeCharacters (" ");
            expect (loudest (play (*p)) > 0.1f && text.contains ("\"table\":[[0,1,0,-1],[1,1,-1,-1]]"), "a table written out in a patch isn't kept as it is");
        }

        // From a file: in the project, beside the patch, in the Wavetables folder, missing.
        const auto waves = joined ({ waveOf (saw), waveOf (square), waveOf (bright) });
        const auto data = wavetables::toWav (waves.data(), 3);
        const auto file = temp.getChildFile ("Mine/Odd one.wav");
        file.create();
        file.replaceWithData (data.getData(), data.getSize());
        juce::String state;
        std::vector<float> before;
        const auto patch = temp.getChildFile ("Patches/Table.json");
        patch.create();
        {
            auto p = open (patchWith ("\"waveform\": \"wavetable\""));
            expect (osc (*p).loadTable (file) && ! osc (*p).loadTable (temp.getChildFile ("not there.wav")) && osc (*p).getTableName().startsWith ("Odd one.wav|"), "a table can't be loaded from a file");
            osc (*p).tablePositionInput.constantValue = 0.5f;
            before = play (*p);
            state = save (*p);
            juce::String error;
            juce::StringArray problems;
            expect (p->project.saveProject (patch, error, problems) && problems.isEmpty(), "a patch with a table can't be saved: " + error);
            const auto text = patch.loadFileAsString();
            expect (text.contains ("\"table\": \"Odd one.wav\"") && ! text.contains ("\"sounds\"") && sounds::folder (sounds::Kind::wavetable).getChildFile ("Odd one.wav").existsAsFile(), "a saved patch's table isn't in the Wavetables folder, by its name");
        }
        file.deleteFile();
        expect (loudest (before) > 0.1f && play (*open (state)) == before, "without its file, a project lost its table");
        expect (play (*open (patch.loadFileAsString())) == before, "a saved patch doesn't find its table");
        sounds::folder (sounds::Kind::wavetable).getChildFile ("Odd one.wav").moveFileTo (temp.getChildFile ("away.wav"));
        {
            auto p = open (patch.loadFileAsString());
            expect (osc (*p).isTableMissing() && p->project.getMissingSounds() == juce::StringArray { "Odd one.wav" } && loudest (play (*p)) < 1.0e-5f, "a missing table isn't noticed, or makes a sound");
            expect (save (*p).contains ("\"table\": \"Odd one.wav\""), "a missing table's name was lost");
        }

        // One note at a time or a chord, in a voice box or not, moved by a cable or not: the same at any block size.
        const juce::String lfo = " { \"id\": \"lfo\", \"type\": \"Oscillator\", \"properties\": { \"frequency\": 3, \"volume\": 4 } },", cable = " { \"from\": \"lfo.Out\", \"to\": \"osc.WT Position\" },";
        for (const auto* smooth : { "0", "0.5", "1" })
        {
            const auto text = patchWith ("\"waveform\": \"wavetable\", \"wtsmooth\": " + juce::String (smooth), lfo, cable);
            const auto big = play (*open (text), 9600, 960), small = play (*open (text), 9600, 32);
            float off = 0.0f;
            for (size_t i = 0; i < big.size(); ++i)
                off = juce::jmax (off, std::abs (big[i] - small[i]));
            expect (off < 1.0e-5f, "a moving wavetable sounds different at another block size: " + juce::String (off));
        }
    }
}

bool checkWavetables()
{
    temp = juce::File::createTempFile ("gallium-wavetable-check");
    temp.createDirectory();
    const juce::SharedResourcePointer<gallium::settings::SettingsManager> settings; // read now, or the first patch opened would read them and put the folders back
    sounds::setFolder (sounds::Kind::wavetable, temp.getChildFile ("Wavetables"));
    const auto cleanUp = juce::ScopeGuard { []
    {
        sounds::setFolder (sounds::Kind::wavetable, juce::File());
        temp.deleteRecursively();
    } };

    if (std::getenv ("TIMING") != nullptr)
    {
        for (const int n : { 16, 64, 256 })
        {
            std::vector<float> waves;
            const auto w = waveOf (saw);
            for (int i = 0; i < n; ++i)
                waves.insert (waves.end(), w.begin(), w.end());
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const auto table = Wavetable::make (waves.data(), n);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            float sum = 0.0f;
            double phase = 0.0;
            constexpr int reads = 10000000;
            for (int i = 0; i < reads; ++i)
            {
                sum += table->sample (5.3f, phase, 200.0);
                phase += 0.0029;
                phase -= std::floor (phase);
            }
            const auto t2 = juce::Time::getMillisecondCounterHiRes();
            std::cerr << n << " waves: " << t1 - t0 << " ms to build, " << (t2 - t1) * 1.0e6 / reads << " ns a sample " << (sum > 1e9f ? "!" : "") << "\n";
        }
    }

    everyPitch();
    gliding();
    moving();
    files();
    patches();
    return ok;
}
