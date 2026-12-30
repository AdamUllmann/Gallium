#include "WaveHarmonics.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>

namespace gallium
{

using Complex = juce::dsp::Complex<float>;

WaveHarmonics::WaveHarmonics (const float* wave, int size)
{
    std::vector<Complex> in (wave, wave + size), out ((size_t) size);
    juce::dsp::FFT (juce::roundToInt (std::log2 (size))).perform (in.data(), out.data(), false);

    const size_t end = (size_t) size / 2;
    level.assign (end, 0.0f);
    phase.assign (end, 0.0f);
    float loudest = 0.0f;
    for (size_t h = 1; h < end; ++h)
    {
        level[h] = std::abs (out[h]) * 2.0f / (float) size;
        phase[h] = std::remainder (std::arg (out[h]) + juce::MathConstants<float>::halfPi, juce::MathConstants<float>::twoPi);
        loudest = juce::jmax (loudest, level[h]);
    }
    if (loudest > 1.0e-6f)
        loudness = loudest;
    edge = out[end].real() / (float) size / loudness;
    for (size_t h = 1; h < end; ++h)
    {
        level[h] /= loudness;
        if (level[h] < 1.0e-6f) // rounding
            level[h] = phase[h] = 0.0f;
    }
}

void WaveHarmonics::write (float* wave, int size) const
{
    std::vector<Complex> in ((size_t) size), out ((size_t) size);
    const size_t end = juce::jmin (level.size(), (size_t) size / 2);
    for (size_t h = 1; h < end; ++h)
    {
        in[h] = std::polar (level[h] * (float) size * 0.5f, phase[h] - juce::MathConstants<float>::halfPi);
        in[(size_t) size - h] = std::conj (in[h]);
    }
    in[(size_t) size / 2] = edge * (float) size;
    juce::dsp::FFT (juce::roundToInt (std::log2 (size))).perform (in.data(), out.data(), true);

    float peak = 0.0f;
    for (const auto& v : out)
        peak = juce::jmax (peak, std::abs (v.real()));
    const float gain = peak * loudness > 1.0f ? 1.0f / peak : loudness;
    for (int i = 0; i < size; ++i)
        wave[i] = juce::jlimit (-1.0f, 1.0f, out[(size_t) i].real() * gain);
}

void WaveHarmonics::setLevel (int harmonic, float newLevel)
{
    if (harmonic < 1 || harmonic > getHighest())
        return;
    if (level[(size_t) harmonic] < 1.0e-3f)
        phase[(size_t) harmonic] = 0.0f;
    level[(size_t) harmonic] = newLevel;
}

} // namespace gallium
