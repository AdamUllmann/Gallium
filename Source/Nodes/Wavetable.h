#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstring>
#include <memory>
#include <vector>

namespace gallium
{

/**
    A wavetable: up to 256 single waves in a row, that an Oscillator moves
    through with its WT Position.

    Each wave is one cycle of waveSize samples, the size nearly every synth's
    wavetable files have. DC is left out: it would only push the output
    off-centre.

    **Playing one without aliasing.** Like a drawn wave's tables (CustomWave.h),
    each wave is kept several times over, with fewer and fewer harmonics: 1024
    of them, and a third of an octave less each time, down to 1. sample() reads
    the fullest one whose harmonics all fit under the sample rate at the note's
    pitch, and blends into the next over the last 8% before it stops fitting, so
    a gliding note never ticks. That leaves nothing out below 17.5 kHz, even at
    44.1 kHz.
    Every level has at least four samples to each cycle of its
    highest harmonic, read through a 4-point curve (Olli Niemitalo's optimal one
    for that), and what the curve takes off the top is put back when the levels
    are made: what's wrong with it ends up 80 dB down.

    Immutable once built: made on the message thread, swapped into the
    Oscillator, read on the audio thread.
*/
class Wavetable
{
public:
    static constexpr int waveSize = 2048;
    static constexpr int maxWaves = 256;

    /** From `numWaves` waves of waveSize samples, one after another. Scaled so
        that the loudest peaks at 1. nullptr for none. Much quicker given one
        that most of the waves are in already, while one's being drawn. */
    static std::shared_ptr<const Wavetable> make (const float* waves, int numWaves, const Wavetable* likeThis = nullptr);

    int getNumWaves() const noexcept { return numWaves; }

    /** One of its waves, to look at or edit. */
    const float* getWave (int index) const noexcept { return waves.data() + (size_t) index * waveSize; }

    /** Wave `at`, which can be part of the way to the next (3.25), at
        `phase01` through its cycle, with no harmonic past the `allowed`th. */
    float sample (float at, double phase01, double allowed) const noexcept
    {
        Place place;
        find (place, at, allowed);
        return place.play (phase01);
    }

    /** The same for a wave whose speed changes as it goes (see Warps.h), and with it how many
        harmonics it can have. Blending over 8% would be heard, so it's always on its way through
        three levels, an octave in all. */
    float sampleSmoothly (float at, double phase01, double allowed) const noexcept
    {
        Place place;
        const int first = juce::jlimit (0, numWaves - 1, (int) at);
        place.blend = first + 1 < numWaves ? juce::jlimit (0.0f, 1.0f, at - (float) first) : 0.0f;
        constexpr double apart = 1.2599210498948732; // from one level to the next
        const auto read = [&] (int l) { return place.read (waveIn (levels[(size_t) juce::jlimit (0, numLevels - 1, l)], first), phase01); };

        allowed *= apart; // what's half gone by then is above 18 kHz
        const double full = levels[0].limit * apart;
        if (allowed >= full * apart)
            return read (0);
        const int l = allowed >= full ? -1 : levelFor (allowed);
        const double limit = l < 0 ? full : levels[(size_t) l].limit;
        const float into = (float) juce::jlimit (0.0, 1.0, (allowed / limit - 1.0) / (apart - 1.0)), left = 1.0f - into;
        return 0.5f * into * into * read (l) + (0.5f + into * left) * read (l + 1) + 0.5f * left * left * read (l + 2);
    }

    /** Where in the levels a wave is, for a note: worked out once, for as long
        as neither moves. */
    class Place
    {
    public:
        /** The same as sample(). */
        float play (double phase01) const noexcept
        {
            const float v = read (fuller, phase01);
            return share >= 1.0f ? v : v * share + read (sparser, phase01) * (1.0f - share);
        }

    private:
        friend class Wavetable;
        struct From { const float* wave = nullptr; int size = 0; };
        From fuller, sparser;
        float blend = 0.0f, share = 1.0f;

        float read (const From& from, double phase01) const noexcept
        {
            const double pos = phase01 * from.size;
            const int i = juce::jlimit (0, from.size - 1, (int) pos);
            const float z = (float) (pos - i) - 0.5f;

            const float* const a = from.wave + (size_t) i;
            float y[4] { a[0], a[1], a[2], a[3] };
            if (blend > 0.0f)
            {
                const float* const b = a + (size_t) from.size + 3; // the next wave
                for (int k = 0; k < 4; ++k)
                    y[k] += (b[k] - y[k]) * blend;
            }

            const float even1 = y[2] + y[1], odd1 = y[2] - y[1], even2 = y[3] + y[0], odd2 = y[3] - y[0];
            const float c0 = even1 * 0.46567255120778489f + even2 * 0.03432729708429672f;
            const float c1 = odd1 * 0.53743830753560162f + odd2 * 0.15429462557307461f;
            const float c2 = even1 * -0.251942101340217f + even2 * 0.25194744935939062f;
            const float c3 = odd1 * -0.46896069955075126f + odd2 * 0.15578800670302476f;
            const float c4 = even1 * 0.00986988334359864f + even2 * -0.00989340017126506f;
            return (((c4 * z + c3) * z + c2) * z + c1) * z + c0;
        }
    };

    void find (Place& place, float at, double allowed) const noexcept
    {
        const int first = juce::jlimit (0, numWaves - 1, (int) at);
        place.blend = first + 1 < numWaves ? juce::jlimit (0.0f, 1.0f, at - (float) first) : 0.0f;

        const int l = levelFor (allowed);
        place.fuller = waveIn (levels[(size_t) l], first);
        const double room = (allowed / levels[(size_t) l].limit - 1.0) * (1.0 / 0.08);
        place.share = room >= 1.0 || l + 1 >= numLevels ? 1.0f : (float) juce::jmax (0.0, room);
        if (place.share < 1.0f)
            place.sparser = waveIn (levels[(size_t) l + 1], first);
    }

    /** The most harmonics a note can have that moves `increment` cycles per
        sample. Those that fold back above 20 kHz can stay: nobody hears them. */
    static double harmonicsFor (double increment, double sampleRate) noexcept
    {
        constexpr double audible = 20000.0;
        const double highest = sampleRate > 2.0 * audible ? 1.0 - audible / sampleRate : 0.5; // of the sample rate
        return increment > 0.0 ? highest / increment : 1.0e9;
    }

private:
    static constexpr int numLevels = 31;
    struct Level
    {
        double limit = 1.0;      // it has every harmonic up to this
        int size = 0;            // samples in a wave
        std::vector<float> data; // each wave: its last sample, the wave, its first two
    };
    std::array<Level, (size_t) numLevels> levels;
    std::vector<float> waves;
    int numWaves = 0;

    static int levelFor (double allowed) noexcept
    {
        if (allowed >= 1024.0)
            return 0;
        if (allowed < 1.26)
            return numLevels - 1;
        // allowed is m x 2^e, m from 1 to 2. In a double, those are written down:
        juce::uint64 bits;
        std::memcpy (&bits, &allowed, sizeof (bits));
        const int e = (int) (bits >> 52) - 1023;
        constexpr juce::uint64 one = (juce::uint64) 1023 << 52, fraction = ((juce::uint64) 1 << 52) - 1;
        bits = one | (bits & fraction);
        double m;
        std::memcpy (&m, &bits, sizeof (m));
        return 3 * (10 - e) - (m >= 1.5874010519681996 ? 2 : m >= 1.2599210498948732 ? 1 : 0);
    }

    static Place::From waveIn (const Level& level, int wave) noexcept
    {
        return { level.data.data() + (size_t) wave * ((size_t) level.size + 3), level.size };
    }
};

/**
    Where an Oscillator is in its wavetable, sample by sample: which wave, and
    how far to the next.

    WT Blend says how it gets from one to the next. At 1 it goes through
    everything in between; at 0 it stays on a wave until it's nearer the next,
    and goes there at once; anything else is that long a blend, half-way between
    the two. "At once" still takes 2 ms, however slowly the position moves, or
    every step would click.

    A position that jumps itself (a sample-and-hold, the end of a saw LFO) is
    faded over from where it was; one set by hand or by automation glides there.
    Audio thread.
*/
class WavetableScan
{
public:
    void prepare (int maxBlockSize);
    void reset() noexcept { started = false; }

    /** For the next numSamples: `position` and `blend` are 0 to 1, one value
        for all of them if they're steady. */
    void run (const float* position, bool positionSteady, const float* blend, bool blendSteady,
              int numWaves, double sampleRate, int numSamples) noexcept;

    /** The table's sound at sample i of that: Wavetable::sample() where it is. */
    float play (const Wavetable& table, int i, double phase01, double allowed) const noexcept
    {
        const float v = table.sample (at[(size_t) i], phase01, allowed);
        if (! fading)
            return v;
        const float left = leaving[(size_t) i];
        return left > 0.0f ? v + (table.sample (from, phase01, allowed) - v) * left : v;
    }

    /** Either of play() and playFurther(), through sampleSmoothly(). */
    float playSmoothly (const Wavetable& table, int i, double phase01, double allowed, float further) const noexcept
    {
        const bool moved = ! juce::exactlyEqual (further, 0.0f);
        const float top = (float) (table.getNumWaves() - 1);
        const auto placed = [&] (float still, float notHeld) { return moved ? hold (juce::jlimit (0.0f, top, notHeld + further * top), widths[(size_t) i]) : still; };
        const float v = table.sampleSmoothly (placed (at[(size_t) i], moved ? unheld[(size_t) i] : 0.0f), phase01, allowed);
        const float left = fading ? leaving[(size_t) i] : 0.0f;
        return left > 0.0f ? v + (table.sampleSmoothly (placed (from, fromUnheld), phase01, allowed) - v) * left : v;
    }

    /** The same for a copy that's `further` along the table (from -1 to 1, all of it). */
    float playFurther (const Wavetable& table, int i, double phase01, double allowed, float further) const noexcept
    {
        const float top = (float) (table.getNumWaves() - 1), off = further * top, width = widths[(size_t) i];
        const float v = table.sample (hold (juce::jlimit (0.0f, top, unheld[(size_t) i] + off), width), phase01, allowed);
        if (! fading)
            return v;
        const float left = leaving[(size_t) i];
        return left > 0.0f ? v + (table.sample (hold (juce::jlimit (0.0f, top, fromUnheld + off), width), phase01, allowed) - v) * left : v;
    }

    /** Whether it's on the same wave all through the last run(), so a Place found for sample 0 will do for all of it. */
    bool isStill() const noexcept { return still && ! fading; }
    float getFurther (const Wavetable& table, int i, float further) const noexcept
    {
        const float top = (float) (table.getNumWaves() - 1);
        return hold (juce::jlimit (0.0f, top, unheld[(size_t) i] + further * top), widths[(size_t) i]);
    }

    /** Where it was at the end of the last run(): 3.25 is a quarter of the way from the fourth wave to the fifth. */
    float getLast() const noexcept { return last; }

    /** Where `position` is, once it has settled: for the editor. */
    static float settled (float position, float blend, int numWaves) noexcept { return hold (clean (position) * (float) (numWaves - 1), clean (blend)); }

private:
    static constexpr double glideSeconds = 0.010, fadeSeconds = 0.002, stepSeconds = 0.002;

    static float clean (float v) noexcept { return std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 0.0f; }

    static float eased (float x) noexcept { return x * x * (3.0f - 2.0f * x); }

    /** `p` waves along, held on each wave but for the middle `width` of the way
        to the next. The narrower that is, the more it eases out of one wave and
        into the other. */
    static float hold (float p, float width) noexcept
    {
        if (width >= 1.0f)
            return p;
        const float wave = std::floor (p);
        const float x = juce::jlimit (0.0f, 1.0f, (p - wave - 0.5f) / juce::jmax (1.0e-6f, width) + 0.5f);
        return wave + width * x + (1.0f - width) * eased (x);
    }

    /** A value that glides to where it's put. */
    struct Glide
    {
        float now = 0.0f, target = 0.0f, step = 0.0f;
        int left = 0;
        void set (float v) noexcept { now = target = v; left = 0; }
        void aim (float v, int samples) noexcept
        {
            if (juce::exactlyEqual (v, target))
                return;
            target = v;
            left = samples;
            step = (v - now) / (float) samples;
        }
        float next() noexcept
        {
            if (left > 0)
                now = --left == 0 ? target : now + step;
            return now;
        }
    };

    std::vector<float> at, leaving;
    std::vector<float> unheld, widths; // `at` before it's held on each wave, and how: for playFurther()
    float from = 0.0f, fromUnheld = 0.0f; // while fading: where it jumped from
    bool fading = false; // in any of this run
    bool still = false;  // on one wave, all through it
    float fade = 0.0f;   // how much of that is left
    Glide position, blending;
    float last = 0.0f, lastPosition = 0.0f;
    float speed = 0.0f;  // waves per sample, lately
    int sinceJump = 0;
    bool started = false;
};

} // namespace gallium
