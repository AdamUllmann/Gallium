#include "Recordings.h"

#include <cmath>
#include <map>
#include <mutex>

namespace gallium::recordings
{

namespace
{
    struct Entry
    {
        juce::String id, flac; // flac: base64
        double rate = 48000.0;
        float peak = 1.0f;
        int after = 0;
        Audio audio;
    };

    struct Shelf
    {
        std::mutex lock;
        std::map<juce::String, std::weak_ptr<const Entry>> kept;
        std::map<juce::String, std::weak_ptr<const Audio>> lent;
    };

    Shelf& shelf()
    {
        static Shelf s;
        return s;
    }

    template <typename Map>
    void dropExpired (Map& map)
    {
        for (auto it = map.begin(); it != map.end();)
            it = it->second.expired() ? map.erase (it) : std::next (it);
    }

    std::shared_ptr<const Entry> entryFor (const juce::String& id)
    {
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        const auto it = s.kept.find (id);
        return it != s.kept.end() ? it->second.lock() : nullptr;
    }

    void put (const std::shared_ptr<const Entry>& entry)
    {
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        dropExpired (s.kept);
        s.kept[entry->id] = entry;
    }

    // What a damaged file could claim to hold, at most: over 16 minutes at 48 kHz.
    constexpr juce::int64 maxFrames = 48000000;

    // The FLAC's own rate is always this: the format allows only some, and
    // the real one is saved beside it.
    constexpr double flacRate = 48000.0;

    juce::MemoryBlock encode (const Audio& sound, float peak)
    {
        const int frames = sound.numFrames + sound.afterEnd;
        juce::AudioBuffer<float> level (sound.numChannels, frames);
        for (int ch = 0; ch < sound.numChannels; ++ch)
            level.copyFrom (ch, 0, sound.buffer, ch, 0, frames);
        level.applyGain (1.0f / peak);

        juce::MemoryBlock block;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
        if (const auto writer = juce::FlacAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (flacRate).withNumChannels (sound.numChannels)
                                                                                     .withBitsPerSample (24).withQualityOptionIndex (5)))
            writer->writeFromAudioSampleBuffer (level, 0, frames);
        return block;
    }

    bool decode (Entry& entry, const void* data, size_t size)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, size, false), true));
        if (reader == nullptr || reader->numChannels < 1 || reader->lengthInSamples < 1)
            return false;

        const int frames = (int) juce::jmin (reader->lengthInSamples, maxFrames);
        auto& audio = entry.audio;
        audio.recording = true;
        audio.sampleRate = entry.rate;
        audio.numChannels = juce::jmin (2, (int) reader->numChannels);
        audio.afterEnd = juce::jlimit (0, frames - 1, entry.after);
        audio.numFrames = frames - audio.afterEnd;
        audio.buffer.setSize (audio.numChannels, frames);
        reader->read (&audio.buffer, 0, frames, 0, true, audio.numChannels > 1);
        audio.buffer.applyGain (entry.peak);
        return true;
    }

    const juce::String key { "recording" };
}

bool isId (const juce::String& text)
{
    return text.length() == 16 && text.containsOnly ("0123456789abcdef");
}

void IdMaker::add (const void* data, size_t size) noexcept
{
    // FNV-1a, 64 bits.
    auto h = hash;
    for (const auto* p = static_cast<const juce::uint8*> (data), *end = p + size; p != end; ++p)
        h = (h ^ *p) * 1099511628211ull;
    hash = h;
}

juce::String IdMaker::getId() const
{
    return juce::String::toHexString ((juce::int64) hash).paddedLeft ('0', 16);
}

juce::String idFor (const void* data, size_t size)
{
    IdMaker maker;
    maker.add (data, size);
    return maker.getId();
}

juce::MemoryBlock toWav (const juce::String& id)
{
    juce::MemoryBlock block;
    const auto entry = entryFor (id);
    if (entry == nullptr)
        return block;

    const auto& audio = entry->audio;
    auto options = juce::AudioFormatWriterOptions().withSampleRate (audio.sampleRate).withNumChannels (audio.numChannels).withBitsPerSample (32);
    if (audio.afterEnd > 0)
        options = options.withMetadataValues ({ { "NumSampleLoops", "1" }, { "Loop0Start", "0" }, { "Loop0End", juce::String (audio.numFrames - 1) } });

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
    if (const auto writer = juce::WavAudioFormat().createWriterFor (stream, options))
        writer->writeFromAudioSampleBuffer (audio.buffer, 0, audio.numFrames + audio.afterEnd);
    return block;
}

juce::String keep (const Audio& sound, Kept& kept)
{
    const int frames = sound.numFrames + sound.afterEnd;
    const float loudest = frames > 0 ? sound.buffer.getMagnitude (0, frames) : 0.0f;

    auto entry = std::make_shared<Entry>();
    entry->peak = std::isfinite (loudest) && loudest > 0.0f ? loudest : 1.0f;
    entry->rate = sound.sampleRate;
    entry->after = sound.afterEnd;

    const auto block = encode (sound, entry->peak);
    juce::MemoryOutputStream everything;
    everything << block;
    everything.writeDouble (entry->rate);
    everything.writeFloat (entry->peak);
    everything.writeInt (entry->after);
    entry->id = idFor (everything.getData(), everything.getDataSize());

    if (auto already = entryFor (entry->id))
    {
        kept = already;
        return already->id;
    }
    if (! decode (*entry, block.getData(), block.getSize()))
        return {};

    entry->flac = juce::Base64::toBase64 (block.getData(), block.getSize());
    put (entry);
    kept = entry;
    return entry->id;
}

std::shared_ptr<const Audio> find (const juce::String& id)
{
    if (auto entry = entryFor (id))
        return { entry, &entry->audio }; // whoever plays it holds on to the whole entry

    auto& s = shelf();
    const std::lock_guard<std::mutex> guard (s.lock);
    const auto it = s.lent.find (id);
    return it != s.lent.end() ? it->second.lock() : nullptr;
}

void lend (const juce::String& id, const std::shared_ptr<const Audio>& sound)
{
    auto& s = shelf();
    const std::lock_guard<std::mutex> guard (s.lock);
    dropExpired (s.lent);
    s.lent[id] = sound;
}

juce::StringArray idsIn (const juce::var& graph)
{
    juce::StringArray ids;
    const std::function<void (const juce::var&)> lookIn = [&] (const juce::var& v)
    {
        if (const auto* items = v.getArray())
            for (const auto& item : *items)
                lookIn (item);

        if (const auto* object = v.getDynamicObject())
            for (const auto& p : object->getProperties())
            {
                if (p.name.toString() == key && isId (p.value.toString()))
                    ids.addIfNotAlreadyThere (p.value.toString());
                else if (p.name.toString() != "recordings")
                    lookIn (p.value);
            }
    };
    lookIn (graph);
    return ids;
}

juce::StringArray idsIn (const juce::String& text)
{
    juce::StringArray ids;
    for (int at = 0; (at = text.indexOf (at, "\"" + key + "\"")) >= 0;)
    {
        at += key.length() + 2;
        const auto id = text.substring (at, at + 24).fromFirstOccurrenceOf ("\"", false, false).upToFirstOccurrenceOf ("\"", false, false);
        if (isId (id))
            ids.addIfNotAlreadyThere (id);
    }
    return ids;
}

std::vector<Kept> holdOn (const juce::StringArray& ids)
{
    std::vector<Kept> held;
    for (const auto& id : ids)
        if (auto entry = entryFor (id))
            held.push_back (entry);
    return held;
}

juce::String addTo (const juce::String& file, const juce::StringArray& ids)
{
    std::vector<std::shared_ptr<const Entry>> entries;
    size_t size = file.getNumBytesAsUTF8() + 64;
    for (const auto& id : ids)
        if (auto entry = entryFor (id))
        {
            size += entry->flac.getNumBytesAsUTF8() + 160;
            entries.push_back (std::move (entry));
        }

    const int end = file.lastIndexOfChar ('}');
    if (entries.empty() || end < 0)
        return file;

    const auto rest = file.substring (0, end).trimEnd();
    const auto number = [] (double value) { return juce::JSON::toString (juce::var (value)); };
    juce::MemoryOutputStream text (size);
    text << rest << (rest.endsWithChar ('{') ? "" : ",") << "\n  \"recordings\": {";
    for (const auto& entry : entries)
        text << (entry == entries.front() ? "" : ",") << "\n    \"" << entry->id << "\": { \"rate\": " << number (entry->rate)
             << ", \"peak\": " << number ((double) entry->peak) << ", \"after\": " << entry->after << ", \"flac\": \"" << entry->flac << "\" }";
    text << "\n  }\n}";
    return text.toUTF8();
}

juce::String toText (const juce::var& file, bool onOneLine)
{
    return addTo (juce::JSON::toString (file, onOneLine), idsIn (file));
}

std::vector<Kept> fromVar (const juce::var& saved)
{
    std::vector<Kept> held;
    if (const auto* all = saved.getDynamicObject())
        for (const auto& p : all->getProperties())
        {
            const auto id = p.name.toString();
            if (auto already = entryFor (id))
            {
                held.push_back (already);
                continue;
            }

            auto entry = std::make_shared<Entry>();
            entry->id = id;
            entry->flac = p.value.getProperty ("flac", {}).toString();
            entry->rate = juce::jlimit (1000.0, 1.0e6, (double) p.value.getProperty ("rate", 48000.0));
            entry->peak = (float) (double) p.value.getProperty ("peak", 1.0);
            entry->after = (int) p.value.getProperty ("after", 0);

            juce::MemoryOutputStream data;
            if (std::isfinite (entry->peak) && juce::Base64::convertFromBase64 (data, entry->flac) && decode (*entry, data.getData(), data.getDataSize()))
            {
                put (entry);
                held.push_back (entry);
            }
        }
    return held;
}

std::unique_ptr<juce::AudioFormatWriter> newWav (const juce::File& file, double sampleRate, int numChannels, bool overFullScale)
{
    if (file.getParentDirectory().createDirectory().failed())
        return nullptr;
    file.deleteFile();
    auto out = std::make_unique<juce::FileOutputStream> (file);
    if (! out->openedOk())
        return nullptr;

    std::unique_ptr<juce::OutputStream> stream = std::move (out);
    return juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (numChannels)
                                                               .withBitsPerSample (overFullScale ? 32 : 24)); // 32 is floating point
}

bool writeWav (const Audio& sound, double startFraction, double endFraction, const juce::File& file)
{
    const int start = juce::jlimit (0, sound.numFrames - 1, juce::roundToInt (startFraction * sound.numFrames));
    const int length = juce::jlimit (1, sound.numFrames - start, juce::roundToInt (endFraction * sound.numFrames) - start);
    const auto writer = newWav (file, sound.sampleRate, sound.numChannels, sound.buffer.getMagnitude (start, length) > 1.0f);
    return writer != nullptr && writer->writeFromAudioSampleBuffer (sound.buffer, start, length);
}

} // namespace gallium::recordings
