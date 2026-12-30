#include <JuceHeader.h>

#include "WavetableCheck.h"
#include "PluginProcessor.h"
#include "Editor/Settings.h"
#include "Graph/GraphText.h"
#include "Graph/PackLibrary.h"
#include "Graph/PatchLibrary.h"
#include "Graph/Recordings.h"
#include "Graph/WavetableLibrary.h"
#include "Graph/WavetableMaker.h"
#include "Nodes/OscillatorNode.h"
#include "Nodes/WaveHarmonics.h"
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
    std::vector<float> played (const Wavetable& table, const std::function<float (int)>& position, bool steady, float blend, double hz, int length, int block = 64)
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
            scan.run (positions.data(), steady, &blend, true, table.getNumWaves(), rate, block);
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
        const auto at = [] (float position, float blend, int waves) { return WavetableScan::settled (position, blend, waves); };
        expect (std::abs (at (0.0f, 1.0f, 5)) < 1.0e-5f && std::abs (at (1.0f, 1.0f, 5) - 4.0f) < 1.0e-5f && std::abs (at (0.55f, 1.0f, 5) - 2.2f) < 1.0e-5f, "blending, WT Position isn't where it should be");
        const auto is = [] (float a, float b) { return std::abs (a - b) < 1.0e-5f; };
        expect (is (at (0.55f, 0.0f, 5), 2.0f) && is (at (0.64f, 0.0f, 5), 3.0f) && is (at (0.0f, 0.0f, 5), 0.0f) && is (at (1.0f, 0.0f, 5), 4.0f), "not blending, WT Position isn't on the nearest wave");
        expect (is (at (0.55f, 0.5f, 5), 2.0f) && is (at (0.625f, 0.5f, 5), 2.5f) && is (at (0.69f, 0.5f, 5), 3.0f), "half blending, it doesn't hold each wave and blend in between");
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
            for (const float blend : { 0.0f, 0.3f, 1.0f })
            {
                // A sine that fades into another turns a little sharper. A step would be a thousand times as sharp.
                const float s = sharpest (played (*table, c.position, c.steady, blend, hz, 96000));
                expect (s < still * 40.0f, juce::String (c.what) + " moving WT Position clicks, at WT Blend " + juce::String (blend) + ": " + juce::String (s / still, 1) + " times as sharp as the wave");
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

        // Every one that's been released, and what's in it: patches name them,
        // so none can be changed or left out (docs/dev/COMPATIBILITY.md). One
        // that's new goes on the list as it's released.
        struct Released { const char* name; const char* id; };
        for (const auto& r : std::initializer_list<Released> {
                 { "Basic Shapes", "77ac38153c2450b3" }, { "Pulse Width", "e77dea6088c790d7" }, { "Harmonic Ladder", "3e5757e550f8a7fe" }, { "Drawbars", "0d6eb3b2a6d03616" },
                 { "Hard Sync", "ffd59bb9f0f80eee" }, { "Acid Sweep", "d4fc0e0e05b8a478" }, { "Wavefolder", "5c452dace730f926" }, { "Reese", "b499ed53d7b25201" },
                 { "FM Sweep", "b3ef7d5691af5518" }, { "Phase Bend", "8afd2c5c2a8cb2cb" }, { "Bit Steps", "67bf5ccab2b16dc4" }, { "Glass", "ee611669a740ae48" },
                 { "Ooh Aah", "0f82cc1b7d4ce8db" }, { "Overtone Singer", "b39f7766b51d4ee6" }, { "Bloom", "2bb95d3fc6d73e12" }, { "Overdrive", "611af612af09d6a1" },
                 { "Growl", "ba6375f90400b039" }, { "Metal", "0f69abe332210e81" }, { "Drift", "e238e5c868c3ddd6" }, { "Comb", "d6d5e6cf700cc668" } })
        {
            std::vector<juce::int16> samples;
            for (const float v : wavetables::wavesOf ({ r.name, {}, {}, {} }))
                samples.push_back ((juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (v * 32768.0f)));
            const auto id = gallium::recordings::idFor (samples.data(), samples.size() * sizeof (juce::int16));
            expect (id == r.id, juce::String (r.name) + " isn't what was released: " + id);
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
            auto p = open (patchWith ("\"waveform\": \"wavetable\", \"table\": \"" + name + "\", \"wtposition\": 0.4, \"wtblend\": 0.25"));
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
        for (const auto* blend : { "0", "0.5", "1" })
        {
            const auto text = patchWith ("\"waveform\": \"wavetable\", \"wtblend\": " + juce::String (blend), lfo, cable);
            const auto big = play (*open (text), 9600, 960), small = play (*open (text), 9600, 32);
            float off = 0.0f;
            for (size_t i = 0; i < big.size(); ++i)
                off = juce::jmax (off, std::abs (big[i] - small[i]));
            expect (off < 1.0e-5f, "a moving wavetable sounds different at another block size: " + juce::String (off));
        }
    }

    //==========================================================================
    void fromSounds()
    {
        // Any sound can be made into a wavetable.
        const auto make = [] (const std::function<double (int, double&)>& sound, int length, double rate, int channels, const juce::String& what)
        {
            sounds::Audio audio;
            audio.buffer.setSize (channels, length);
            audio.numFrames = length;
            audio.numChannels = channels;
            audio.sampleRate = rate;
            double phase = 0.0;
            for (int i = 0; i < length; ++i)
            {
                const auto v = (float) sound (i, phase);
                for (int c = 0; c < channels; ++c)
                    audio.buffer.setSample (c, i, v);
            }
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto waves = wavetables::makeFromSound (audio);
            const auto took = juce::Time::getMillisecondCounterHiRes() - began;
            if (std::getenv ("TIMING") != nullptr)
                std::cerr << "  " << what << ": " << juce::String (took, 0) << " ms\n";
            expect (took < 3000.0, what + " takes " + juce::String (took / 1000.0, 1) + " s");
            expect (std::all_of (waves.begin(), waves.end(), [] (float v) { return std::abs (v) <= 1.0001f; }), what + " makes waves past full scale");
            return waves;
        };
        const auto harmonicsOf = [] (const std::vector<float>& waves, int wave) { return gallium::WaveHarmonics (waves.data() + (size_t) wave * waveSize, waveSize); };
        // How much quieter a blend half-way between two neighbours is than they are, at worst.
        const auto dip = [] (const std::vector<float>& waves)
        {
            double worst = 0.0;
            for (size_t w = 0; w + 1 < waves.size() / waveSize; ++w)
            {
                double alone = 0.0, together = 0.0;
                for (size_t i = 0; i < waveSize; ++i)
                {
                    const double a = waves[w * waveSize + i], b = waves[(w + 1) * waveSize + i];
                    alone += (a * a + b * b) / 2;
                    together += juce::square ((a + b) / 2);
                }
                worst = juce::jmin (worst, 0.5 * toDb (together / alone));
            }
            return worst;
        };

        // A note that slides up a fifth as its harmonics open up, on two channels.
        const double rate = 48000.0;
        const int length = 2 * (int) rate;
        auto waves = make ([&] (int i, double& phase)
        {
            const double t = (double) i / length, hz = 110.0 * std::pow (1.5, t);
            phase += hz / rate;
            double v = 0.0;
            for (int h = 1; h <= 40; ++h)
                v += std::sin (twoPi * h * phase) / h * std::exp (-h / (1.0 + 20.0 * t));
            return 0.4 * v * (1.0 - 0.7 * t);
        }, length, rate, 2, "a note that slides up");
        expect (waves.size() == 64 * waveSize, "a note makes " + juce::String (waves.size() / waveSize) + " waves, not 64");
        if (waves.size() == 64 * waveSize)
        {
            for (const int w : { 0, 21, 42, 63 })
            {
                const auto h = harmonicsOf (waves, w);
                const double t = w / 63.0, should = 0.25 * std::exp (-3.0 / (1.0 + 20.0 * t)), is = h.level[4] / h.level[1];
                expect (std::abs (is - should) < 0.02 + 0.1 * should, "wave " + juce::String (w + 1) + " made from a note has its 4th harmonic at " + juce::String (is, 3) + ", not " + juce::String (should, 3));
            }
            expect (dip (waves) > -0.3, "waves made from a note don't line up: a blend is " + juce::String (dip (waves), 1) + " dB quieter");
        }

        // The lowest note there is, the highest, and at other rates.
        for (const auto& [hz, at] : { std::pair<double, double> { 31.0, 44100.0 }, { 1300.0, 44100.0 }, { 55.0, 96000.0 }, { 220.0, 22050.0 } })
        {
            const auto tone = make ([hz = hz, at = at] (int, double& phase) { phase += hz / at; return 0.1 * (std::sin (twoPi * phase) + 0.5 * std::sin (3 * twoPi * phase)); }, (int) at, at, 1, "a " + juce::String (hz) + " Hz tone");
            const auto h = harmonicsOf (tone, 31);
            expect (std::abs (h.level[3] / h.level[1] - 0.5f) < 0.03f && h.level[2] < 0.03f && std::abs (h.phase[1]) < 0.1f, "a wave made from a " + juce::String (hz) + " Hz tone isn't one cycle of it: " + juce::String (h.level[1], 2) + ", " + juce::String (h.level[2], 2) + ", " + juce::String (h.level[3], 2));
        }

        // No pitch, hardly any sound, and none.
        juce::Random random (3);
        expect (make ([&] (int, double&) { return random.nextFloat() - 0.5; }, 100000, rate, 1, "noise").size() == 64 * waveSize, "noise can't be made into a wavetable");
        expect (make ([] (int i, double&) { return i < 5 ? 0.5 : 0.0; }, 100, rate, 1, "a click").size() == 64 * waveSize, "a click can't be made into a wavetable");
        expect (make ([] (int, double&) { return 0.0; }, 10000, rate, 2, "silence").empty(), "silence makes a wavetable");
    }

    //==========================================================================
    /** The harmonics of a sound with 512 samples to a cycle, over 8 cycles of it. */
    gallium::WaveHarmonics heard (const std::vector<float>& sound)
    {
        std::vector<float> cycle (512, 0.0f);
        for (size_t i = 0; i < 8 * cycle.size(); ++i)
            cycle[i % cycle.size()] += sound[4096 + i] / 8.0f;
        return { cycle.data(), (int) cycle.size() };
    }

    /** Whether they're the harmonics that were asked for, both up to 64. */
    void compare (const gallium::WaveHarmonics& found, const gallium::WaveHarmonics& wanted, const juce::String& what)
    {
        float loudest = 0.0f;
        for (int h = 1; h <= 64; ++h)
            loudest = juce::jmax (loudest, wanted.level[(size_t) h]);
        double off = 0.0, turned = 0.0;
        int where = 0;
        for (size_t h = 1; h <= 64; ++h)
        {
            const double should = wanted.level[h] / loudest, is = found.level[h];
            const double error = should > 0.02 ? std::abs (toDb (is / should)) : 20.0 * std::abs (is - should);
            if (error > off)
            {
                off = error;
                where = (int) h;
            }
            if (should > 0.05)
                turned = juce::jmax (turned, std::abs (std::remainder ((double) found.phase[h] - wanted.phase[h], twoPi)));
        }
        expect (off < 0.3, what + ": harmonic " + juce::String (where) + " is " + juce::String (off, 2) + " dB off");
        expect (turned < 0.03, what + ": a harmonic's phase is off by " + juce::String (turned * 180.0 / juce::MathConstants<double>::pi, 1) + " degrees");
    }

    void harmonics()
    {
        // What the waveform editor's Harmonics view makes: just the harmonics
        // that were asked for, in the wave, out of the Oscillator, and once the
        // patch has been saved and opened again.
        const auto osc = [] (GalliumAudioProcessor& p) -> gallium::OscillatorNode& { return dynamic_cast<gallium::OscillatorNode&> (*p.graph.findNode ("osc")); };
        juce::Random random (5);
        for (int trial = 0; trial < 48; ++trial)
        {
            const bool isTable = trial % 2 == 1;
            const int size = isTable ? waveSize : gallium::CustomWave::numPoints;
            std::vector<float> wave ((size_t) size);
            for (int i = 0; i < size; ++i)
                switch (trial / 2 % 4)
                {
                    case 0:  break; // silence
                    case 1:  wave[(size_t) i] = (float) std::sin (twoPi * i / size); break;
                    case 2:  wave[(size_t) i] = 0.7f - 1.4f * (float) i / (float) size; break;
                    default: wave[(size_t) i] = random.nextFloat() * 1.6f - 0.8f; break;
                }
            const auto original = wave;
            const auto which = (isTable ? "a wavetable's wave, " : "a waveform, ") + juce::String (trial);
            const auto difference = [&] { float most = 0.0f; for (size_t i = 0; i < wave.size(); ++i) most = juce::jmax (most, std::abs (wave[i] - original[i])); return most; };

            // There and back. Everything up as far as it goes, and back down.
            gallium::WaveHarmonics h (wave.data(), size);
            if (trial / 2 % 4 != 2) // that has a little DC, which is left out
            {
                float middle = 0.0f;
                for (float v : original) middle += v / (float) size;
                h.write (wave.data(), size);
                for (auto& v : wave) v += middle;
                expect (difference() < 2.0e-5f, which + " isn't the same from its harmonics: " + juce::String (difference(), 6));
                const auto levels = h.level;
                for (int i = 1; i <= 64; ++i)
                    h.level[(size_t) i] = 1.0f;
                h.write (wave.data(), size);
                h.level = levels;
                h.write (wave.data(), size);
                for (auto& v : wave) v += middle;
                expect (difference() < 2.0e-5f, which + " isn't the same once its harmonics have been turned up and back down: " + juce::String (difference(), 6));
            }

            // Changed as a hand on the bars would.
            for (int i = 1; i <= 64; ++i)
                if (random.nextInt (3) > 0)
                {
                    h.setLevel (i, random.nextInt (4) == 0 ? 1.0f : random.nextInt (4) == 0 ? 0.0f : random.nextFloat());
                    if (random.nextInt (3) == 0)
                        h.phase[(size_t) i] = (float) (random.nextDouble() * twoPi - twoPi / 2);
                }
            h.write (wave.data(), size);
            for (float v : wave)
                expect (std::abs (v) <= 1.0f, which + " goes past full scale");
            compare ({ wave.data(), size }, h, which);

            auto p = open (patchWith ("\"waveform\": \"saw\""));
            osc (*p).frequencyInput.constantValue = 48000.0f / 512.0f;
            if (isTable)
            {
                const auto all = joined ({ waveOf (saw), wave, waveOf (square) });
                osc (*p).setOwnTable (all.data(), 3, "Mine");
                osc (*p).tablePositionInput.constantValue = 0.5f;
                osc (*p).setWaveform (gallium::OscillatorNode::Waveform::wavetable);
            }
            else
            {
                gallium::CustomWave::Shape shape;
                std::copy (wave.begin(), wave.end(), shape.begin());
                osc (*p).setCustomWave (shape);
                osc (*p).setWaveform (gallium::OscillatorNode::Waveform::custom);
            }
            compare (heard (play (*p)), h, which + ", played");
            auto again = open (save (*p));
            compare (heard (play (*again)), h, which + ", saved, opened and played");
            compare (heard (play (*open (save (*again)))), h, which + ", saved, opened and played twice");
        }

        // Shapes that went past full scale were saved that way up to 0.1.4,
        // and cut off flat when they were opened. They still have to be.
        juce::StringArray tall, cut;
        for (int i = 0; i < 256; ++i)
        {
            double v = 0.0;
            for (int n = 1; n <= 5; ++n)
                v += std::sin (twoPi * n * i / 256.0);
            tall.add (juce::String (v, 3));
            cut.add (juce::String (juce::jlimit (-1.0, 1.0, v), 3));
        }
        const auto played = [] (const juce::StringArray& points)
        {
            return play (*open (patchWith ("\"waveform\": \"custom\", \"wave\": [" + points.joinIntoString (", ") + "]").replace ("\"version\": 10", "\"version\": 4")));
        };
        expect (played (tall) == played (cut), "a shape from 0.1.4 that goes past full scale isn't cut off flat");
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
            for (int i = 0; i < waveSize; ++i)
                waves[(size_t) i] *= 0.5f; // as while drawing in one
            const auto drawn = Wavetable::make (waves.data(), n, table.get());
            const auto t1b = juce::Time::getMillisecondCounterHiRes();
            float sum = drawn->sample (0.0f, 0.0, 200.0);
            double phase = 0.0;
            constexpr int reads = 10000000;
            for (int i = 0; i < reads; ++i)
            {
                sum += table->sample (5.3f, phase, 200.0);
                phase += 0.0029;
                phase -= std::floor (phase);
            }
            const auto t2 = juce::Time::getMillisecondCounterHiRes();
            std::cerr << n << " waves: " << t1 - t0 << " ms to build, " << t1b - t1 << " with one changed, " << (t2 - t1b) * 1.0e6 / reads << " ns a sample " << (sum > 1e9f ? "!" : "") << "\n";
        }
    }

    everyPitch();
    gliding();
    moving();
    files();
    patches();
    harmonics();
    fromSounds();
    return ok;
}
