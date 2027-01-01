#pragma once

#include <cmath>

/** Sines and angles as polynomials, for when there are many of them: to about one part in 50 million. */
namespace gallium::quick
{

/** cos (2 pi y), for y from -0.25 to 0.25. */
inline double cosine (double y) noexcept
{
    const double z = y * y;
    return 1.0 + z * (-19.739208802178716 + z * (64.93939402266829 + z * (-85.45681720669373
                      + z * (60.24464137187666 + z * (-26.42625678337438 + z * 7.903536371318467)))));
}

/** sin (2 pi x), for x from 0 to 1. */
inline float sine (double x) noexcept
{
    const double c = cosine (x < 0.5 ? 0.25 - x : x - 0.75); // folded: sin (2 pi x) is cos (2 pi y), or -cos
    return (float) (x < 0.5 ? c : -c);
}

/** sin (pi x), for x from 0 to 0.5: nothing at all at 0. */
inline double halfSine (double x) noexcept
{
    const double y = 3.14159265358979323846 * x, z = y * y;
    return y * (1.0 + z * (-1.0 / 6.0 + z * (1.0 / 120.0 + z * (-1.0 / 5040.0 + z * (1.0 / 362880.0
                + z * (-1.0 / 39916800.0 + z * (1.0 / 6227020800.0)))))));
}

/** The angle whose sine and cosine go as `s` to `c`, as a part of half a turn: 0 to 1. `s` isn't negative. */
inline double angle (double s, double c) noexcept
{
    const double a = std::abs (c);
    const bool steep = s > a;
    const double r = steep ? a / s : a > 0.0 ? s / a : 0.0, z = r * r;
    const double t = r * (0.3183098862 + z * (-0.1061026968 + z * (0.0636414490 + z * (-0.0452283316 + z * (0.0339199416
                        + z * (-0.0239654367 + z * (0.0136585543 + z * (-0.0051457138 + z * 0.0009123480))))))));
    const double acute = steep ? 0.5 - t : t;
    return c < 0.0 ? 1.0 - acute : acute;
}

} // namespace gallium::quick
