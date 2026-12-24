#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    Bends a sound's wave along a curve: distortion, from a little warmth to
    fuzz, or a wavefolder. What comes in is turned up by Drive (in dB), moved
    off centre by Bias, and put through the curve:

      - soft: tanh, rounding both halves of the wave alike (odd harmonics);
      - tube: rounds the top gently and squashes the bottom sooner, like a
        valve stage (even harmonics too);
      - hard: straight until it's cut off flat at +-1;
      - fold: turns back instead of cutting off, over and over (a sine).

    Quiet sound comes out as loud as Drive makes it (every curve has a slope
    of 1 in the middle), and it levels off at about 1 however far it's pushed. What
    Bias alone would put out is taken off again, so silence stays silence.

    Bending a wave makes harmonics without end, and the ones above half the
    sample rate would fold back down as an unmusical fizz. So the curve runs
    at twice the sample rate, between two steep half-band filters (each a
    pair of allpass chains, which costs little and adds next to no latency),
    and each step along it is the curve's average between two samples rather
    than its value at one (first-order antiderivative antialiasing). Together
    that's cleaner than four times oversampling alone. The sound comes out about
    three samples late.
*/
class ShaperNode : public Node
{
public:
    enum class Curve : int { soft = 0, tube, hard, fold };

    explicit ShaperNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;
    void reset() override;
    void copyDisplayStateFrom (const Node& voice) noexcept override;

    void setCurve (Curve c) noexcept { curve.store ((int) c, std::memory_order_relaxed); }
    Curve getCurve() const noexcept { return (Curve) curve.load (std::memory_order_relaxed); }

    /** What `input` comes out as, for drawing the curve. */
    static float shape (Curve curve, float input, float driveDb, float bias) noexcept;

    /** How far from 0 the input has reached lately, falling back slowly. For the editor. */
    std::atomic<float> displayPeak { 0.0f };

    static constexpr float minDriveDb = -24.0f, maxDriveDb = 60.0f, defaultDriveDb = 12.0f;

    InputPort& audioInput;
    InputPort& driveInput;
    InputPort& biasInput;
    OutputPort& audioOutput;

private:
    /** Four allpass sections in a row; two such chains make a half-band filter. */
    struct Allpasses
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

    template <typename Shape> void run (const BlockContext& ctx, const Shape& shape) noexcept;

    std::atomic<int> curve { (int) Curve::soft };

    // Audio thread's own.
    Allpasses upA, upB, downA, downB;
    double lastBent = 0.0;     // the previous point along the curve...
    double lastIntegral = 0.0; // ...and the curve's integral there
    Curve lastCurve = Curve::soft;
    bool fresh = true;         // neither is worth anything yet
    float lastDrive = -1000.0f;
    double gain = 1.0;
    bool silent = true;        // nothing in, and nothing left to come out
};

} // namespace gallium
