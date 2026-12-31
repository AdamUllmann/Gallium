#include "Wavetable.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <complex>

namespace gallium
{

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    constexpr int topSize = 4096; // the fullest level's

    /** How loud Wavetable::read() makes a harmonic with n cycles in topSize
        samples (n up to a quarter of them): what the levels make up for. */
    const std::vector<float>& makeUp()
    {
        static const auto gains = []
        {
            // The response of the 4-point curve, from what it makes of a
            // single sample: a hump from two samples before it to two after.
            const auto curve = [] (int point, double z) // the sample is y[point]
            {
                const double y[4] { point == 0 ? 1.0 : 0.0, point == 1 ? 1.0 : 0.0, point == 2 ? 1.0 : 0.0, point == 3 ? 1.0 : 0.0 };
                const double even1 = y[2] + y[1], odd1 = y[2] - y[1], even2 = y[3] + y[0], odd2 = y[3] - y[0];
                const double c0 = even1 * 0.46567255120778489 + even2 * 0.03432729708429672;
                const double c1 = odd1 * 0.53743830753560162 + odd2 * 0.15429462557307461;
                const double c2 = even1 * -0.251942101340217 + even2 * 0.25194744935939062;
                const double c3 = odd1 * -0.46896069955075126 + odd2 * 0.15578800670302476;
                const double c4 = even1 * 0.00986988334359864 + even2 * -0.00989340017126506;
                return (((c4 * z + c3) * z + c2) * z + c1) * z + c0;
            };
            constexpr int steps = 32; // per sample
            std::array<std::array<double, steps>, 4> hump;
            for (int point = 0; point < 4; ++point)
                for (int s = 0; s < steps; ++s)
                    hump[(size_t) point][(size_t) s] = curve (point, (s + 0.5) / steps - 0.5);

            std::vector<float> g ((size_t) topSize / 4 + 1, 1.0f);
            for (size_t n = 1; n < g.size(); ++n)
            {
                double sum = 0.0;
                for (int point = 0; point < 4; ++point)
                    for (int s = 0; s < steps; ++s)
                        sum += hump[(size_t) point][(size_t) s] * std::cos (twoPi * (double) n / topSize * ((s + 0.5) / steps + 1.0 - point));
                g[n] = (float) (steps / sum);
            }
            return g;
        }();
        return gains;
    }

    using Complex = juce::dsp::Complex<float>;
}

std::shared_ptr<const Wavetable> Wavetable::make (const float* source, int count, const Wavetable* likeThis)
{
    count = juce::jmin (count, maxWaves);
    if (source == nullptr || count < 1)
        return nullptr;

    auto table = std::make_shared<Wavetable>();
    table->numWaves = count;
    table->waves.assign (source, source + (size_t) count * waveSize);

    // No DC, and the loudest at full scale.
    float peak = 0.0f;
    for (int w = 0; w < count; ++w)
    {
        auto* wave = table->waves.data() + (size_t) w * waveSize;
        double sum = 0.0;
        for (int i = 0; i < waveSize; ++i)
        {
            if (! std::isfinite (wave[i]))
                wave[i] = 0.0f;
            sum += wave[i];
        }
        juce::FloatVectorOperations::add (wave, (float) (-sum / waveSize), waveSize);
        const auto range = juce::FloatVectorOperations::findMinAndMax (wave, waveSize);
        peak = juce::jmax (peak, -range.getStart(), range.getEnd());
    }
    if (peak > 1.0e-6f)
        juce::FloatVectorOperations::multiply (table->waves.data(), 1.0f / peak, (int) table->waves.size());

    for (int l = 0; l < numLevels; ++l)
    {
        auto& level = table->levels[(size_t) l];
        level.limit = std::exp2 (10.0 - l / 3.0);
        level.size = juce::jmax (16, 4 << (10 - l / 3));
        level.data.resize ((size_t) count * ((size_t) level.size + 3));
    }

    // Each level from the wave's harmonics, two waves at a time: one as the
    // real part of what's transformed, and one as the imaginary part.
    const auto& gains = makeUp();
    const juce::dsp::FFT forwards (11);
    std::vector<std::unique_ptr<juce::dsp::FFT>> back (13);
    std::vector<Complex> in ((size_t) topSize), out ((size_t) topSize), harmonics ((size_t) waveSize);

    for (int w = 0; w < count; w += 2)
    {
        const float* const a = table->getWave (w);
        const float* const b = w + 1 < count ? table->getWave (w + 1) : nullptr;
        if (const int together = b != nullptr ? 2 : 1;
            likeThis != nullptr && likeThis->numWaves == count && std::equal (a, a + together * waveSize, likeThis->getWave (w)))
        {
            for (size_t l = 0; l < table->levels.size(); ++l)
            {
                auto& level = table->levels[l];
                const size_t stride = (size_t) level.size + 3, from = (size_t) w * stride;
                std::copy_n (likeThis->levels[l].data.begin() + (std::ptrdiff_t) from, (size_t) together * stride, level.data.begin() + (std::ptrdiff_t) from);
            }
            continue;
        }
        for (int i = 0; i < waveSize; ++i)
            in[(size_t) i] = { a[i], b != nullptr ? b[i] : 0.0f };
        forwards.perform (in.data(), harmonics.data(), false);

        for (auto& level : table->levels)
        {
            const int size = level.size, top = juce::jmin (waveSize / 2 - 1, (int) (level.limit + 1.0e-6)), order = juce::roundToInt (std::log2 (size));
            std::fill (in.begin(), in.begin() + size, Complex());
            for (int h = 1; h <= top; ++h)
            {
                const float g = gains[(size_t) (h * (topSize / size))] * (float) size / waveSize;
                in[(size_t) h] = harmonics[(size_t) h] * g;
                in[(size_t) (size - h)] = harmonics[(size_t) (waveSize - h)] * g;
            }
            auto& fft = back[(size_t) order];
            if (fft == nullptr)
                fft = std::make_unique<juce::dsp::FFT> (order);
            fft->perform (in.data(), out.data(), true);

            const size_t stride = (size_t) size + 3;
            for (int k = 0; k < (b != nullptr ? 2 : 1); ++k)
            {
                float* const to = level.data.data() + (size_t) (w + k) * stride;
                for (int i = 0; i < size; ++i)
                    to[i + 1] = k == 0 ? out[(size_t) i].real() : out[(size_t) i].imag();
                to[0] = to[size];
                to[size + 1] = to[1];
                to[size + 2] = to[2];
            }
        }
    }
    return table;
}

//==============================================================================
void WavetableScan::prepare (int maxBlockSize)
{
    at.assign ((size_t) juce::jmax (1, maxBlockSize), 0.0f);
    leaving.assign (at.size(), 0.0f);
    unheld.assign (at.size(), 0.0f);
    widths.assign (at.size(), 1.0f);
    fading = false;
    started = false;
}

void WavetableScan::run (const float* positions, bool positionSteady, const float* blends, bool blendSteady,
                         int numWaves, double sampleRate, int numSamples) noexcept
{
    numSamples = juce::jmin (numSamples, (int) at.size());
    const float top = (float) (numWaves - 1);
    const int glide = juce::jmax (1, (int) (glideSeconds * sampleRate));

    if (! std::exchange (started, true))
    {
        position.set (clean (positions[0]));
        blending.set (clean (blends[0]));
        lastPosition = position.now * top;
        last = hold (lastPosition, blending.now);
        speed = fade = 0.0f;
        sinceJump = 0;
    }
    if (positionSteady)
        position.aim (clean (positions[0]), glide);
    if (blendSteady)
        blending.aim (clean (blends[0]), glide);

    // Nothing moving, as mostly: the same wave all along.
    fading = fade > 0.0f;
    still = false;
    if (positionSteady && blendSteady && position.left == 0 && blending.left == 0 && ! fading && speed < 1.0e-7f)
    {
        lastPosition = position.now * top;
        last = hold (lastPosition, blending.now);
        std::fill (at.begin(), at.begin() + numSamples, last);
        std::fill (unheld.begin(), unheld.begin() + numSamples, lastPosition);
        std::fill (widths.begin(), widths.begin() + numSamples, blending.now);
        still = true;
        sinceJump = juce::jmin (1 << 28, sinceJump + numSamples);
        return;
    }

    const float slowing = (float) std::exp (-1.0 / (0.001 * sampleRate)), fadeStep = (float) (1.0 / (fadeSeconds * sampleRate));
    const float stepSamples = (float) (stepSeconds * sampleRate);
    const int apart = (int) (0.005 * sampleRate);

    for (int i = 0; i < numSamples; ++i)
    {
        if (! positionSteady)
            position.set (clean (positions[i]));
        if (! blendSteady)
            blending.set (clean (blends[i]));

        const float p = position.next() * top, moved = std::abs (p - lastPosition);
        // Far in one sample, and nothing like how it was moving: that's a jump.
        if (! positionSteady && moved > 0.05f && moved > 8.0f * speed && sinceJump > apart && fade <= 0.0f)
        {
            from = last;
            fromUnheld = lastPosition;
            fade = 1.0f;
            fading = true;
            sinceJump = 0;
            speed = 0.0f;
        }
        else
            speed = juce::jmax (moved, speed * slowing);
        sinceJump = juce::jmin (1 << 28, sinceJump + 1);
        lastPosition = p;

        const float width = juce::jmax (blending.next(), speed * stepSamples);
        at[(size_t) i] = last = hold (p, width);
        unheld[(size_t) i] = p;
        widths[(size_t) i] = width;
        leaving[(size_t) i] = eased (fade);
        fade = juce::jmax (0.0f, fade - fadeStep);
    }
}

} // namespace gallium
