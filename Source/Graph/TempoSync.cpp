#include "TempoSync.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gallium::TempoSync
{

int collectLengthsInQuarterNotes (bool straight, bool triplet, bool dotted,
                                   double (&out)[maxCandidates]) noexcept
{
    int count = 0;

    for (int k = minLengthExponent; k <= maxLengthExponent; ++k)
    {
        const double straightLength = std::pow (2.0, (double) k);

        if (straight)
            out[count++] = straightLength;

        if (triplet)
            out[count++] = straightLength * (2.0 / 3.0); // 3 fit in the space of 2 -- shorter

        if (dotted)
            out[count++] = straightLength * 1.5; // dot adds half again -- longer
    }

    return count;
}

int collectDurationsInSeconds (double bpm, bool straight, bool triplet, bool dotted,
                                double (&out)[maxCandidates]) noexcept
{
    if (bpm <= 0.0)
        return 0;

    double lengths[maxCandidates];
    const int n = collectLengthsInQuarterNotes (straight, triplet, dotted, lengths);

    for (int i = 0; i < n; ++i)
        out[i] = (60.0 / bpm) * lengths[i];

    return n;
}

double snapToNearest (double value, const double* candidates, int numCandidates) noexcept
{
    if (numCandidates <= 0 || value <= 0.0)
        return value;

    const double logValue = std::log (std::max (value, 1.0e-9));
    double bestDistance = std::numeric_limits<double>::max();
    double best = value;

    for (int i = 0; i < numCandidates; ++i)
    {
        const double c = candidates[i];
        if (c <= 0.0)
            continue;

        const double distance = std::abs (std::log (c) - logValue);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = c;
        }
    }

    return best;
}

std::vector<Step> collectLabeledSteps (bool straight, bool triplet, bool dotted)
{
    static const char* const baseNames[numBaseLengths] =
    {
        "1/128", "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1", "2", "4"
    };

    std::vector<Step> steps;

    for (int i = 0; i < numBaseLengths; ++i)
    {
        const int k = minLengthExponent + i;
        const double straightLength = std::pow (2.0, (double) k);
        const juce::String baseName (baseNames[i]);

        if (straight)
            steps.push_back ({ straightLength, baseName });

        if (triplet)
            steps.push_back ({ straightLength * (2.0 / 3.0), baseName + " t" }); // 3 fit in the space of 2 -- shorter

        if (dotted)
            steps.push_back ({ straightLength * 1.5, baseName + "." }); // dot adds half again -- longer
    }

    std::sort (steps.begin(), steps.end(),
               [] (const Step& a, const Step& b) { return a.lengthInQuarterNotes < b.lengthInQuarterNotes; });

    return steps;
}

int findNearestStepIndex (const std::vector<Step>& steps, double targetLengthInQuarterNotes) noexcept
{
    if (steps.empty() || targetLengthInQuarterNotes <= 0.0)
        return -1;

    const double logTarget = std::log (std::max (targetLengthInQuarterNotes, 1.0e-9));
    int bestIndex = 0;
    double bestDistance = std::numeric_limits<double>::max();

    for (int i = 0; i < (int) steps.size(); ++i)
    {
        const double length = steps[(size_t) i].lengthInQuarterNotes;
        if (length <= 0.0)
            continue;

        const double distance = std::abs (std::log (length) - logTarget);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestIndex = i;
        }
    }

    return bestIndex;
}

bool isOwnLength (double lengthInQuarterNotes)
{
    double lengths[maxCandidates];
    const int n = collectLengthsInQuarterNotes (true, true, true, lengths);
    for (int i = 0; i < n; ++i)
        if (std::abs (lengthInQuarterNotes / lengths[i] - 1.0) < 1.0e-4)
            return false;
    return lengthInQuarterNotes > 0.0;
}

juce::String lengthToText (double lengthInQuarterNotes)
{
    // The simplest fraction of a whole note that it is.
    const double wholes = lengthInQuarterNotes / 4.0;
    const auto over = [wholes] (int denominator)
    {
        const double numerator = wholes * denominator;
        return numerator > 0.5 && std::abs (numerator - std::round (numerator)) < 1.0e-4 * numerator
                 ? juce::String (juce::roundToInt (numerator)) + (denominator > 1 ? "/" + juce::String (denominator) : juce::String())
                 : juce::String();
    };
    for (int denominator : { 1, 2, 4, 8, 16, 32, 64, 128, 3, 6, 12, 24, 48, 96 })
        if (const auto text = over (denominator); text.isNotEmpty())
            return text;
    for (int denominator = 5; denominator < 128; ++denominator) // a stranger one: 4/63
        if (const auto text = over (denominator); text.isNotEmpty())
            return text;
    return juce::String (lengthInQuarterNotes, 3) + "/4";
}

juce::String nameOfLength (double lengthInQuarterNotes)
{
    for (const auto& step : collectLabeledSteps (true, true, true))
        if (std::abs (lengthInQuarterNotes / step.lengthInQuarterNotes - 1.0) < 1.0e-4)
            return step.label;
    return lengthToText (lengthInQuarterNotes);
}

double lengthFromText (const juce::String& text)
{
    auto t = text.trim().toLowerCase();
    double scale = 4.0; // a whole note, in quarter notes
    if (t.endsWithChar ('t'))      { scale *= 2.0 / 3.0; t = t.dropLastCharacters (1).trimEnd(); }
    else if (t.endsWithChar ('.')) { scale *= 1.5;       t = t.dropLastCharacters (1).trimEnd(); }

    if (t.isEmpty() || ! t.containsOnly ("0123456789./ "))
        return 0.0;

    const double numerator = t.upToFirstOccurrenceOf ("/", false, false).getDoubleValue();
    const double denominator = t.containsChar ('/') ? t.fromFirstOccurrenceOf ("/", false, false).getDoubleValue() : 1.0;
    const double length = denominator > 0.0 ? scale * numerator / denominator : 0.0;
    return length > 0.02 && length <= 256.0 ? length : 0.0; // 1/128 triplet to 64 bars
}

double lengthInQuarterNotesFromFrequencyHz (double bpm, double frequencyHz) noexcept
{
    if (bpm <= 0.0 || frequencyHz <= 0.0)
        return 0.0;

    return bpm / (60.0 * frequencyHz);
}

double lengthInQuarterNotesFromDurationSeconds (double bpm, double durationSeconds) noexcept
{
    if (bpm <= 0.0 || durationSeconds <= 0.0)
        return 0.0;

    return durationSeconds * bpm / 60.0;
}

double frequencyHzFromLengthInQuarterNotes (double bpm, double lengthInQuarterNotes) noexcept
{
    if (bpm <= 0.0 || lengthInQuarterNotes <= 0.0)
        return 0.0;

    return bpm / (60.0 * lengthInQuarterNotes);
}

double durationSecondsFromLengthInQuarterNotes (double bpm, double lengthInQuarterNotes) noexcept
{
    if (bpm <= 0.0 || lengthInQuarterNotes <= 0.0)
        return 0.0;

    return (60.0 / bpm) * lengthInQuarterNotes;
}

} // namespace gallium::TempoSync
