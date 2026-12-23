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
    return name.isNotEmpty() && resourceFor (name, size) != nullptr;
}

std::shared_ptr<const SamplerNode::LoadedSample> load (const juce::String& name)
{
    // Weak, so a sample nothing uses any more is freed. Locked in case a
    // host restores a project off the message thread.
    static std::mutex lock;
    static std::map<juce::String, std::weak_ptr<const SamplerNode::LoadedSample>> decoded;
    const std::lock_guard<std::mutex> guard (lock);

    if (auto cached = decoded[name].lock())
        return cached;

    int size = 0;
    const char* data = resourceFor (name, size);
    if (data == nullptr || size <= 0)
        return nullptr;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (
        std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false)));
    if (reader == nullptr || reader->numChannels <= 0 || reader->lengthInSamples <= 0)
        return nullptr;

    auto loaded = std::make_shared<SamplerNode::LoadedSample>();
    loaded->sampleRate = reader->sampleRate;
    loaded->numChannels = (int) reader->numChannels;
    loaded->numFrames = (int) reader->lengthInSamples;
    loaded->buffer.setSize (loaded->numChannels, loaded->numFrames);
    reader->read (&loaded->buffer, 0, loaded->numFrames, 0, true, true);

    std::shared_ptr<const SamplerNode::LoadedSample> result = loaded;
    decoded[name] = result;
    return result;
}

} // namespace gallium::samples
