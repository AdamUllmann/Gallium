#include "PitchFinder.h"

#include <cmath>

namespace gallium
{

namespace
{
    // See the end of PitchFinder's own comment. In estimates, 5 ms each.
    constexpr int forgetAfter = 6, longestStay = 8, steadyAfter = 6;

    // Several cycles measure a pitch more exactly than one, but further back:
    // as many as fit in this, in seconds, are plenty.
    constexpr double farthestBack = 0.0145;

    // The highest pitch to look for at the low rate.
    constexpr double highestLow = 3200.0;

    // An S can seem to have a pitch for a moment, and a leap up there and back
    // would be heard. So a pitch above highestLow has to be the last one gone
    // on up, or stay for this many estimates.
    constexpr int longEnoughHigh = 8;

    /** Whether one pitch is a slide away from the other, not a leap: under about 2.5 semitones. */
    bool isNearby (double a, double b) noexcept { return a > 0.87 * b && a < 1.15 * b; }
}

void PitchFinder::prepare (double sampleRate)
{
    sampleRate = juce::jmax (8000.0, sampleRate);
    step = juce::jmax (1, (int) (sampleRate / 11000.0));
    lowRate = sampleRate / step;
    hop = juce::jmax (1, juce::roundToInt (interval * lowRate));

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
    downDelay = (damping[0] + damping[1]) / (2.0 * juce::MathConstants<double>::pi * cutoff);
    allAmount = 1.0 - std::exp (-1.0 / (0.008 * sampleRate));
    lowAmount = 1.0 - std::exp (-1.0 / (0.008 * lowRate));
    highStep = juce::jmax (1, (int) (sampleRate / 44100.0));
    highRate = sampleRate / highStep;
    reset();
}

void PitchFinder::reset() noexcept
{
    for (auto& s : down)
        s.z1 = s.z2 = 0.0;
    slow = 0.0;
    low = high = {};
    untilLow = untilHigh = 0;
    untilEstimate = hop;
    hz = clarity = age = steadyHz = lastHz = lastHighHz = 0.0;
    allPower = lowPower = 0.0;
    sinceSteady = 1 << 20;
    stays = agreeing = highAgreeing = 0;
}

bool PitchFinder::push (float in) noexcept
{
    double x = std::isfinite (in) ? (double) juce::jlimit (-100.0f, 100.0f, in) : 0.0;
    allPower += allAmount * (x * x - allPower);
    if (--untilHigh <= 0)
    {
        untilHigh = highStep;
        high.push ((float) x);
    }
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

    lowPower += lowAmount * (x * x - lowPower);
    slow += slowAmount * (x - slow);
    low.push ((float) (x - slow));

    if (--untilEstimate > 0)
        return false;
    untilEstimate = hop;
    estimate();
    return true;
}

PitchFinder::Look PitchFinder::look (const Ring& sound, double rate, double highest, double windowSeconds, double lagSeconds) noexcept
{
    // `now` points at the newest `window` samples; now[i - lag] is before them.
    const int window = juce::jmin (juce::roundToInt (windowSeconds * rate), Ring::size * 3 / 4);
    const int maxLag = juce::jmin (juce::roundToInt (lagSeconds * rate), Ring::size - window - 1, (int) match.size() - 2);
    const int minLag = juce::jmax (2, (int) (rate / highest));
    const float* now = sound.samples.data() + sound.write + Ring::size - window;

    float power = 0.0f;
    for (int i = 0; i < window; ++i)
        power += now[i] * now[i];
    if (power < 1.0e-9f * (float) window) // under -90 dB
        return {};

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
    Look result;
    result.nextToEach = match[1];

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
    // three samples round it. A high note's cycle is only a few of them long,
    // but never less than one of the highest pitch looked for, and a bit.
    struct Top { double lag, height; };
    const double quickest = std::cos (juce::jmin (0.95, 2.12 * highest / rate) * juce::MathConstants<double>::pi);
    const auto topOf = [this, quickest] (int lag) -> Top
    {
        const double a = match[(size_t) (lag - 1)], b = match[(size_t) lag], c = match[(size_t) (lag + 1)];
        const double w = std::acos (juce::jlimit (quickest, 0.9999, (a + c) / (2.0 * b)));
        const double offset = juce::jlimit (-0.5, 0.5, std::atan ((c - a) / (2.0 * b * std::sin (w))) / w);
        return { lag + offset, juce::jmin (1.0, b / std::cos (w * offset)) };
    };

    double best = 0.0;
    for (int lag = juce::jmax (first, minLag); lag <= maxLag; ++lag)
        if (isPeak (lag))
            best = juce::jmax (best, topOf (lag).height);
    if (best <= 0.0)
        return result;

    // The shortest shift that's nearly as good as the best...
    int chosen = juce::jmax (first, minLag);
    while (chosen <= maxLag && ! (isPeak (chosen) && topOf (chosen).height >= 0.95 * best))
        ++chosen;
    if (chosen > maxLag)
        return result;

    // ...or the one near the last pitch, if that's a leap away and not clearly better.
    if (sinceSteady <= forgetAfter && stays < longestStay)
        if (const double wanted = rate / steadyHz; ! isNearby (chosen, wanted))
        {
            int nearby = 0;
            for (int lag = juce::jmax (first, minLag, (int) (0.87 * wanted)); lag <= juce::jmin (maxLag, (int) (1.15 * wanted) + 1); ++lag)
                if (isPeak (lag) && (nearby == 0 || topOf (lag).height > topOf (nearby).height))
                    nearby = lag;
            if (nearby > 0 && topOf (nearby).height >= 0.8 * best
                && (nearby < chosen || topOf (chosen).height < 0.985 * topOf (nearby).height))
            {
                chosen = nearby;
                result.stayed = true;
            }
        }

    result.clarity = topOf (chosen).height;
    double period = topOf (chosen).lag, back = period;
    const int farthest = juce::jmin (maxLag, (int) (farthestBack * rate));
    for (int cycles = 2; ; ++cycles)
    {
        const int expected = juce::roundToInt (period * cycles);
        if (expected + 1 > farthest)
            break;
        int at = expected;
        for (int l = expected - 1; l <= expected + 1; ++l)
            if (match[(size_t) l] > match[(size_t) at])
                at = l;
        if (! isPeak (at) || topOf (at).height < 0.9 * result.clarity)
            break;
        back = topOf (at).lag;
        period = back / cycles;
    }
    // Each sample of the window was held against the one `back` before it: the
    // pitch is the one the sound had in the middle of all that.
    result.age = 0.5 * (window + back) / rate;
    result.hz = rate / period;
    return result;
}

void PitchFinder::estimate() noexcept
{
    auto found = look (low, lowRate, highestLow, 0.022, 1.0 / minHz);
    if (found.clarity < 0.8)
    {
        // Not clear over the long stretch: it may have only just started.
        found = look (low, lowRate, highestLow, 0.008, 0.0065);
        if (found.clarity < 0.95)
            found.hz = 0.0;
    }
    found.age += downDelay;

    // A sound above highestLow. At the low rate a cycle of it is too short to
    // count, and it can match itself after several, or be folded back to any
    // pitch at all. So if most of what's there is that quick, or next to none of
    // the sound is there, and the sound as it came has a pitch up here, that's it.
    bool highFound = false;
    const bool faint = lowPower < 0.0005 * allPower;
    if (faint || found.nextToEach < std::cos (2.12 * juce::MathConstants<double>::pi * highestLow / lowRate))
    {
        const auto above = look (high, highRate, maxHz, 0.008, 0.001);
        highFound = above.clarity >= 0.95 && above.hz > 0.8 * highestLow;
        if (highFound)
        {
            highAgreeing = isNearby (above.hz, lastHighHz) ? highAgreeing + 1 : 1;
            lastHighHz = above.hz;
            found = above;
            if (highAgreeing < longEnoughHigh && ! (sinceSteady <= forgetAfter && isNearby (above.hz, steadyHz)))
                found.hz = 0.0;
        }
        else if (faint)
        {
            found.hz = 0.0;
        }
    }
    if (! highFound)
        highAgreeing = 0;
    hz = found.hz;
    clarity = found.clarity;
    age = found.age;

    ++sinceSteady;
    if (hz <= 0.0)
    {
        agreeing = 0;
        return;
    }
    agreeing = isNearby (hz, lastHz) ? agreeing + 1 : 1;
    lastHz = hz;
    stays = found.stayed ? stays + 1 : 0;
    if (agreeing >= steadyAfter || (sinceSteady <= forgetAfter + 1 && isNearby (hz, steadyHz)))
    {
        steadyHz = hz;
        sinceSteady = 0;
    }
}

} // namespace gallium
