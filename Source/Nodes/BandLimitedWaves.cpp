#include "BandLimitedWaves.h"

#include <cmath>
#include <vector>

namespace gallium::bandlimited
{

namespace
{
    constexpr int halfWidth = 8;       // samples either side of an edge
    constexpr int oversample = 256;    // table points per sample
    constexpr double cutoff = 0.45;    // of the sample rate
    constexpr double kaiserBeta = 9.0;
    constexpr int tableSize = 2 * halfWidth * oversample + 2;
    constexpr int maxPeriods = 64;     // edges looked at either side, for very high notes

    struct Tables
    {
        // Both continuous, so they interpolate cleanly: the band-limited
        // step (0 -> 1) and its integral, the band-limited ramp. The
        // residuals subtract the ideal step and ramp from these.
        std::array<float, tableSize> step {}, ramp {};
    };

    double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1.0e-12 * sum)
                break;
        }
        return sum;
    }

    Tables build()
    {
        constexpr int n = 2 * halfWidth * oversample + 1;
        std::vector<double> kernel ((size_t) n);
        const double centre = halfWidth * oversample;
        const double i0Beta = besselI0 (kaiserBeta);

        for (int i = 0; i < n; ++i)
        {
            const double d = (i - centre) / oversample; // samples from the edge
            const double x = 2.0 * cutoff * d;
            const double sinc = std::abs (x) < 1.0e-12 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
            const double r = (i - centre) / centre;
            const double window = besselI0 (kaiserBeta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / i0Beta;
            kernel[(size_t) i] = 2.0 * cutoff * sinc * window;
        }

        // Integrate (trapezoid) to the step, scaled to end at exactly 1;
        // then the step to the ramp.
        std::vector<double> step ((size_t) n), ramp ((size_t) n);
        double acc = 0.0;
        for (int i = 0; i < n; ++i)
        {
            if (i > 0)
                acc += 0.5 * (kernel[(size_t) i] + kernel[(size_t) i - 1]);
            step[(size_t) i] = acc;
        }
        for (auto& s : step)
            s /= acc;

        acc = 0.0;
        for (int i = 0; i < n; ++i)
        {
            if (i > 0)
                acc += 0.5 * (step[(size_t) i] + step[(size_t) i - 1]) / oversample;
            ramp[(size_t) i] = acc;
        }

        Tables t;
        for (int i = 0; i < tableSize; ++i)
        {
            const auto j = (size_t) juce::jmin (i, n - 1);
            t.step[(size_t) i] = (float) step[j];
            t.ramp[(size_t) i] = (float) ramp[j];
        }
        return t;
    }

    // Built when the plugin loads (a few milliseconds), so the audio thread
    // never waits on it and every lookup is a plain read.
    const Tables builtTables = build();
    inline const Tables& tables() noexcept { return builtTables; }

    inline float lookup (const std::array<float, tableSize>& table, double d) noexcept
    {
        const double pos = (d + halfWidth) * oversample;
        const int i = (int) pos;
        const float frac = (float) (pos - i);
        return table[(size_t) i] + frac * (table[(size_t) i + 1] - table[(size_t) i]);
    }

    /** What a jump at d = 0 adds at a sample d samples after it (before it if
        negative), on top of the plain jump: band-limited step minus ideal step. */
    inline float stepResidual (double d) noexcept
    {
        if (d <= -halfWidth || d >= halfWidth)
            return 0.0f;
        return lookup (tables().step, d) - (d >= 0.0 ? 1.0f : 0.0f);
    }

    /** The same for a corner: band-limited ramp minus ideal ramp (slope 1 per sample). */
    inline float rampResidual (double d) noexcept
    {
        if (d <= -halfWidth || d >= halfWidth)
            return 0.0f;
        return lookup (tables().ramp, d) - (float) juce::jmax (0.0, d);
    }

    /** Adds `jump`'s correction for an edge at phase `edge` (0..1), at every
        cycle's copy of it within reach of this sample. `slope`: a corner
        instead -- `jump` is then the change in slope, per cycle. */
    inline float edgeCorrection (double phase01, double increment, double edge, float jump, bool slope) noexcept
    {
        double since = phase01 - edge; // phase since this cycle's edge
        if (since < 0.0)
            since += 1.0;

        const float scale = slope ? jump * (float) increment : jump;
        float sum = 0.0f;

        for (int k = 0; k < maxPeriods; ++k) // edges behind: d >= 0
        {
            const double d = (since + k) / increment;
            if (d >= halfWidth)
                break;
            sum += scale * (slope ? rampResidual (d) : stepResidual (d));
        }
        for (int k = 0; k < maxPeriods; ++k) // edges ahead: d < 0
        {
            const double d = -(k + 1.0 - since) / increment;
            if (d <= -halfWidth)
                break;
            sum += scale * (slope ? rampResidual (d) : stepResidual (d));
        }
        return sum;
    }

    inline double mirror (double phase01) noexcept
    {
        const double m = 1.0 - phase01;
        return m >= 1.0 ? m - 1.0 : m;
    }
}

void prepare()
{
    juce::ignoreUnused (tables()); // already built; kept so callers needn't know
}

float saw (double t, double dt, float amount) noexcept
{
    if (dt < 0.0)
        return -saw (mirror (t), -dt, amount); // running backwards: the same saw, flipped
    const float y = (float) (2.0 * t - 1.0);
    if (amount <= 0.0f || dt < 1.0e-9)
        return y;
    return y + amount * edgeCorrection (t, dt, 0.0, -2.0f, false);
}

float square (double t, double dt, float amount) noexcept
{
    if (dt < 0.0)
        return -square (mirror (t), -dt, amount);
    const float y = t < 0.5 ? 1.0f : -1.0f;
    if (amount <= 0.0f || dt < 1.0e-9)
        return y;
    return y + amount * (edgeCorrection (t, dt, 0.0, 2.0f, false) + edgeCorrection (t, dt, 0.5, -2.0f, false));
}

float triangle (double t, double dt, float amount) noexcept
{
    if (dt < 0.0)
        return triangle (mirror (t), -dt, amount);
    const float y = (float) (4.0 * std::abs (t - 0.5) - 1.0);
    if (amount <= 0.0f || dt < 1.0e-9)
        return y;
    // Slope -4 per cycle until 0.5, then +4: corners of +8 at 0.5, -8 at 0.
    return y + amount * (edgeCorrection (t, dt, 0.5, 8.0f, true) + edgeCorrection (t, dt, 0.0, -8.0f, true));
}

} // namespace gallium::bandlimited
