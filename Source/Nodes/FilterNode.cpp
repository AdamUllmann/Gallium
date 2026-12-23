#include "FilterNode.h"

#include <cmath>

namespace gallium
{

FilterNode::FilterNode (juce::String nodeId)
    : Node (std::move (nodeId), "Filter"),
      audioInput (addSignalInput ("Audio In")),
      cutoffInput (addInput ("Cutoff")),
      resonanceInput (addInput ("Resonance")),
      audioOutput (addOutput ("Out", SignalKind::audio))
{
    cutoffInput.constantValue = 1000.0f;
    resonanceInput.constantValue = 0.707f; // Butterworth Q -- maximally flat, no resonant peak
}

void FilterNode::reset()
{
    stageA_ic1eq = 0.0;
    stageA_ic2eq = 0.0;
    stageB_ic1eq = 0.0;
    stageB_ic2eq = 0.0;
    onePoleState = 0.0;
}

void FilterNode::setSlope (Slope s) noexcept
{
    if (getSlope() == s)
        return;

    slope.store ((int) s, std::memory_order_relaxed);

    // See this class's own header comment: whichever stages the *new*
    // Slope activates should start from known-silent state, not whatever
    // stale (possibly very old, possibly never-yet-used) values stageB/
    // onePoleState happen to still hold from the last time they ran.
    // stageA is deliberately left alone here even though it's inactive at
    // db6: every *other* Slope setting keeps it continuously running, so
    // resetting it on every adjustment would introduce a discontinuity
    // between db12/db18/db24 that isn't there today, just to also cover
    // the comparatively rare case of moving to or from db6 cleanly. A
    // brief artifact right after leaving db6 is the accepted trade-off,
    // consistent with how a Type change already isn't glitch-free either.
    stageB_ic1eq = 0.0;
    stageB_ic2eq = 0.0;
    onePoleState = 0.0;
}

int FilterNode::getEffectivePoles (Slope s, Type forType) noexcept
{
    const int poles = (int) s + 1; // db6->1, db12->2, db18->3, db24->4

    // Bandpass has no odd-pole equivalent -- a single pole can't produce
    // a band shape (see this class's own header comment) -- so round up
    // to the next even pole count rather than silently doing something
    // undefined with a "one-pole bandpass".
    if (forType == Type::bandPass && (poles % 2) != 0)
        return poles + 1;

    return poles;
}

double FilterNode::processTwoPoleStage (double x, double g, double q, Type type, double& ic1eq, double& ic2eq) noexcept
{
    const double k = 1.0 / q;
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;

    const double v3 = x - ic2eq;
    const double v1 = a1 * ic1eq + a2 * v3;
    const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
    ic1eq = 2.0 * v1 - ic1eq;
    ic2eq = 2.0 * v2 - ic2eq;

    switch (type)
    {
        case Type::highPass: return x - k * v1 - v2;
        case Type::bandPass: return k * v1; // normalised: unity peak gain at the centre frequency regardless of Q
        case Type::lowPass:
        default:              return v2;
    }
}

double FilterNode::processOnePoleStage (double x, double g, Type type, double& state) noexcept
{
    // TPT one-pole -- the same trapezoidal-integrator construction as the
    // two-pole stage above, just with a single state variable rather than
    // two. G is this stage's own (different formula, still g-derived)
    // feedback coefficient; state update mirrors the two-pole stage's own
    // "new state = 2*output - old state" pattern (lp + v == 2*lp - state,
    // since lp == v + state) -- verified algebraically, not just assumed,
    // before this was written.
    const double G = g / (1.0 + g);
    const double v = (x - state) * G;
    const double lp = v + state;
    state = lp + v;

    return type == Type::highPass ? (x - lp) : lp; // no bandpass case -- see getEffectivePoles()
}

void FilterNode::process (const BlockContext& ctx)
{
    const float* in = audioInput.resolve (ctx);
    const float* cutoffHz = cutoffInput.resolve (ctx);
    const float* resonance = resonanceInput.resolve (ctx);
    float* out = audioOutput.buffer.getWritePointer (0);

    const Type currentType = getType();
    const int poles = getEffectivePoles (getSlope(), currentType);
    const bool useStageA = poles >= 2;        // the user's own Resonance -- skipped only for the single-pole db6 case
    const bool useStageB = poles >= 4;        // second, flat-Q two-pole stage
    const bool useOnePole = (poles % 2) == 1; // db6/db18 on Lowpass/Highpass only (never true for Bandpass, see getEffectivePoles())

    // A dynamic, sample-rate-aware ceiling well short of Nyquist: tan()
    // in the coefficient below approaches infinity as its argument
    // approaches pi/2 (cutoff approaching sampleRate/2), so this is a
    // correctness guard, not just a UI-range nicety -- it has to hold
    // regardless of what a connected modulation source hands in, not
    // just what the on-node slider's own fixed range allows.
    const float nyquistSafeCeiling = (float) (ctx.sampleRate * 0.49);

    // tan() is most of what a filter costs, and most filters' cutoffs sit
    // still: it's only worked out again when the cutoff has moved.
    float lastCutoff = -1.0f;
    double g = 0.0;

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float cutoff = juce::jlimit (minCutoffHz, nyquistSafeCeiling, cutoffHz[i]);
        const float q = juce::jlimit (minResonance, maxResonance, resonance[i]);

        // Vadim Zavalishin's TPT/"zero-delay feedback" state-variable
        // filter. Coefficients follow every sample so Cutoff and
        // Resonance can genuinely be modulated at audio rate without the
        // zipper noise or instability a naive coefficient update would
        // risk -- verified numerically before being written here, see
        // this class's own doc comment. One `g` shared by every active
        // stage this sample -- they're all at the same Cutoff, only
        // stage A's own Q (the user's Resonance) differs from the rest.
        if (! juce::exactlyEqual (cutoff, lastCutoff))
        {
            lastCutoff = cutoff;
            g = std::tan (juce::MathConstants<double>::pi * (double) cutoff / ctx.sampleRate);
        }

        double y = (double) in[i];

        if (useStageA)
            y = processTwoPoleStage (y, g, (double) q, currentType, stageA_ic1eq, stageA_ic2eq);

        if (useStageB)
            y = processTwoPoleStage (y, g, (double) flatStageQ, currentType, stageB_ic1eq, stageB_ic2eq);

        if (useOnePole)
            y = processOnePoleStage (y, g, currentType, onePoleState);

        out[i] = (float) y;
    }
}

float FilterNode::computeMagnitudeResponseDb (Type type, Slope slope, float cutoffHz, float resonance,
                                               double sampleRate, float testFrequencyHz)
{
    const int poles = getEffectivePoles (slope, type);
    const bool useStageA = poles >= 2;
    const bool useStageB = poles >= 4;
    const bool useOnePole = (poles % 2) == 1;

    const float clampedCutoff = juce::jlimit (minCutoffHz, (float) (sampleRate * 0.49), cutoffHz);
    const float clampedQ = juce::jlimit (minResonance, maxResonance, resonance);
    const double g = std::tan (juce::MathConstants<double>::pi * (double) clampedCutoff / sampleRate);

    double stageA_ic1 = 0.0, stageA_ic2 = 0.0, stageB_ic1 = 0.0, stageB_ic2 = 0.0, onePole = 0.0;

    // Scaled to both the test tone's own period *and* the filter's own
    // settling-time scale (~1/cutoff) -- a fixed sample count would
    // measure too short a window at the low end of a 20Hz-20kHz sweep
    // (a handful of periods of a 20Hz tone alone is tens of milliseconds,
    // and a 20Hz Cutoff's own state takes a comparable time to settle),
    // and unnecessarily long at the high end. 40 periods to settle and 4
    // to measure the peak over is comfortably enough of each without
    // being wasteful; the two lower bounds keep this sane even for an
    // implausibly high test frequency where "40 periods" would otherwise
    // be too short to let a low Cutoff's own state settle at all.
    const double testPeriodSamples = sampleRate / (double) juce::jmax (1.0f, testFrequencyHz);
    const double settleScaleSamples = sampleRate / (double) juce::jmax (1.0f, clampedCutoff);
    const int numSamples = (int) juce::jmax (2000.0, testPeriodSamples * 40.0, settleScaleSamples * 40.0);
    const int measureWindow = (int) juce::jmax (200.0, testPeriodSamples * 4.0);
    const int measureFromSample = juce::jmax (0, numSamples - measureWindow);

    float peakAbs = 0.0f;

    for (int n = 0; n < numSamples; ++n)
    {
        const double t = (double) n / sampleRate;
        const double x = std::sin (2.0 * juce::MathConstants<double>::pi * (double) testFrequencyHz * t);

        double y = x;

        if (useStageA)
            y = processTwoPoleStage (y, g, (double) clampedQ, type, stageA_ic1, stageA_ic2);

        if (useStageB)
            y = processTwoPoleStage (y, g, (double) flatStageQ, type, stageB_ic1, stageB_ic2);

        if (useOnePole)
            y = processOnePoleStage (y, g, type, onePole);

        if (n >= measureFromSample)
            peakAbs = juce::jmax (peakAbs, (float) std::abs (y));
    }

    return 20.0f * std::log10 (juce::jmax (peakAbs, 1.0e-9f));
}

} // namespace gallium
