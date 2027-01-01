#pragma once

#include "../Nodes/OscillatorNode.h"

#include <vector>

namespace gallium::editor
{

/** An Oscillator's warps as they are just now, to draw a wave through them. */
struct WarpPicture
{
    static WarpPicture of (const gallium::OscillatorNode& osc) { WarpPicture p; p.count = osc.getShownWarps (p.chain); return p; }

    bool isOn() const noexcept { return count > 0; }

    bool looksLike (const WarpPicture& other) const noexcept
    {
        if (count != other.count)
            return false;
        for (size_t i = 0; i < (size_t) count; ++i)
            if (chain[i].mode != other.chain[i].mode || std::abs (chain[i].k - other.chain[i].k) > 0.003 * chain[i].k)
                return false;
        return true;
    }

    /** What a wave comes to, given one cycle of it: `points` of one cycle again, starting `later` into it. */
    std::vector<float> warp (const std::vector<float>& wave, int points, double later = 0.0) const
    {
        std::vector<float> line ((size_t) points);
        const auto size = (double) wave.size();
        for (int i = 0; i < points && ! wave.empty(); ++i)
        {
            const auto p = gallium::Warps::through (chain, count, { gallium::Warps::wrapped ((i + 0.5) / points + later), 1.0e-6, false });
            if (p.silent)
                continue;
            const double at = juce::jlimit (0.0, size - 1.0e-6, p.at * size);
            const auto first = (size_t) at;
            line[(size_t) i] = wave[first] + (wave[(first + 1) % wave.size()] - wave[first]) * (float) (at - (double) first);
        }
        return line;
    }

    gallium::Warps::Chain chain {};
    int count = 0;
};

} // namespace gallium::editor
