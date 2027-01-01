#include "Warps.h"
#include "BandLimitedWaves.h"

namespace gallium
{

void Warps::Line::jump (int half, double since, double height, double turn) noexcept
{
    for (int k = -early; k < early; ++k)
        line[(size_t) (half + early + k)] += height * (double) bandlimited::stepResidual (k + since) + turn * (double) bandlimited::rampResidual (k + since);
}

} // namespace gallium
