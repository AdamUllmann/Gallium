#include "Unison.h"

namespace gallium
{

namespace
{
    using Row = std::array<float, Unison::maxCopies>;

    // Row n is for n copies, flattest first.

    // Worked out by trying: see "Spacing" in Unison.h. Right on average, so the
    // note is in tune, with the furthest at 1.
    constexpr Row smoothPlaces[Unison::maxCopies + 1] {
        {}, {},
        { -1.000f, 1.000f },
        { -0.950f, -0.050f, 1.000f },
        { -1.000f, -0.101f, 0.201f, 0.900f },
        { -1.000f, -0.275f, -0.058f, 0.523f, 0.810f },
        { -0.944f, -0.504f, -0.187f, 0.189f, 0.446f, 1.000f },
        { -1.000f, -0.608f, -0.365f, -0.029f, 0.408f, 0.699f, 0.896f },
        { -1.000f, -0.661f, -0.406f, -0.050f, 0.114f, 0.417f, 0.601f, 0.983f },
        { -0.950f, -0.706f, -0.394f, -0.273f, 0.003f, 0.198f, 0.479f, 0.643f, 1.000f },
        { -1.000f, -0.760f, -0.495f, -0.331f, -0.196f, 0.078f, 0.411f, 0.566f, 0.773f, 0.953f },
        { -0.940f, -0.826f, -0.640f, -0.319f, -0.190f, -0.052f, 0.198f, 0.286f, 0.636f, 0.847f, 1.000f },
        { -1.000f, -0.769f, -0.593f, -0.497f, -0.378f, -0.142f, 0.057f, 0.314f, 0.514f, 0.661f, 0.842f, 0.989f },
        { -0.990f, -0.883f, -0.687f, -0.425f, -0.298f, -0.194f, 0.015f, 0.182f, 0.339f, 0.453f, 0.635f, 0.853f, 1.000f },
        { -1.000f, -0.786f, -0.695f, -0.545f, -0.411f, -0.252f, -0.048f, 0.081f, 0.307f, 0.383f, 0.558f, 0.655f, 0.779f, 0.974f },
        { -0.991f, -0.920f, -0.665f, -0.568f, -0.403f, -0.227f, -0.124f, -0.010f, 0.177f, 0.266f, 0.401f, 0.552f, 0.636f, 0.876f, 1.000f },
        { -0.995f, -0.890f, -0.746f, -0.608f, -0.431f, -0.347f, -0.252f, -0.089f, 0.034f, 0.183f, 0.378f, 0.513f, 0.578f, 0.792f, 0.880f, 1.000f },
    };

    // Which side each goes, at full Width: see "Left and right" in Unison.h.
    constexpr Row sides[Unison::maxCopies + 1] {
        {}, {},
        { -1.00f, 1.00f },
        { -1.00f, 0.00f, 1.00f },
        { 1.00f, -0.80f, 0.87f, -0.93f },
        { 1.00f, -0.80f, 0.00f, 0.87f, -0.93f },
        { -0.96f, 0.92f, 0.80f, -0.84f, -0.88f, 1.00f },
        { 1.00f, -0.88f, -0.80f, 0.00f, 0.84f, 0.92f, -0.96f },
        { 1.00f, -0.94f, -0.86f, -0.80f, 0.83f, 0.89f, 0.91f, -0.97f },
        { -0.97f, 0.94f, 0.86f, -0.83f, 0.00f, 0.80f, -0.89f, -0.91f, 1.00f },
        { 1.00f, -0.93f, -0.89f, 0.84f, -0.82f, 0.80f, -0.87f, 0.91f, 0.96f, -0.98f },
        { -0.98f, 0.93f, 0.91f, -0.87f, -0.80f, 0.00f, 0.82f, 0.84f, -0.89f, -0.96f, 1.00f },
        { 1.00f, -0.95f, 0.91f, -0.87f, -0.85f, -0.82f, 0.80f, 0.84f, 0.89f, -0.93f, 0.96f, -0.98f },
        { -0.98f, 0.96f, -0.93f, 0.87f, 0.84f, 0.82f, 0.00f, -0.80f, -0.85f, -0.89f, 0.91f, -0.95f, 1.00f },
        { 1.00f, 0.97f, -0.94f, -0.89f, -0.88f, -0.83f, -0.80f, 0.82f, 0.85f, 0.86f, 0.91f, 0.92f, -0.95f, -0.98f },
        { -0.98f, -0.97f, 0.94f, 0.91f, 0.88f, 0.83f, 0.80f, 0.00f, -0.82f, -0.85f, -0.86f, -0.89f, -0.92f, 0.95f, 1.00f },
        { -0.99f, 0.97f, 0.93f, -0.92f, 0.88f, -0.85f, -0.84f, 0.81f, -0.80f, 0.83f, 0.87f, -0.89f, 0.91f, -0.95f, -0.96f, 1.00f },
    };

    struct Places
    {
        std::array<Row, Unison::maxCopies + 1> even {}, close {};
        Places()
        {
            for (int n = 2; n <= Unison::maxCopies; ++n)
                for (int k = 0; k < n; ++k)
                {
                    const float x = smoothPlaces[n][(size_t) k];
                    even[(size_t) n][(size_t) k] = 2.0f * (float) k / (float) (n - 1) - 1.0f;
                    close[(size_t) n][(size_t) k] = x * std::abs (x); // most of them near the middle
                }
        }
    };
    const Places otherPlaces; // at startup, so the audio thread never makes it

    /** How many pairs of copies are nearer the middle than this one: a pair is
        one flat and one sharp, on opposite sides. The middle is 0. */
    int pairOf (int k, int copies) noexcept
    {
        return (copies - 1) / 2 - juce::jmin (k, copies - 1 - k);
    }

    /** What a Stack adds to a copy, in semitones. Dealt out by pairs, so every
        part of it is in tune, and on both sides. */
    int stacked (Unison::Stack stack, int k, int copies) noexcept
    {
        const int pair = copies == 2 ? k : pairOf (k, copies);
        switch (stack)
        {
            case Unison::Stack::octaveUp:       return pair % 2 == 1 ? 12 : 0;
            case Unison::Stack::fifthAndOctave: return pair % 3 == 1 ? 12 : pair % 3 == 2 ? 7 : 0;
            case Unison::Stack::twoOctaves:     return pair % 3 == 1 ? 12 : pair % 3 == 2 ? 24 : 0;
            case Unison::Stack::octaveBelow:    return pair % 2 == 1 ? -12 : 0;
            case Unison::Stack::none:           break;
        }
        return 0;
    }

    float clean (float v, float lowest, float highest) noexcept { return std::isfinite (v) ? juce::jlimit (lowest, highest, v) : lowest; }
}

const float* Unison::places (const Note& note) const noexcept
{
    const auto n = (size_t) juce::jlimit (1, maxCopies, set.copies);
    switch (set.spacing)
    {
        case Spacing::even:   return otherPlaces.even[n].data();
        case Spacing::close:  return otherPlaces.close[n].data();
        case Spacing::random: return n > 1 ? note.place.data() : smoothPlaces[1].data();
        case Spacing::smooth: break;
    }
    return smoothPlaces[n].data();
}

std::array<Unison::Copy, Unison::maxCopies> Unison::copiesOf (int copies, Spacing spacing, Stack stack) noexcept
{
    std::array<Copy, maxCopies> all {};
    const auto n = (size_t) juce::jlimit (1, maxCopies, copies);
    for (size_t k = 0; k < n && n > 1; ++k)
    {
        const float throwOf = 0.618034f * (float) k + 0.21f;
        all[k].place = spacing == Spacing::even  ? otherPlaces.even[n][k]
                     : spacing == Spacing::close ? otherPlaces.close[n][k]
                     : spacing == Spacing::random ? 2.0f * ((float) k + throwOf - std::floor (throwOf)) / (float) n - 1.0f
                                                  : smoothPlaces[n][k];
        all[k].side = sides[n][k];
        all[k].semitones = stacked (stack, (int) k, (int) n);
    }
    return all;
}

void Unison::ratios (const Note& note, float cents, std::array<double, maxCopies>& ratio) const noexcept
{
    const auto* place = places (note);
    for (int k = 0; k < maxCopies; ++k)
        ratio[(size_t) k] = k < set.copies ? std::exp2 (place[k] * (double) cents / 1200.0 + stacked (set.stack, k, set.copies) / 12.0) : 1.0;
}

void Unison::start (Note& note, double startPhase, float apart, int copies) noexcept
{
    copies = juce::jlimit (1, maxCopies, copies);
    apart = clean (apart, 0.0f, 1.0f);

    std::array<double, maxCopies> thrown {};
    double nearest = 1.0e9;
    for (int throws = 0; throws < 8 && nearest > 0.1; ++throws)
    {
        double x = 0.0, y = 0.0;
        for (int k = 0; k < maxCopies; ++k)
        {
            thrown[(size_t) k] = apart * random.nextDouble();
            if (k < copies)
            {
                x += std::cos (juce::MathConstants<double>::twoPi * thrown[(size_t) k]);
                y += std::sin (juce::MathConstants<double>::twoPi * thrown[(size_t) k]);
            }
        }
        // How loud the lowest harmonic starts out, next to how loud it will be on average.
        const double off = std::abs (std::log2 (juce::jmax (0.01, std::sqrt ((x * x + y * y) / copies))));
        if (off < nearest)
        {
            nearest = off;
            note.phase = thrown;
        }
        if (apart <= 0.0f)
            break;
    }
    for (auto& phase : note.phase)
    {
        phase += startPhase;
        phase -= std::floor (phase);
    }

    // One in each of as many equal parts of the way across, so there's never a hole or a heap.
    for (int k = 0; k < maxCopies; ++k)
        note.place[(size_t) k] = k < copies ? 2.0f * ((float) k + random.nextFloat()) / (float) copies - 1.0f : 0.0f;
}

void Unison::takeOver (Note& note, double phase, int copies) noexcept
{
    start (note, 0.0, 1.0f, copies);
    note.phase[(size_t) middleOf (copies)] = phase;
}

void Unison::startFromOne (int copies) noexcept
{
    left.fill (0.0f);
    left[(size_t) middleOf (copies)] = 1.0f;
    right = left;
    fresh = false;
    toGrid = 0;
}

void Unison::look (int i, float slowing) noexcept
{
    const int n = set.copies;
    const float newSpread = clean (set.spread[i], 0.0f, maxSpread), newTables = clean (set.tables[i], 0.0f, 1.0f);
    const float width = clean (set.width[i], 0.0f, 1.0f), blend = clean (set.blend[i], 0.0f, 1.0f);
    if (fresh)
    {
        spread = newSpread;
        tables = newTables;
    }
    spreadStep = (newSpread - spread) / grid;
    tablesStep = (newTables - tables) / grid;

    float power = 0.0f;
    for (int k = 0; k < n; ++k)
        power += pairOf (k, n) == 0 ? 1.0f : blend * blend;
    const float one = 1.0f / std::sqrt (power);

    for (int k = 0; k < maxCopies; ++k)
    {
        const auto c = (size_t) k;
        const float level = k >= n ? 0.0f : pairOf (k, n) == 0 ? one : one * blend, side = k < n ? sides[n][c] * width : 0.0f;
        const auto go = [this, slowing] (float& at, float& step, float to)
        {
            if (fresh || std::abs (to - at) < 1.0e-5f)
                at = to;
            step = (to - at) * slowing / grid;
        };
        go (left[c], leftStep[c], level * std::sqrt (1.0f - side));
        go (right[c], rightStep[c], level * std::sqrt (1.0f + side));
    }
    fresh = false;
}

const Unison::Plan& Unison::plan (const Settings& settings, int numSamples, double sampleRate) noexcept
{
    set = settings;
    set.copies = juce::jlimit (1, maxCopies, set.copies);
    const int n = set.copies;
    const float slowing = 1.0f - (float) std::exp (-grid / (0.004 * sampleRate)); // of the way there, each look

    now.count = 0;
    now.copies = n;
    now.wide = false;

    for (int i = 0; i < numSamples && now.count < (int) now.stretches.size();)
    {
        // The settings are looked at every so many samples, wherever a piece of
        // the block happens to end, and everything moves evenly in between.
        if (toGrid <= 0 || fresh)
        {
            look (i, slowing);
            toGrid = grid;
        }

        auto& s = now.stretches[(size_t) now.count++];
        s.from = i;
        s.to = juce::jmin (numSamples, i + toGrid);
        const auto length = (float) (s.to - i);
        s.left = left;
        s.right = right;
        s.leftStep = leftStep;
        s.rightStep = rightStep;
        s.spread = spread;
        s.tables = tables;
        s.spreadAfter = spread += spreadStep * length;
        s.tablesAfter = tables += tablesStep * length;

        for (size_t k = 0; k < (size_t) maxCopies; ++k)
        {
            if (left[k] > 0.0f || right[k] > 0.0f || leftStep[k] > 0.0f || rightStep[k] > 0.0f)
                now.copies = juce::jmax (now.copies, (int) k + 1);
            now.wide = now.wide || ! juce::exactlyEqual (left[k], right[k]) || ! juce::exactlyEqual (leftStep[k], rightStep[k]);
            left[k] += leftStep[k] * length;
            right[k] += rightStep[k] * length;
        }
        toGrid -= s.to - i;
        i = s.to;
    }

    over = n == 1 && now.copies == 1 && juce::exactlyEqual (left[0], 1.0f) && juce::exactlyEqual (right[0], 1.0f);
    return now;
}

} // namespace gallium
