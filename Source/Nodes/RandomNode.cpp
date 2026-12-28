#include "RandomNode.h"
#include "../Graph/TempoSync.h"
#include "../Graph/TransportState.h"

#include <cmath>

namespace gallium
{

RandomNode::RandomNode (juce::String nodeId)
    : Node (std::move (nodeId), "Random"),
      timeInput (addInput ("Time")),
      smoothInput (addInput ("Smooth")),
      output (addOutput ("Out", SignalKind::value)),
      randomGen (makeSeed (id))
{
    timeInput.constantValue = 1.0f;   // 1 sample: white noise, as this node always made
    smoothInput.constantValue = 0.0f; // instant jumps
}

namespace
{
    std::atomic<bool> fixedSeeds { false };
    std::atomic<juce::int64> fixedSeedBase { 0 };
    std::atomic<juce::uint64> randomNodesMade { 0 };
}

void RandomNode::useFixedSeeds (juce::int64 base) noexcept
{
    fixedSeedBase.store (base);
    fixedSeeds.store (true);
    randomNodesMade.store (0);   // so a second processor made after this gets the same seeds as the first
}

juce::int64 RandomNode::makeSeed (const juce::String& nodeId)
{
    const auto n = randomNodesMade.fetch_add (1, std::memory_order_relaxed) + 1;
    const auto when = fixedSeeds.load() ? (juce::uint64) fixedSeedBase.load()
                                        : (juce::uint64) juce::Time::getMillisecondCounterHiRes();
    return (juce::int64) ((juce::uint64) nodeId.hashCode()
                          ^ when
                          ^ (n * 0x9E3779B97F4A7C15ull));
}

void RandomNode::useSeed (juce::int64 seed) noexcept
{
    seeded = true;
    ownSeed = seed;
    copiesMade = 0;
    randomGen.setSeed (seed);
}

void RandomNode::useSeedFrom (const RandomNode& master) noexcept
{
    if (master.seeded)
        useSeed ((juce::int64) ((juce::uint64) master.ownSeed ^ ((juce::uint64) ++master.copiesMade * 0x9E3779B97F4A7C15ull)));
}

void RandomNode::reset()
{
    samplesUntilNext = 0.0;
    lastGridIndex = std::numeric_limits<juce::int64>::min();
    current = from = to = 0.0f;
    glideLength = glidePosition = 0.0;
}

void RandomNode::copyDisplayStateFrom (const Node& voice) noexcept
{
    if (auto* other = dynamic_cast<const RandomNode*> (&voice))
    {
        lastKnownBpm.store (other->getLastKnownBpm(), std::memory_order_relaxed);
        lastEffectiveIntervalMs.store (other->getLastEffectiveIntervalMs(), std::memory_order_relaxed);
        lastSmooth.store (other->getLastSmooth(), std::memory_order_relaxed);
    }
}

float RandomNode::shapeGlide (GlideShape shape, float p) noexcept
{
    p = juce::jlimit (0.0f, 1.0f, p);
    switch (shape)
    {
        case GlideShape::easeIn:  return p * p * p;
        case GlideShape::easeOut: { const float q = 1.0f - p; return 1.0f - q * q * q; }
        case GlideShape::easeInOut:
        {
            if (p < 0.5f) return 4.0f * p * p * p;
            const float q = 2.0f - 2.0f * p;
            return 1.0f - 0.5f * q * q * q;
        }
        case GlideShape::linear:
        default: return p;
    }
}

void RandomNode::process (const BlockContext& ctx)
{
    const double sr = ctx.sampleRate > 0.0 ? ctx.sampleRate : 44100.0;
    const double bpm = (ctx.transport != nullptr && ctx.transport->bpm > 0.0) ? ctx.transport->bpm : 120.0;
    lastKnownBpm.store (bpm, std::memory_order_relaxed);

    const float* timeRaw = timeInput.resolve (ctx);
    const float* smoothRaw = smoothInput.resolve (ctx);
    float* out = output.buffer.getWritePointer (0);

    const TimeMode mode = getTimeMode();
    const GlideShape shape = getGlideShape();
    const double samplesPerQuarter = sr * 60.0 / bpm;

    // BPM: a plain on-node Time keeps one anchored note length; a
    // connected one is read as ms and snapped to the nearest enabled
    // length, sample by sample (see DelayNode.cpp, which does the same).
    double msCandidates[TempoSync::maxCandidates];
    int numMsCandidates = 0;
    bool anchored = false;
    double anchoredQuarterNotes = 0.0;

    if (mode == TimeMode::bpm)
    {
        anchored = timeInput.mode.load (std::memory_order_relaxed) == InputSourceMode::constant;

        double durations[TempoSync::maxCandidates];
        const int n = TempoSync::collectDurationsInSeconds (bpm, getSyncStraight(), getSyncTriplet(), getSyncDotted(), durations);
        for (int i = 0; i < n; ++i)
            msCandidates[numMsCandidates++] = durations[i] * 1000.0;

        if (anchored)
        {
            if (! hasAnchoredLength.load (std::memory_order_relaxed))
            {
                const double snappedMs = TempoSync::snapToNearest ((double) timeInput.constantValue.load (std::memory_order_relaxed),
                                                                   msCandidates, numMsCandidates);
                setAnchoredLength (snappedMs > 0.0 ? snappedMs * 0.001 * bpm / 60.0 : 0.5);
            }
            anchoredQuarterNotes = juce::jmax (1.0e-6, getAnchoredLength());
        }
    }

    // How long one value lasts, in samples, at sample i.
    const auto stepLengthAt = [&] (int i) -> double
    {
        double samples;
        switch (mode)
        {
            case TimeMode::milliseconds:
                samples = (double) juce::jlimit (0.0f, maxTimeMs, timeRaw[i]) * 0.001 * sr;
                break;
            case TimeMode::hz:
                samples = sr / (double) juce::jlimit (minTimeHz, maxTimeHz, timeRaw[i]);
                break;
            case TimeMode::bpm:
                if (anchored)
                    samples = anchoredQuarterNotes * samplesPerQuarter;
                else
                    samples = TempoSync::snapToNearest ((double) timeRaw[i], msCandidates, numMsCandidates) * 0.001 * sr;
                break;
            case TimeMode::samples:
            default:
                samples = (double) juce::jlimit (0.0f, maxTimeSamples, timeRaw[i]);
                break;
        }
        return juce::jmax (1.0, samples);
    };

    // While the host plays, BPM picks follow the song position's grid.
    const bool onGrid = mode == TimeMode::bpm && ctx.transport != nullptr && ctx.transport->isPlaying;
    const double ppqPerSample = 1.0 / samplesPerQuarter;
    if (! onGrid)
        lastGridIndex = std::numeric_limits<juce::int64>::min();

    double stepLength = 1.0;

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        stepLength = stepLengthAt (i);
        bool pick;

        if (onGrid)
        {
            const double lengthQn = stepLength * ppqPerSample;
            const double ppq = ctx.transport->ppqPosition + (double) i * ppqPerSample;
            const auto gridIndex = (juce::int64) std::floor (ppq / lengthQn + 1.0e-9);
            pick = gridIndex != lastGridIndex;
            lastGridIndex = gridIndex;
        }
        else
        {
            // A shortened Time takes effect now, not after the old, longer
            // step has run out.
            samplesUntilNext = juce::jmin (samplesUntilNext, stepLength);
            pick = samplesUntilNext <= 0.0;
            if (pick)
                samplesUntilNext += stepLength;
            samplesUntilNext -= 1.0;
        }

        if (pick)
        {
            from = current;
            to = nextValue();
            const float smooth = juce::jlimit (0.0f, 1.0f, smoothRaw[i]);
            lastSmooth.store (smooth, std::memory_order_relaxed);
            glideLength = (double) smooth * stepLength;
            glidePosition = 0.0;
        }

        if (glideLength < 1.0)
        {
            current = to;
        }
        else
        {
            glidePosition += 1.0;
            const float p = (float) juce::jmin (1.0, glidePosition / glideLength);
            current = from + (to - from) * shapeGlide (shape, p);
        }

        out[i] = current;
    }

    lastEffectiveIntervalMs.store ((float) (stepLength / sr * 1000.0), std::memory_order_relaxed);
}

} // namespace gallium
