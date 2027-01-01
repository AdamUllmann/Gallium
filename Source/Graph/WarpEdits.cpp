#include "WarpEdits.h"

#include <algorithm>

namespace gallium::warpedits
{

namespace
{
    /** What sets an input. */
    struct Setting
    {
        InputSourceMode mode = InputSourceMode::constant;
        float value = 0.0f;
        Node* from = nullptr;
        int output = -1;
        Macro* macro = nullptr;
        float rangeMin = 0.0f, rangeMax = 1.0f;
        MidiSourceType midi = MidiSourceType::noteFrequencyHz;
        int controller = 1;

        static Setting of (const InputPort& in)
        {
            return { in.mode.load(), in.constantValue.load(), in.sourceNode.load(), in.sourceOutputIndex.load(), in.macroSource.load(),
                     in.macroRangeMin.load(), in.macroRangeMax.load(), in.midiType.load(), in.midiControllerNumber.load() };
        }

        void giveTo (InputPort& in) const
        {
            in.mode = InputSourceMode::constant; // first, and the new one last: it may be playing
            in.constantValue = value;
            in.sourceNode = nullptr;
            in.sourceOutputIndex = output;
            in.sourceNode = from;
            in.macroRangeMin = rangeMin;
            in.macroRangeMax = rangeMax;
            in.macroSource = macro;
            in.midiType = midi;
            in.midiControllerNumber = controller;
            in.mode = mode;
        }
    };

    struct Warp { Warps::Mode mode; Setting setting; };

    std::vector<Warp> allOf (const OscillatorNode& osc)
    {
        std::vector<Warp> all;
        const auto modes = osc.getWarps();
        for (int i = 0; i < osc.getNumWarps(); ++i)
            all.push_back ({ modes[(size_t) i], Setting::of (*osc.warpInputs[(size_t) i]) });
        return all;
    }

    void give (OscillatorNode& osc, const std::vector<Warp>& all)
    {
        OscillatorNode::WarpModes modes {};
        for (size_t i = 0; i < modes.size(); ++i)
        {
            modes[i] = i < all.size() ? all[i].mode : Warps::Mode::none;
            (i < all.size() ? all[i].setting : Setting()).giveTo (*osc.warpInputs[i]);
        }
        osc.setWarps (modes);
    }
}

bool add (OscillatorNode& osc, Warps::Mode mode)
{
    auto all = allOf (osc);
    if ((int) all.size() >= Warps::most || mode == Warps::Mode::none)
        return false;
    all.push_back ({ mode, {} });
    all.back().setting.value = Warps::neutral (mode);
    give (osc, all);
    return true;
}

void change (OscillatorNode& osc, int index, Warps::Mode mode)
{
    auto modes = osc.getWarps();
    if (! juce::isPositiveAndBelow (index, osc.getNumWarps()) || mode == Warps::Mode::none)
        return;
    auto& value = osc.warpInputs[(size_t) index]->constantValue;
    if (juce::exactlyEqual (value.load(), Warps::neutral (modes[(size_t) index])))
        value = Warps::neutral (mode);
    modes[(size_t) index] = mode;
    osc.setWarps (modes);
}

void move (OscillatorNode& osc, int from, int to)
{
    auto all = allOf (osc);
    if (! juce::isPositiveAndBelow (from, (int) all.size()) || ! juce::isPositiveAndBelow (to, (int) all.size()) || from == to)
        return;
    if (from < to)
        std::rotate (all.begin() + from, all.begin() + from + 1, all.begin() + to + 1);
    else
        std::rotate (all.begin() + to, all.begin() + from, all.begin() + from + 1);
    give (osc, all);
}

void remove (OscillatorNode& osc, int index)
{
    auto all = allOf (osc);
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return;
    all.erase (all.begin() + index);
    give (osc, all);
}

Warps::Mode suggest (const OscillatorNode& osc)
{
    const auto modes = osc.getWarps();
    for (int m = 1; m < Warps::numModes; ++m)
        if (std::find (modes.begin(), modes.end(), (Warps::Mode) m) == modes.end())
            return (Warps::Mode) m;
    return Warps::Mode::bend;
}

} // namespace gallium::warpedits
