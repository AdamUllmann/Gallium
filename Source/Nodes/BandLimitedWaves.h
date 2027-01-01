#pragma once

#include <juce_core/juce_core.h>

#include <array>

namespace gallium::bandlimited
{

/**
    Band-limited saw, square and triangle, for OscillatorNode's built-in
    waveforms.

    The plain shapes jump (saw, square) or turn a sharp corner (triangle)
    once or twice a cycle. Those edges hold harmonics far above what the
    sample rate can carry, and they fold back down as aliasing: inharmonic
    tones that get louder and harsher the higher the note. Here each edge
    is corrected by a BLEP -- the difference between a perfect step and a
    band-limited one (a Kaiser-windowed sinc, cut off at 0.45 of the
    sample rate, 8 samples either side) -- added to the samples around it.
    A corner gets the same treatment one step up (a BLAMP).

    The wave is exactly the plain shape everywhere except the 8 samples
    either side of an edge. Each corrected edge overshoots by about 8%, the
    ripple every band-limited edge has (the Gibbs effect).

    Only audio needs this, and only audio gets it (`amount`): below 20 Hz
    the waves are left exactly plain, because there aliasing doesn't matter
    but exact edges do -- an LFO or a clock square multiplied with another
    to make a rhythm (the Circuit Drums demo does this) must switch in one
    sample, or two edges that meet make a brief glitch that can fire a
    Gate. From 20 to 40 Hz the correction fades in; above 40 Hz it's full.
    A plain wave's aliasing at 40 Hz is already around -60 dB.

    Measured against the plain shapes, the loudest alias below 15 kHz
    drops from -28 to -64 dB at 1 kHz, and from -17 to -79 dB at 4 kHz,
    with nothing lost up to 12 kHz (see the commit that added this).

    Stateless: each sample needs only the phase (0..1) and how far the
    phase moves per sample, so modulated pitch and Poly voices need
    nothing extra.
*/

/** The correction tables are built when the plugin loads; this does nothing
    more than make sure of it. */
void prepare();

/** How much band-limiting a wave at `frequencyHz` gets: 0 below 20 Hz, 1 above 40 Hz. */
inline float amountFor (double frequencyHz) noexcept
{
    return (float) juce::jlimit (0.0, 1.0, (std::abs (frequencyHz) - 20.0) / 20.0);
}

// `increment`: phase moved per sample (negative runs backwards).
// `amount`: 0 for the plain wave, 1 for fully band-limited (see amountFor()).
float saw (double phase01, double increment, float amount) noexcept;      // -1..1, rising, jumps down at phase 0
float square (double phase01, double increment, float amount) noexcept;   // +1 for the first half, -1 for the second
float triangle (double phase01, double increment, float amount) noexcept; // +1 at phase 0, -1 at phase 0.5

/** What a jump at d = 0 adds at a sample d samples after it (before it if
    negative), on top of the plain jump: band-limited step minus ideal step.
    Nothing from 8 samples away. */
float stepResidual (double d) noexcept;

/** stepResidual() for a corner: band-limited ramp minus ideal ramp (slope 1 per sample). */
float rampResidual (double d) noexcept;

} // namespace gallium::bandlimited
