#pragma once

#include <vector>

namespace gallium
{

/**
    A single wave as its harmonics, and back: what the waveform editor's
    Harmonics view changes.

        wave(t) = sum over h of level[h] * loudness * sin (2 pi h t + phase[h])

    Going there and back changes nothing, and what's changed is just what was
    asked for. The wave never goes past full scale, however much is turned up:
    all of it is turned down as far as that takes, and back up again once
    there's room. (Up to 0.1.4 it did go past, and was cut off flat when the
    patch was read back.)
*/
class WaveHarmonics
{
public:
    std::vector<float> level; // by harmonic, from [1]: 1 is the loudest there was
    std::vector<float> phase; // -pi to pi

    WaveHarmonics() = default;
    /** Those of a wave of `size` samples (a power of two), up to the last that fits. */
    WaveHarmonics (const float* wave, int size);

    /** The wave they make. */
    void write (float* wave, int size) const;

    /** One that was silent begins with the wave, as a plain sine: what phase it had was only noise. */
    void setLevel (int harmonic, float newLevel);

    int getHighest() const noexcept { return (int) level.size() - 1; }

private:
    float loudness = 1.0f;
    float edge = 0.0f; // at half as many cycles as there are samples there's a level but no phase: kept as it was
};

} // namespace gallium
