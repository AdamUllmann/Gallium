#include "CustomWave.h"

#include <cmath>
#include <mutex>

namespace gallium
{

namespace
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
}

CustomWave::Harmonics CustomWave::toHarmonics (const Shape& shape)
{
    // shape(t) = sum level * sin (2 pi h t + phase)
    //          = sum (level cos phase) sin (2 pi h t) + (level sin phase) cos (2 pi h t)
    Harmonics out;
    constexpr int n = numPoints;
    for (int h = 1; h <= numHarmonics; ++h)
    {
        double s = 0.0, c = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double angle = twoPi * h * i / n;
            s += shape[(size_t) i] * std::sin (angle);
            c += shape[(size_t) i] * std::cos (angle);
        }
        const double scale = (h == numHarmonics ? 1.0 : 2.0) / n;
        s *= scale;
        c *= scale;
        out.level[(size_t) h] = (float) std::sqrt (s * s + c * c);
        out.phase[(size_t) h] = (float) std::atan2 (c, s);
    }
    return out;
}

CustomWave::Shape CustomWave::fromHarmonics (const Harmonics& harmonics)
{
    Shape shape {};
    constexpr int n = numPoints;
    for (int h = 1; h <= numHarmonics; ++h)
    {
        const float level = harmonics.level[(size_t) h];
        if (level <= 0.0f)
            continue;
        const double phase = harmonics.phase[(size_t) h];
        for (int i = 0; i < n; ++i)
            shape[(size_t) i] += level * (float) std::sin (twoPi * h * i / n + phase);
    }
    return shape;
}

CustomWave::Shape CustomWave::basicShape (int waveform)
{
    Shape shape {};
    for (int i = 0; i < numPoints; ++i)
    {
        const double p = (double) i / numPoints;
        float v = 0.0f;
        switch (waveform)
        {
            case 1:  v = (float) (2.0 * p - 1.0); break;                  // saw
            case 2:  v = p < 0.5 ? 1.0f : -1.0f; break;                    // square
            case 3:  v = (float) (4.0 * std::abs (p - 0.5) - 1.0); break;  // triangle
            default: v = (float) std::sin (twoPi * p); break;              // sine
        }
        shape[(size_t) i] = v;
    }
    return shape;
}

CustomWave::Shape CustomWave::normalised (Shape shape)
{
    float peak = 0.0f;
    for (float v : shape)
        peak = juce::jmax (peak, std::abs (v));
    if (peak > 1.0e-6f)
        for (auto& v : shape)
            v /= peak;
    return shape;
}

std::shared_ptr<const CustomWave::Tables> CustomWave::buildTables (const Shape& shape)
{
    // A few recent builds, so the copies of an Oscillator that a voice box
    // makes (one per voice) share one set of tables instead of each
    // building and holding their own.
    static std::mutex cacheLock;
    static std::vector<std::pair<Shape, std::shared_ptr<const Tables>>> cache;
    {
        const std::lock_guard<std::mutex> lock (cacheLock);
        for (auto& entry : cache)
            if (entry.first == shape)
                return entry.second;
    }

    static const int limits[] = { 128, 96, 64, 48, 32, 24, 16, 12, 8, 6, 4, 3, 2, 1 };
    constexpr int size = Tables::size;

    auto tables = std::make_shared<Tables>();
    for (int limit : limits)
    {
        tables->maxHarmonic.push_back (limit);
        tables->data.emplace_back ((size_t) size + 1, 0.0f);
    }

    // sin and cos over one cycle, so harmonic h at sample i is entry (h * i) mod size.
    std::vector<float> sinTab ((size_t) size), cosTab ((size_t) size);
    for (int i = 0; i < size; ++i)
    {
        sinTab[(size_t) i] = (float) std::sin (twoPi * i / size);
        cosTab[(size_t) i] = (float) std::cos (twoPi * i / size);
    }

    const auto harmonics = toHarmonics (shape);
    std::vector<float> contribution ((size_t) size);
    for (int h = 1; h <= numHarmonics; ++h)
    {
        const float level = harmonics.level[(size_t) h];
        if (level < 1.0e-6f)
            continue;
        const float a = level * std::cos (harmonics.phase[(size_t) h]); // with sin
        const float b = level * std::sin (harmonics.phase[(size_t) h]); // with cos
        for (int i = 0; i < size; ++i)
        {
            const size_t k = (size_t) ((h * i) & (size - 1));
            contribution[(size_t) i] = a * sinTab[k] + b * cosTab[k];
        }
        for (size_t t = 0; t < tables->data.size(); ++t)
            if (h <= tables->maxHarmonic[t])
                juce::FloatVectorOperations::add (tables->data[t].data(), contribution.data(), size);
    }

    // One scale for all of them: the fullest table peaks at 1.
    float peak = 0.0f;
    for (int i = 0; i < size; ++i)
        peak = juce::jmax (peak, std::abs (tables->data[0][(size_t) i]));
    const float scale = peak > 1.0e-6f ? 1.0f / peak : 0.0f;
    for (auto& table : tables->data)
    {
        juce::FloatVectorOperations::multiply (table.data(), scale, size);
        table[(size_t) size] = table[0];
    }

    std::shared_ptr<const Tables> result = tables;
    {
        const std::lock_guard<std::mutex> lock (cacheLock);
        cache.insert (cache.begin(), { shape, result });
        if (cache.size() > 8)
            cache.pop_back();
    }
    return result;
}

} // namespace gallium
