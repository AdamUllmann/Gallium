#include "PitchFinder.h"

#include <cmath>

namespace gallium
{

namespace
{
    // See the end of PitchFinder's own comment. In estimates, 5 ms each.
    constexpr int forgetAfter = 6, longestStay = 8, steadyAfter = 6;

    /** Whether one pitch is a slide away from the other, not a leap: under about 2.5 semitones. */
    bool isNearby (double a, double b) noexcept { return a > 0.87 * b && a < 1.15 * b; }
}

void PitchFinder::prepare (double sampleRate)
{
    sampleRate = juce::jmax (8000.0, sampleRate);
    step = juce::jmax (1, (int) (sampleRate / 11000.0));
    lowRate = sampleRate / step;
    hop = juce::jmax (1, juce::roundToInt (0.005 * lowRate));

    const double cutoff = 0.19 * lowRate;
    const double k = std::tan (juce::MathConstants<double>::pi * cutoff / sampleRate);
    const double damping[2] = { 1.8477590650225735, 0.7653668647301796 };
    for (size_t i = 0; i < down.size(); ++i)
    {
        const double norm = 1.0 / (1.0 + damping[i] * k + k * k);
        down[i] = {};
        down[i].b0 = k * k * norm;
        down[i].b1 = 2.0 * down[i].b0;
        down[i].b2 = down[i].b0;
        down[i].a1 = 2.0 * (k * k - 1.0) * norm;
        down[i].a2 = (1.0 - damping[i] * k + k * k) * norm;
    }
    slowAmount = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 20.0 / lowRate);
    reset();
}

void PitchFinder::reset() noexcept
{
    for (auto& s : down)
        s.z1 = s.z2 = 0.0;
    slow = 0.0;
    ring.fill (0.0f);
    write = untilLow = 0;
    untilEstimate = hop;
    hz = clarity = steadyHz = lastHz = 0.0;
    sinceSteady = 1 << 20;
    stays = agreeing = 0;
}

bool PitchFinder::push (float in) noexcept
{
    double x = std::isfinite (in) ? (double) juce::jlimit (-100.0f, 100.0f, in) : 0.0;
    for (auto& s : down)
    {
        const double y = s.b0 * x + s.z1;
        s.z1 = s.b1 * x - s.a1 * y + s.z2;
        s.z2 = s.b2 * x - s.a2 * y;
        x = y;
    }

    if (--untilLow > 0)
        return false;
    untilLow = step;

    slow += slowAmount * (x - slow);
    ring[(size_t) write] = ring[(size_t) (write + ringSize)] = (float) (x - slow);
    write = (write + 1) % ringSize;

    if (--untilEstimate > 0)
        return false;
    untilEstimate = hop;
    estimate();
    return true;
}

double PitchFinder::look (int window, int maxLag, double& best, bool& stayed) noexcept
{
    // `now` points at the newest `window` samples; now[i - lag] is before them.
    const float* now = ring.data() + write + ringSize - window;
    maxLag = juce::jmin (maxLag, ringSize - window - 1, (int) match.size() - 2);
    const int minLag = juce::jmax (2, (int) (lowRate / maxHz));

    float power = 0.0f;
    for (int i = 0; i < window; ++i)
        power += now[i] * now[i];
    best = 0.0;
    stayed = false;
    if (power < 1.0e-9f * (float) window) // under -90 dB
        return 0.0;

    float earlier = power;
    for (int lag = 1; lag <= maxLag + 1; ++lag)
    {
        // The stretch `lag` back: one sample more at the front, one less at the end.
        earlier += now[-lag] * now[-lag] - now[window - lag] * now[window - lag];
        const float* then = now - lag;
        float sum = 0.0f;
        for (int i = 0; i < window; ++i)
            sum += now[i] * then[i];
        match[(size_t) lag] = 2.0f * sum / juce::jmax (1.0e-12f, power + earlier);
    }
    match[0] = 1.0f;

    // The best match, not counting the one with no shift at all.
    int first = 1;
    while (first <= maxLag && match[(size_t) first] > 0.0f)
        ++first;
    const auto isPeak = [this] (int lag)
    {
        const auto m = match[(size_t) lag];
        return m > 0.0f && m >= match[(size_t) (lag - 1)] && m > match[(size_t) (lag + 1)];
    };

    // Where a peak really is, and how high: the top of the wave through the
    // three samples round it. A high note's cycle is only a few of them long.
    struct Top { double lag, height; };
    const auto topOf = [this] (int lag) -> Top
    {
        const double a = match[(size_t) (lag - 1)], b = match[(size_t) lag], c = match[(size_t) (lag + 1)];
        const double w = std::acos (juce::jlimit (-0.2, 0.9999, (a + c) / (2.0 * b))); // no quicker than maxHz: three and a bit samples
        const double offset = juce::jlimit (-0.5, 0.5, std::atan ((c - a) / (2.0 * b * std::sin (w))) / w);
        return { lag + offset, juce::jmin (1.0, b / std::cos (w * offset)) };
    };

    double highest = 0.0;
    for (int lag = juce::jmax (first, minLag); lag <= maxLag; ++lag)
        if (isPeak (lag))
            highest = juce::jmax (highest, topOf (lag).height);
    if (highest <= 0.0)
        return 0.0;

    // The shortest shift that's nearly as good as the best...
    int chosen = juce::jmax (first, minLag);
    while (chosen <= maxLag && ! (isPeak (chosen) && topOf (chosen).height >= 0.95 * highest))
        ++chosen;
    if (chosen > maxLag)
        return 0.0;

    // ...or the one near the last pitch, if that's a leap away and not clearly better.
    if (sinceSteady <= forgetAfter && stays < longestStay)
        if (const double wanted = lowRate / steadyHz; ! isNearby (chosen, wanted))
        {
            int nearby = 0;
            for (int lag = juce::jmax (first, minLag, (int) (0.87 * wanted)); lag <= juce::jmin (maxLag, (int) (1.15 * wanted) + 1); ++lag)
                if (isPeak (lag) && (nearby == 0 || topOf (lag).height > topOf (nearby).height))
                    nearby = lag;
            if (nearby > 0 && topOf (nearby).height >= 0.8 * highest
                && (nearby < chosen || topOf (chosen).height < 0.985 * topOf (nearby).height))
            {
                chosen = nearby;
                stayed = true;
            }
        }

    best = topOf (chosen).height;
    double period = topOf (chosen).lag;
    for (int cycles = 2; ; ++cycles)
    {
        const int expected = juce::roundToInt (period * cycles);
        if (expected + 1 > maxLag)
            break;
        int at = expected;
        for (int l = expected - 1; l <= expected + 1; ++l)
            if (match[(size_t) l] > match[(size_t) at])
                at = l;
        if (! isPeak (at) || topOf (at).height < 0.9 * best)
            break;
        period = topOf (at).lag / cycles;
    }
    return lowRate / period;
}

void PitchFinder::estimate() noexcept
{
    const auto samples = [this] (double seconds) { return juce::roundToInt (seconds * lowRate); };

    bool stayed = false;
    hz = look (samples (0.022), samples (1.0 / minHz), clarity, stayed);
    if (clarity < 0.8)
    {
        // Not clear over the long stretch: it may have only just started.
        hz = look (samples (0.008), samples (0.0065), clarity, stayed);
        if (clarity < 0.95)
            hz = 0.0;
    }

    ++sinceSteady;
    if (hz <= 0.0)
    {
        agreeing = 0;
        return;
    }
    agreeing = isNearby (hz, lastHz) ? agreeing + 1 : 1;
    lastHz = hz;
    stays = stayed ? stays + 1 : 0;
    if (agreeing >= steadyAfter || (sinceSteady <= forgetAfter + 1 && isNearby (hz, steadyHz)))
    {
        steadyHz = hz;
        sinceSteady = 0;
    }
}

} // namespace gallium
