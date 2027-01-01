#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <memory>
#include <vector>

namespace gallium
{

/**
    A custom single-cycle waveform for the Oscillator, and the tables it
    plays from.

    **The shape** is numPoints values from -1 to 1, evenly spaced over one
    cycle -- what the editor's Draw view edits, and what a patch saves.
    The editor's Harmonics view edits the same shape as its harmonics
    (toHarmonics() / fromHarmonics()): harmonic h's level and phase, as in
        shape(t) = sum over h of level[h] * sin (2 pi h t + phase[h]).
    A shape's DC offset (its average) is left out: it would only push the
    output off-centre.

    **Playing it** without aliasing (high notes folding harmonics above
    the Nyquist frequency back down as harsh, inharmonic tones): Tables
    holds the shape several times over, each with only the harmonics up
    to some limit (128, 96, 64 ... 1), and sample() reads the fullest one
    whose harmonics all stay below Nyquist at the note's frequency. Every
    table is scaled by the same amount, so the full-band one peaks at 1.
    Tables are immutable once built -- built on the message thread,
    swapped into the Oscillator, read on the audio thread.
*/
class CustomWave
{
public:
    static constexpr int numPoints = 256;
    static constexpr int numHarmonics = numPoints / 2; // the most a numPoints-long shape holds
    using Shape = std::array<float, (size_t) numPoints>;

    struct Harmonics
    {
        std::array<float, (size_t) numHarmonics + 1> level {}; // [0] unused (DC)
        std::array<float, (size_t) numHarmonics + 1> phase {}; // radians
    };

    static Harmonics toHarmonics (const Shape& shape);
    static Shape fromHarmonics (const Harmonics& harmonics);

    /** The shape of a built-in waveform (0 sine, 1 saw, 2 square, 3 triangle). */
    static Shape basicShape (int waveform);

    /** Scaled so its largest value is +-1 (unchanged if it's silent). */
    static Shape normalised (Shape shape);

    struct Tables
    {
        static constexpr int size = 2048;
        std::vector<int> maxHarmonic;            // per table, fullest first
        std::vector<std::vector<float>> data;    // size + 1 samples each (the last repeats the first)

        /** The waveform at `phase01`, for a note moving `increment` cycles per sample. */
        float sample (double phase01, double increment) const noexcept
        {
            const double allowed = increment > 0.0 ? 0.5 / increment : 1.0e9; // harmonics below Nyquist
            size_t t = 0;
            while (t + 1 < maxHarmonic.size() && (double) maxHarmonic[t] > allowed)
                ++t;
            return read (t, phase01);
        }

        /** The same for a wave whose speed changes as it goes (see Warps.h). Going from one table to
            the next all at once would be heard, so it's always on its way through three of them. */
        float sampleSmoothly (double phase01, double increment) const noexcept
        {
            const double allowed = increment > 0.0 ? 0.9 / increment : 1.0e9;
            const int last = (int) maxHarmonic.size() - 1;
            int t = 0;
            while (t < last && (double) maxHarmonic[(size_t) t] > allowed)
                ++t;
            const double limit = maxHarmonic[(size_t) t], above = t > 0 ? (double) maxHarmonic[(size_t) t - 1] : limit * 1.5;
            const float into = (float) juce::jlimit (0.0, 1.0, (allowed - limit) / (above - limit)), left = 1.0f - into;
            return 0.5f * into * into * read ((size_t) t, phase01) + (0.5f + into * left) * read ((size_t) juce::jmin (last, t + 1), phase01)
                       + 0.5f * left * left * read ((size_t) juce::jmin (last, t + 2), phase01);
        }

    private:
        float read (size_t t, double phase01) const noexcept
        {
            const auto& table = data[t];
            const double pos = phase01 * size;
            const int i = juce::jlimit (0, size - 1, (int) pos);
            const float frac = (float) (pos - i);
            return table[(size_t) i] + (table[(size_t) i + 1] - table[(size_t) i]) * frac;
        }
    };

    /** The tables for `shape`. Message thread; recent shapes are cached, so
        many copies of one Oscillator (per-note voices) share one set. */
    static std::shared_ptr<const Tables> buildTables (const Shape& shape);
};

} // namespace gallium
