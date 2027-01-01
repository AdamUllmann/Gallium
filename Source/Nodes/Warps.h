#pragma once

#include <juce_core/juce_core.h>

#include "../Graph/BlockContext.h"
#include "QuickMath.h"

#include <array>
#include <cmath>

namespace gallium
{

/**
    Warps: ways of reading an Oscillator's wave that bend it out of shape while
    it plays. Up to four, one after another: the first warps the wave, the next
    warps what came of that, and so on.

    Each one is only a different way through the wave's cycle, from 0 to 1:

      - **bend** pulls the wave in towards the middle of the cycle, above 0.5, or
        pushes it out to its ends, below. At 0.5 it does neither.
      - **sync** goes through the wave up to 16 times a cycle, and starts it
        again with every cycle, wherever it had got to.
      - **mirror** goes through the wave and back again. The way back takes up
        more of the cycle the more there is of it, up to half.
      - **squeeze** fits the wave into less of the cycle. The rest is silent.
      - **steps** stops at a few places in the wave instead of going through it.

    **Without aliasing.** Most of these make the wave jump or turn a corner,
    which has harmonics without end. So it's played at twice the sample rate,
    and every jump and corner is corrected as those of a plain saw and triangle
    are (bandlimited::stepResidual(), rampResidual()). forEachJump() says exactly
    when each was, by going back through the warps from where it is in the wave.

    What they do is part of how patches sound, so none of it can change once
    released. Another way of bending a wave needs a name of its own.
*/
class Warps
{
public:
    static constexpr int most = 4;

    enum class Mode : int { none = 0, bend, sync, mirror, squeeze, steps };
    static constexpr int numModes = 6;

    /** The amount at which it does nothing. */
    static float neutral (Mode m) noexcept { return m == Mode::bend ? 0.5f : 0.0f; }

    /** What an amount, from 0 to 1, comes to. */
    struct Stage
    {
        Mode mode = Mode::none;
        double k = 1.0;

        static Stage make (Mode mode, float amount) noexcept
        {
            const double a = juce::jlimit (0.0f, 1.0f, amount);
            switch (mode)
            {
                case Mode::bend:    return { mode, std::pow (10.0, 1.0 - 2.0 * a) }; // how much faster its ends go
                case Mode::sync:    return { mode, std::pow (16.0, a) };              // times through it
                case Mode::mirror:  return { mode, 1.0 - 0.5 * a };                   // where it turns back
                case Mode::squeeze: return { mode, 1.0 - 0.9 * a };                   // where it ends
                case Mode::steps:   return { mode, 4.0 * std::pow (256.0, 1.0 - a) }; // how many
                case Mode::none:    break;
            }
            return {};
        }
    };
    using Chain = std::array<Stage, (size_t) most>; // the first is the first to warp the wave

    /** Somewhere in the cycle, and how far it moves from one sample to the next. */
    struct Place { double at = 0.0, speed = 0.0; bool silent = false; };

    /** Where in the wave that is, through the first `count` of `chain`. */
    static Place through (const Chain& chain, int count, Place p) noexcept
    {
        for (int i = count; --i >= 0 && ! p.silent;)
            p = forward (chain[(size_t) i], p).to;
        return p;
    }

    /** The same, and whether forEachJump() may have something to say: it mostly hasn't, and takes longer to ask. */
    static Place through (const Chain& chain, int count, Place p, bool edge, bool middle, bool& jumps) noexcept
    {
        jumps = false;
        double room = 1.01;
        for (int i = count; --i >= 0;)
        {
            const auto& s = chain[(size_t) i];
            const auto r = forward (s, p);
            if (s.mode == Mode::bend)
                room = evenBent;
            else if (r.on)
                jumps = jumps || justPast (p, lastEdge (s, r, p.speed > 0.0), room);
            p = r.to;
            if (p.silent)
                return p;
        }
        jumps = jumps || (edge && justPast (p, lastEdge (p, middle), room));
        return p;
    }

    /** Calls jump (since, before, after) for each place the wave may have jumped or turned a corner
        at on the way to `p` in the last sample: how long ago that was, from 0 to 1, and where it was
        in the cycle just before and just after, `beside` from it. The latest first. `edge` and `middle`: whether the
        wave itself does, at its ends and half-way. */
    static constexpr double beside = 1.0e-5;
    template <typename Jump>
    static void forEachJump (const Chain& chain, int count, Place p, bool edge, bool middle, Jump&& jump) noexcept
    {
        if (std::abs (p.speed) < 1.0e-12)
            return;
        double since = 0.0;
        for (int found = 0; found < 6; ++found) // more of them than that in a sample is above anything to be heard
        {
            const double back = lastBreak (chain, count, p, edge, middle);
            if (since + back >= 1.0)
                return;
            since += back;
            const double direction = p.speed > 0.0 ? beside : -beside, there = p.at - back * p.speed;
            jump (since, wrapped (there - direction), wrapped (there + direction));
            p.at = wrapped (there - direction);
        }
    }

    static double wrapped (double phase) noexcept { return phase - std::floor (phase); }

private:
    struct Step
    {
        Place to;
        double cell = 0.0;     // which time through, or step
        bool turned = false;   // on a mirror's way back
        double mix = 0.0;      // of steps: how far they've blurred into no steps
        bool on = true;        // false: at this speed it's too little to hear, and does nothing
    };

    // tan (pi y) = k tan (pi x): `k` times as fast at the ends of the cycle, and as much slower
    // in the middle. Smooth all the way round, so what it's done to has no harmonics without end.
    static double bent (double x, double k, double& slope) noexcept
    {
        const double m = x < 0.5 ? x : 1.0 - x, s = quick::halfSine (m), c = quick::halfSine (0.5 - m);
        slope = k / (c * c + k * k * s * s);
        return quick::angle (k * s, x < 0.5 ? c : -c);
    }

    static Step forward (const Stage& s, const Place& p) noexcept
    {
        Step r;
        const double speed = std::abs (p.speed);
        switch (s.mode)
        {
            case Mode::bend:
            {
                double slope;
                r.to.at = bent (p.at, s.k, slope);
                r.to.speed = p.speed * slope;
                return r;
            }
            case Mode::sync:
            {
                const double x = p.at * s.k;
                r.cell = std::floor (x);
                r.to = { x - r.cell, p.speed * s.k, false };
                return r;
            }
            case Mode::mirror:
                if (1.0 - s.k < 2.5 * speed) // the way back would be over before it's heard
                    break;
                r.turned = p.at >= s.k;
                r.to = r.turned ? Place { (1.0 - p.at) / (1.0 - s.k), -p.speed / (1.0 - s.k), false } : Place { p.at / s.k, p.speed / s.k, false };
                return r;
            case Mode::squeeze:
                if (1.0 - s.k < speed)
                    break;
                r.to = { p.at / s.k, p.speed / s.k, p.at >= s.k };
                return r;
            case Mode::steps:
            {
                // Once there are more than it can play, they blur into a straight line.
                r.mix = juce::jmax (juce::jlimit (0.0, 1.0, 4.0 * s.k * speed - 1.0), juce::jlimit (0.0, 1.0, (s.k - 900.0) * 0.01));
                r.cell = std::floor (p.at * s.k);
                const double middle = 0.5 * (r.cell / s.k + juce::jmin (1.0, (r.cell + 1.0) / s.k));
                r.to = { middle + (p.at - middle) * r.mix, p.speed * r.mix, false };
                return r;
            }
            case Mode::none:
                break;
        }
        r.to = p;
        r.on = false;
        return r;
    }

    /** Where it was, before forward() took it to `x` by the same way as it did `r`. */
    static double backward (const Stage& s, const Step& r, double x) noexcept
    {
        if (! r.on)
            return x;
        switch (s.mode)
        {
            case Mode::bend:    { double slope; return bent (x, 1.0 / s.k, slope); }
            case Mode::sync:    return (x + r.cell) / s.k;
            case Mode::mirror:  return r.turned ? 1.0 - x * (1.0 - s.k) : x * s.k;
            case Mode::squeeze: return x * s.k;
            case Mode::steps:
            {
                const double middle = 0.5 * (r.cell / s.k + juce::jmin (1.0, (r.cell + 1.0) / s.k));
                return middle + (x - middle) / juce::jmax (1.0e-6, r.mix);
            }
            case Mode::none:    break;
        }
        return x;
    }

    /** The last place before where it is now where this one makes the wave jump or turn, in what goes into it. */
    static double lastEdge (const Stage& s, const Step& r, bool up) noexcept
    {
        switch (s.mode)
        {
            case Mode::sync:    return up ? 0.0 : 1.0; // every time but the first, the wave goes on from its own end
            case Mode::mirror:  return r.turned ? (up ? s.k : 1.0) : (up ? 0.0 : s.k);
            case Mode::squeeze: return r.to.silent ? (up ? s.k : 1.0) : (up ? 0.0 : s.k);
            case Mode::steps:   return r.mix >= 1.0 ? 1.0e9 : up ? r.cell / s.k : juce::jmin (1.0, (r.cell + 1.0) / s.k);
            case Mode::bend:
            case Mode::none:    break;
        }
        return 1.0e9;
    }

    /** And where the wave itself does. */
    static double lastEdge (const Place& p, bool middle) noexcept
    {
        const bool up = p.speed > 0.0, second = middle && p.at >= 0.5;
        return second ? (up ? 0.5 : 1.0) : up ? 0.0 : middle ? 0.5 : 1.0;
    }

    /** Whether it may have been there within the last sample, going as fast as it is now, or up to `room` times as fast. */
    static bool justPast (const Place& p, double edge, double room) noexcept { return std::abs (p.at - edge) <= room * std::abs (p.speed); }
    static constexpr double evenBent = 2.5; // a bend changes it by less than that from one sample to the next

    /** How many samples ago it last came to where the wave may jump or turn, at most about 2. */
    static double lastBreak (const Chain& chain, int count, const Place& start, bool edge, bool middle) noexcept
    {
        std::array<Step, (size_t) most> steps;
        double nearest = 1.0e9;
        Place p = start;

        // `at`: a place in what goes into chain[i], or in the wave itself if i is -1.
        const auto consider = [&] (int i, double at)
        {
            if (! justPast (p, at, evenBent))
                return;
            for (int outer = i + 1; outer < count; ++outer)
                at = backward (chain[(size_t) outer], steps[(size_t) outer], at);
            nearest = juce::jmin (nearest, juce::jmax (0.0, (start.at - at) / start.speed));
        };

        for (int i = count; --i >= 0;)
        {
            const auto& s = chain[(size_t) i];
            auto& r = steps[(size_t) i];
            r = forward (s, p);
            if (r.on)
                consider (i, lastEdge (s, r, p.speed > 0.0));
            p = r.to;
            if (p.silent)
                return nearest;
        }
        if (edge && std::abs (p.speed) > 1.0e-12)
            consider (-1, lastEdge (p, middle));
        return nearest;
    }

public:
    /** What's played of them, twice a sample: room for the corrections to what came just
        before a jump, which is why it's `early` half-samples behind. */
    class Line
    {
    public:
        static constexpr int early = 8;

        void add (int half, double v) noexcept { line[(size_t) (half + early)] += v; }
        /** A jump of `height` and a corner of `turn` (how much steeper it goes on, for each half-sample),
            `since` half-samples before that one. */
        void jump (int half, double since, double height, double turn) noexcept;

        const double* get (int half) const noexcept { return line.data() + half; }
        /** On to the next piece, `halves` later. */
        void next (int halves) noexcept
        {
            for (size_t i = 0; i < line.size(); ++i)
                line[i] = i + (size_t) halves < line.size() ? line[i + (size_t) halves] : 0.0;
        }
        void clear() noexcept { line.fill (0.0); }
        /** As if it had been where this piece starts until then. Returns where that is. */
        double startFlat() noexcept
        {
            std::fill_n (line.begin(), (size_t) early, line[(size_t) early]);
            return line[(size_t) early];
        }

    private:
        std::array<double, 2 * (size_t) BlockContext::longestPiece + 2 * (size_t) early> line {};
    };
};

} // namespace gallium
