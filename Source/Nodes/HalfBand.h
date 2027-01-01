#pragma once

namespace gallium
{

/**
    Runs something at twice the sample rate: up() gives the two samples to
    work on for each one that comes in, and down() turns the two that come
    out of it back into one.

    For anything that makes harmonics without end (bending a wave, pushing
    its phase): the ones above half the sample rate would fold back down as
    an unmusical fizz, and at twice the rate there's room for them, until
    down() takes them off. Each half-band filter is a pair of allpass chains,
    which costs little and adds next to no latency (about three samples, up
    and down together): flat to 0.45 of the lower rate, 69 dB down from 0.55.
*/
class HalfBand
{
public:
    /** How late what up() gives is, in samples of the lower rate (for everything but the highest highs). */
    static constexpr double upDelay = 1.35;

    /** And how late what down() gives is. */
    static constexpr double downDelay = 0.85;

    void up (double in, double (&out)[2]) noexcept
    {
        out[0] = upA.run (chainA, in);
        out[1] = upB.run (chainB, in);
    }

    double down (const double (&in)[2]) noexcept
    {
        return 0.5 * (downB.run (chainB, in[0]) + downA.run (chainA, in[1]));
    }

    /** As if down() had been getting nothing but `v` for a long time. */
    void startDownAt (double v) noexcept
    {
        for (int i = 0; i < 4; ++i)
            downA.x1[i] = downA.y1[i] = downB.x1[i] = downB.y1[i] = v;
    }

private:
    static constexpr double chainA[4] = { 0.07711507983241622, 0.4820706250610472, 0.7968204713315797, 0.9412514277740471 };
    static constexpr double chainB[4] = { 0.2659685265210946, 0.6651041532634957, 0.8841015085506159, 0.9820054141886075 };

    struct Allpasses // four sections in a row
    {
        double x1[4] {}, y1[4] {};
        double run (const double (&coefficients)[4], double x) noexcept
        {
            for (int i = 0; i < 4; ++i)
            {
                const double y = coefficients[i] * (x - y1[i]) + x1[i];
                x1[i] = x;
                y1[i] = y;
                x = y;
            }
            return x;
        }
    };

    Allpasses upA, upB, downA, downB;
};

} // namespace gallium
