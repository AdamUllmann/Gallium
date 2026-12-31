#include "SampleLibrary.h"
#include "GalliumSamples.h"

#include <map>
#include <mutex>

namespace gallium::samples
{

namespace
{
    juce::String nameOf (const char* originalFilename)
    {
        return juce::String (originalFilename).upToLastOccurrenceOf (".", false, false);
    }

    const char* resourceFor (const juce::String& name, int& size)
    {
        for (int i = 0; i < GalliumSamples::namedResourceListSize; ++i)
            if (nameOf (GalliumSamples::originalFilenames[i]) == name)
                return GalliumSamples::getNamedResource (GalliumSamples::namedResourceList[i], size);

        size = 0;
        return nullptr;
    }

    const juce::String oldGrandPiano { "Grand Piano" };

    /**
        Before 0.1.2 there was one "Grand Piano", from recordings that asked
        for a credit in all music made with them. Patches that use it get the
        same notes at the same places from today's piano instead: 15 notes, A0
        up in steps of 6 keys, note k lasting 14 s x 0.9^k. (Today's has 22,
        A#0 up in steps of 4, lasting 11 s x 0.92^k: Resources/Samples/SOURCES.md.)
    */
    std::shared_ptr<SamplerNode::LoadedSample> makeOldGrandPiano (const SamplerNode::LoadedSample& piano)
    {
        const auto startOf = [&piano] (double first, double ratio, int k)
        {
            return juce::roundToInt (first * (1.0 - std::pow (ratio, k)) / (1.0 - ratio) * piano.sampleRate);
        };

        auto old = std::make_shared<SamplerNode::LoadedSample>();
        old->sampleRate = piano.sampleRate;
        old->numChannels = piano.numChannels;
        old->numFrames = startOf (14.0, 0.9, 15);
        old->buffer.setSize (old->numChannels, old->numFrames);
        old->buffer.clear();

        for (int k = 0; k < 15; ++k)
        {
            const int key = 21 + 6 * k;
            const int nearest = juce::jlimit (0, 21, juce::roundToInt ((key - 22) / 4.0));
            const double speed = std::exp2 ((key - (22 + 4 * nearest)) / 12.0);
            const int delay = (int) juce::Interpolators::Lagrange::getBaseLatency(); // it's this many samples late
            const int from = startOf (11.0, 0.92, nearest) + delay, available = juce::jmin (startOf (11.0, 0.92, nearest + 1), piano.numFrames) - from;
            const int to = startOf (14.0, 0.9, k), length = juce::jmin (startOf (14.0, 0.9, k + 1) - to, (int) (available / speed) - 8);

            for (int ch = 0; ch < old->numChannels; ++ch)
                juce::Interpolators::Lagrange().process (speed, piano.buffer.getReadPointer (ch, from), old->buffer.getWritePointer (ch, to), length, available, 0);
        }
        old->buffer.applyGain (1.5f); // the old one was that much louder
        return old;
    }
}

std::shared_ptr<const SamplerNode::LoadedSample> decode (std::unique_ptr<juce::AudioFormatReader> reader)
{
    constexpr juce::int64 most = 1 << 29; // samples in all: 2 GB of them
    constexpr unsigned int mostChannels = 64, mostBits = 64; // JUCE never finishes reading a WAV that says it has thousands, as a damaged one can
    if (reader == nullptr || reader->numChannels < 1 || reader->numChannels > mostChannels || reader->bitsPerSample > mostBits || ! (reader->sampleRate > 0.0) || reader->lengthInSamples < 1 || reader->lengthInSamples > most / (int) reader->numChannels)
        return nullptr;

    auto loaded = std::make_shared<SamplerNode::LoadedSample>();
    loaded->sampleRate = reader->sampleRate;
    loaded->numChannels = (int) reader->numChannels;
    loaded->numFrames = (int) reader->lengthInSamples;
    loaded->buffer.setSize (loaded->numChannels, loaded->numFrames);
    reader->read (&loaded->buffer, 0, loaded->numFrames, 0, true, true);
    return loaded;
}

juce::StringArray names()
{
    juce::StringArray list;
    for (int i = 0; i < GalliumSamples::namedResourceListSize; ++i)
        list.add (nameOf (GalliumSamples::originalFilenames[i]));
    list.sortNatural();
    return list;
}

bool exists (const juce::String& name)
{
    int size = 0;
    return name == oldGrandPiano || (name.isNotEmpty() && resourceFor (name, size) != nullptr);
}

std::shared_ptr<const SamplerNode::LoadedSample> load (const juce::String& name)
{
    // Weak, so a sample nothing uses any more is freed. Locked in case a
    // host restores a project off the message thread.
    static std::recursive_mutex lock;
    static std::map<juce::String, std::weak_ptr<const SamplerNode::LoadedSample>> decoded;
    const std::lock_guard<std::recursive_mutex> guard (lock);

    if (auto cached = decoded[name].lock())
        return cached;

    if (name == oldGrandPiano)
    {
        std::shared_ptr<const SamplerNode::LoadedSample> old;
        if (const auto piano = load ("Grand Piano Loud"))
            old = makeOldGrandPiano (*piano);
        decoded[name] = old;
        return old;
    }

    int size = 0;
    const char* data = resourceFor (name, size);
    if (data == nullptr || size <= 0)
        return nullptr;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto result = decode (std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (
        std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false))));
    if (result != nullptr)
        decoded[name] = result;
    return result;
}

} // namespace gallium::samples
