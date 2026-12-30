#include "WavetableMaker.h"
#include "WavetableLibrary.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace gallium::wavetables
{

namespace
{
    using Complex = juce::dsp::Complex<float>;
    constexpr int waveSize = Wavetable::waveSize;

    /** How long a cycle is somewhere in a sound, in samples, and how sure that is (0 to 1). */
    struct Pitch { double period = 0.0, sureness = 0.0; };

    /** From how well a stretch of sound fits itself moved along (McLeod's
        method): a cycle is the shortest move that fits nearly as well as any. */
    class PitchFinder
    {
    public:
        PitchFinder (double sampleRate)
            : shortest (juce::jmax (8, (int) (sampleRate / 1500.0))), longest ((int) (sampleRate / 28.0)), window (2 * longest),
              order ((int) std::ceil (std::log2 (3 * longest + 1))), fft (order), work ((size_t) 1 << order), spectrum ((size_t) 1 << order) {}

        int getWindow() const noexcept { return window; }

        Pitch at (const float* x)
        {
            std::fill (work.begin(), work.end(), Complex());
            for (int i = 0; i < window; ++i)
                work[(size_t) i] = x[i];
            fft.perform (work.data(), spectrum.data(), false);
            for (auto& v : spectrum)
                v = std::norm (v);
            fft.perform (spectrum.data(), work.data(), true); // how it fits itself, moved by each amount

            double energy = 0.0;
            for (int i = 0; i < window; ++i)
                energy += 2.0 * x[i] * x[i];
            fit.assign ((size_t) longest + 2, 0.0f);
            for (int move = 0; move <= longest + 1; ++move)
            {
                fit[(size_t) move] = energy > 1.0e-9 ? (float) (2.0 * work[(size_t) move].real() / energy) : 0.0f;
                energy -= x[move] * x[move] + x[window - 1 - move] * x[window - 1 - move];
            }

            int move = 1;
            while (move <= longest && fit[(size_t) move] > 0.0f)
                ++move; // past how it fits when it's hardly moved
            float best = 0.0f;
            std::vector<int> peaks;
            for (move = juce::jmax (move, shortest); move <= longest; ++move)
                if (fit[(size_t) move] > fit[(size_t) move - 1] && fit[(size_t) move] >= fit[(size_t) move + 1] && fit[(size_t) move] > 0.0f)
                {
                    peaks.push_back (move);
                    best = juce::jmax (best, fit[(size_t) move]);
                }
            for (const int p : peaks)
                if (fit[(size_t) p] > 0.88f * best)
                {
                    // Its top is between samples.
                    const double a = fit[(size_t) p - 1], b = fit[(size_t) p], c = fit[(size_t) p + 1], bend = a - 2.0 * b + c;
                    return { p + (bend < 0.0 ? 0.5 * (a - c) / bend : 0.0), b };
                }
            return {};
        }

    private:
        int shortest, longest, window, order;
        juce::dsp::FFT fft;
        std::vector<Complex> work, spectrum;
        std::vector<float> fit;
    };

    /** Turns `wave` round until it fits `before` best. */
    void lineUp (float* wave, const float* before, const juce::dsp::FFT& fft)
    {
        std::vector<Complex> a ((size_t) waveSize), b ((size_t) waveSize), out ((size_t) waveSize);
        for (int i = 0; i < waveSize; ++i)
        {
            a[(size_t) i] = before[i];
            b[(size_t) i] = wave[i];
        }
        fft.perform (a.data(), out.data(), false);
        fft.perform (b.data(), a.data(), false);
        for (size_t i = 0; i < out.size(); ++i)
            b[i] = std::conj (out[i]) * a[i];
        fft.perform (b.data(), out.data(), true);
        const auto best = std::max_element (out.begin(), out.end(), [] (const Complex& x, const Complex& y) { return x.real() < y.real(); });
        std::rotate (wave, wave + (best - out.begin()), wave + waveSize);
    }

    /** Turns `wave` round until its fundamental starts from 0, going up. */
    void startAtZero (float* wave)
    {
        std::complex<double> sum;
        for (int i = 0; i < waveSize; ++i)
            sum += (double) wave[i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * i / waveSize);
        const double turn = (-juce::MathConstants<double>::halfPi - std::arg (sum)) / juce::MathConstants<double>::twoPi;
        const int by = juce::roundToInt ((turn - std::floor (turn)) * waveSize) % waveSize;
        std::rotate (wave, wave + (waveSize - by) % waveSize, wave + waveSize);
    }
}

std::vector<float> makeFromSound (const sounds::Audio& sound, int count)
{
    count = juce::jlimit (1, Wavetable::maxWaves, count);
    std::vector<float> x ((size_t) sound.numFrames);
    const int channels = juce::jmin (2, sound.numChannels);
    for (int ch = 0; ch < channels; ++ch)
        juce::FloatVectorOperations::addWithMultiply (x.data(), sound.buffer.getReadPointer (ch), 1.0f / (float) channels, sound.numFrames);

    // From where it starts to where it's over.
    const auto range = juce::FloatVectorOperations::findMinAndMax (x.data(), (int) x.size());
    const float loudest = juce::jmax (-range.getStart(), range.getEnd()), quiet = loudest * 0.003f;
    if (! (loudest > 1.0e-5f) || ! std::isfinite (loudest))
        return {};
    const auto isLoud = [quiet] (float v) { return std::abs (v) > quiet; };
    x.erase (std::find_if (x.rbegin(), x.rend(), isLoud).base(), x.end());
    x.erase (x.begin(), std::find_if (x.begin(), x.end(), isLoud));

    PitchFinder finder (juce::jlimit (8000.0, 400000.0, sound.sampleRate));
    const int window = finder.getWindow();
    x.resize (juce::jmax (x.size(), (size_t) window + 2 * waveSize), 0.0f);
    const auto placeOf = [&] (int i, int needed) { return (size_t) ((double) i / juce::jmax (1, count - 1) * (double) (x.size() - (size_t) needed)); };

    // Its pitch all along, which the odd wrong guess mustn't upset: one that's
    // an octave out is put right, and one that's anything else is left out.
    std::vector<Pitch> pitches;
    std::vector<double> sure;
    for (int i = 0; i < count; ++i)
    {
        pitches.push_back (finder.at (x.data() + placeOf (i, window)));
        if (pitches.back().sureness > 0.8)
            sure.push_back (pitches.back().period);
    }
    const bool hasPitch = (int) sure.size() * 4 >= count;
    std::vector<double> periods ((size_t) count, (double) waveSize);
    if (hasPitch)
    {
        std::nth_element (sure.begin(), sure.begin() + (std::ptrdiff_t) sure.size() / 2, sure.end());
        const double usual = sure[sure.size() / 2];
        double last = usual;
        for (int i = 0; i < count; ++i)
        {
            auto p = pitches[(size_t) i];
            for (const double octave : { 0.5, 2.0 })
                if (std::abs (std::log2 (p.period * octave / last)) < 0.2)
                    p.period *= octave;
            if (p.sureness > 0.7 && std::abs (std::log2 (p.period / last)) < 0.6)
                last = p.period;
            periods[(size_t) i] = last;
        }
    }

    const juce::dsp::FFT fft (11);
    std::vector<float> waves ((size_t) count * waveSize), cycle;
    for (int i = 0; i < count; ++i)
    {
        // Two cycles that fade into each other make one that joins up with itself.
        const int length = juce::jmax (8, juce::roundToInt (periods[(size_t) i]));
        const float* const from = x.data() + placeOf (i, juce::jmax (window, 2 * length));
        cycle.resize ((size_t) length);
        for (int k = 0; k < length; ++k)
        {
            const float t = (float) k / (float) length;
            cycle[(size_t) k] = from[length + k] * (1.0f - t) + from[k] * t;
        }
        float* const wave = waves.data() + (size_t) i * waveSize;
        stretchCycle (cycle.data(), length, wave);
        if (hasPitch && i == 0)
            startAtZero (wave);
        else if (hasPitch)
            lineUp (wave, wave - waveSize, fft);
    }

    // About as loud as each other, but for those with next to nothing in them.
    std::vector<float> peaks;
    for (int i = 0; i < count; ++i)
    {
        const auto r = juce::FloatVectorOperations::findMinAndMax (waves.data() + (size_t) i * waveSize, waveSize);
        peaks.push_back (juce::jmax (-r.getStart(), r.getEnd()));
    }
    const float most = *std::max_element (peaks.begin(), peaks.end());
    for (int i = 0; i < count; ++i)
        juce::FloatVectorOperations::multiply (waves.data() + (size_t) i * waveSize, 1.0f / juce::jmax (peaks[(size_t) i], most * 0.03f, 1.0e-6f), waveSize);
    return waves;
}

} // namespace gallium::wavetables
