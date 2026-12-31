#include "UnisonPicture.h"

#include <algorithm>
#include <cmath>

namespace gallium::editor
{

UnisonPicture UnisonPicture::of (const gallium::OscillatorNode& osc)
{
    UnisonPicture p;
    if (osc.getFrequencyMode() != gallium::OscillatorNode::FrequencyMode::hz)
        return p; // an LFO hasn't any
    const auto now = [] (const gallium::InputPort& in, float most)
    {
        const float v = in.getShown().now;
        return std::isfinite (v) ? juce::jlimit (0.0f, most, v) : 0.0f;
    };
    p.copies = osc.getUnison();
    p.spacing = osc.getSpacing();
    p.stack = osc.getStack();
    p.spread = now (osc.spreadInput, gallium::Unison::maxSpread);
    p.width = now (osc.widthInput, 1.0f);
    p.blend = now (osc.blendInput, 1.0f);
    p.phases = now (osc.phaseSpreadInput, 1.0f);
    p.tables = osc.getWaveform() == gallium::OscillatorNode::Waveform::wavetable ? now (osc.tableSpreadInput, 1.0f) : 0.0f;
    return p;
}

bool UnisonPicture::looksLike (const UnisonPicture& other) const noexcept
{
    if (! isOn() && ! other.isOn())
        return true;
    const auto same = [] (float a, float b, float within) { return std::abs (a - b) < within; };
    return copies == other.copies && spacing == other.spacing && stack == other.stack
        && same (spread, other.spread, 0.05f) && same (width, other.width, 0.004f) && same (blend, other.blend, 0.004f)
        && same (phases, other.phases, 0.004f) && same (tables, other.tables, 0.002f);
}

void UnisonPicture::forEachGhost (juce::Colour colour, const std::function<void (int, const gallium::Unison::Copy&, float, juce::Colour)>& ghost) const
{
    if (! isOn() || blend <= 0.0f)
        return;
    const auto all = gallium::Unison::copiesOf (copies, spacing, stack);
    std::vector<int> order;
    for (int k = 0; k < copies; ++k)
        if (copies % 2 == 0 || k != gallium::Unison::middleOf (copies))
            order.push_back (k);
    std::sort (order.begin(), order.end(), [&all] (int a, int b) { return std::abs (all[(size_t) a].place) > std::abs (all[(size_t) b].place); });

    const float strength = (0.20f + 0.40f * blend) / std::sqrt ((float) copies / 6.0f);
    for (const int k : order)
    {
        const auto& copy = all[(size_t) k];
        ghost (k, copy, 0.5f * copy.place * tables, colour.withRotatedHue (0.13f * copy.side * width).withMultipliedAlpha (juce::jlimit (0.12f, 0.6f, strength)));
    }
}

void UnisonPicture::draw (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour, const std::function<std::vector<float> (float)>& lineOf) const
{
    // Most of the way it can go is in the first 50 cents, where the ear is too.
    const float fan = 0.65f * std::pow (juce::jlimit (0.0f, 1.0f, spread / 200.0f), 0.6f);
    const int steps = juce::jmax (24, juce::roundToInt (area.getWidth() * 1.5f));
    std::vector<float> line;
    float lineIs = -100.0f;

    forEachGhost (colour, [&] (int k, const gallium::Unison::Copy& copy, float along, juce::Colour ghost)
    {
        if (line.empty() || ! juce::exactlyEqual (along, lineIs))
        {
            line = lineOf (along);
            lineIs = along;
        }
        if (line.empty())
            return;

        const float speed = (1.0f + fan * copy.place) * std::exp2 ((float) copy.semitones / 12.0f);
        const float scattered = (float) k * 0.618034f + 0.37f;
        const float start = phases * 0.11f * (2.0f * (scattered - std::floor (scattered)) - 1.0f);
        const float height = area.getHeight() * 0.5f * (0.25f + 0.75f * blend);
        const auto size = (float) line.size();

        juce::Path path;
        for (int i = 0; i <= steps; ++i)
        {
            const float x = (float) i / (float) steps;
            float at = start + x * speed;
            at = (at - std::floor (at)) * size;
            const auto first = juce::jmin ((size_t) at, line.size() - 1);
            const float next = line[(first + 1) % line.size()], v = line[first] + (next - line[first]) * (at - (float) first);
            const juce::Point<float> p (area.getX() + area.getWidth() * x, area.getCentreY() - v * height);
            if (i == 0) path.startNewSubPath (p);
            else        path.lineTo (p);
        }
        g.setColour (ghost);
        g.strokePath (path, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    });
}

} // namespace gallium::editor
