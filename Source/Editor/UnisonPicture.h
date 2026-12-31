#pragma once

#include "../Nodes/OscillatorNode.h"

#include <JuceHeader.h>
#include <functional>
#include <vector>

namespace gallium::editor
{

/**
    What Unison does to a wave, to draw behind it: a ghost for each of the other
    copies, and something about it for everything that can be set.

      - How many: that many ghosts.
      - Spread: how much longer or shorter than the wave each one is, so they fan
        out from it to the right. Far more than they really are: 18 cents is a
        hundredth of a cycle, which couldn't be seen.
      - Spacing and Stack: how they're spaced as they do that, and the ones an
        octave up are twice as fast.
      - Width: colour. Those on the left turn one way from the wave's own, those on
        the right the other, and at no Width they're all the same as it.
      - Blend: how tall they are, and how faint.
      - Phase Spread: they start apart, instead of all at the left.
      - WT Spread: each is a different wave of the wavetable, and is shown where it
        stands in the big picture too (WavetableView).
*/
struct UnisonPicture
{
    /** As it's set now, or as whatever's plugged in has it. */
    static UnisonPicture of (const gallium::OscillatorNode& osc);

    bool isOn() const noexcept { return copies > 1; }
    bool looksLike (const UnisonPicture& other) const noexcept;

    /** Draws the ghosts of a wave. `lineOf` gives a copy's wave, any number of
        points along one cycle, from how far along the wavetable it is from the
        note's own (0 without one). */
    void draw (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, const std::function<std::vector<float> (float along)>& lineOf) const;

    /** Calls `ghost` for each copy but the middle one, the furthest first, with how far along the wavetable it is and its colour. */
    void forEachGhost (juce::Colour colour, const std::function<void (int index, const gallium::Unison::Copy&, float along, juce::Colour)>& ghost) const;

    int copies = 1;
    gallium::Unison::Spacing spacing = gallium::Unison::Spacing::smooth;
    gallium::Unison::Stack stack = gallium::Unison::Stack::none;
    float spread = 0.0f, width = 0.0f, blend = 0.0f, phases = 0.0f, tables = 0.0f;
};

} // namespace gallium::editor
