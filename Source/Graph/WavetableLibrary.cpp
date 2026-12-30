#include "WavetableLibrary.h"
#include "GalliumWavetables.h"
#include "PackLibrary.h"
#include "SampleLibrary.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <map>
#include <mutex>

namespace gallium::wavetables
{

namespace
{
    constexpr int waveSize = Wavetable::waveSize;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    const char* resource (const juce::String& originalFilename, int& size)
    {
        for (int i = 0; i < GalliumWavetables::namedResourceListSize; ++i)
            if (originalFilename == GalliumWavetables::originalFilenames[i])
                return GalliumWavetables::getNamedResource (GalliumWavetables::namedResourceList[i], size);
        size = 0;
        return nullptr;
    }

    /** Keeps what `make` makes for as long as anything plays it. */
    template <typename Make>
    std::shared_ptr<const Wavetable> shared (const juce::String& key, Make&& make)
    {
        static std::mutex lock; // a host may restore a project off the message thread
        static std::map<juce::String, std::weak_ptr<const Wavetable>> tables;
        const std::lock_guard<std::mutex> guard (lock);
        if (const auto it = tables.find (key); it != tables.end())
            if (auto table = it->second.lock())
                return table;

        std::shared_ptr<const Wavetable> table = make();
        for (auto it = tables.begin(); it != tables.end();)
            it = it->second.expired() ? tables.erase (it) : std::next (it);
        if (table != nullptr)
            tables[key] = table;
        return table;
    }

    /** The samples in each wave, as a file's "clm " chunk says: "<!>2048 ...", from Serum. 0 if it doesn't. */
    int waveLengthIn (juce::InputStream& in)
    {
        const auto idOf = [&in] { char id[4] {}; in.read (id, 4); return juce::String (juce::CharPointer_ASCII (id), 4); };
        const auto total = in.getTotalLength();
        if (total < 12 || idOf() != "RIFF")
            return 0;
        in.readInt();
        if (idOf() != "WAVE")
            return 0;

        while (in.getPosition() + 8 <= total)
        {
            const auto id = idOf();
            const auto size = (juce::int64) (juce::uint32) in.readInt();
            const auto start = in.getPosition();
            if (id == "clm " && size < 1000)
            {
                juce::MemoryBlock text;
                in.readIntoMemoryBlock (text, (int) size);
                const int length = text.toString().fromFirstOccurrenceOf ("<!>", false, false).getIntValue();
                return length >= 16 && length <= 65536 ? length : 0;
            }
            if (! in.setPosition (start + size + (size & 1)))
                break;
        }
        return 0;
    }

    /** How many samples each wave has, or 0 for a sound that isn't a wavetable. */
    int waveLengthOf (const sounds::Ptr& sound)
    {
        const int frames = sound->audio->numFrames;
        if (const auto in = sound->read())
            if (const int length = waveLengthIn (*in); length > 0 && length <= frames)
                return length;
        if (frames % waveSize == 0 && frames / waveSize <= Wavetable::maxWaves)
            return waveSize;
        return frames <= 2 * waveSize ? frames : 0;
    }

    std::vector<float> cut (const sounds::Audio& audio, int length)
    {
        const int count = juce::jlimit (1, Wavetable::maxWaves, audio.numFrames / length);
        std::vector<float> waves ((size_t) count * waveSize), part;
        for (int w = 0; w < count; ++w)
        {
            const float* cycle = audio.buffer.getReadPointer (0) + (size_t) w * (size_t) length;
            if (audio.numFrames < length) // a sound shorter than one wave
            {
                part.assign (cycle, cycle + audio.numFrames);
                part.resize ((size_t) length);
                cycle = part.data();
            }
            stretchCycle (cycle, length, waves.data() + (size_t) w * waveSize);
        }
        return waves;
    }

    /** What's in an audio file, as waves. A sound that a patch calls a table all the same is one, from its start. */
    std::vector<float> wavesIn (const sounds::Ptr& sound)
    {
        const int length = waveLengthOf (sound);
        return cut (*sound->audio, length > 0 ? length : waveSize);
    }

    std::shared_ptr<const sounds::Audio> decodeBuiltIn (const juce::String& name)
    {
        int size = 0;
        const char* const data = resource (name + ".flac", size);
        if (data == nullptr)
            return nullptr;
        juce::FlacAudioFormat flac;
        return samples::decode (std::unique_ptr<juce::AudioFormatReader> (flac.createReaderFor (new juce::MemoryInputStream (data, (size_t) size, false), true)));
    }

    std::vector<Entry> readIndex()
    {
        std::vector<Entry> list;
        int size = 0;
        const char* const text = resource ("index.json", size);
        const auto index = juce::JSON::parse (juce::String::fromUTF8 (text, size));
        if (const auto* entries = index.getProperty ("wavetables", juce::var()).getArray())
            for (const auto& e : *entries)
            {
                const auto file = e.getProperty ("file", juce::var()).toString();
                if (resource (file, size) != nullptr)
                    list.push_back ({ file.upToLastOccurrenceOf (".", false, false), e.getProperty ("category", juce::var()).toString(),
                                      e.getProperty ("description", juce::var()).toString(), {} });
            }
        return list;
    }
}

const std::vector<Entry>& builtIn()
{
    static const auto list = readIndex();
    return list;
}

juce::String defaultName()
{
    return builtIn().empty() ? juce::String() : builtIn().front().name;
}

bool isBuiltIn (const juce::String& name)
{
    return std::any_of (builtIn().begin(), builtIn().end(), [&name] (const Entry& e) { return e.name == name; });
}

std::shared_ptr<const Wavetable> builtIn (const juce::String& name)
{
    return shared ("built in/" + name, [&name]() -> std::shared_ptr<const Wavetable>
    {
        const auto audio = decodeBuiltIn (name);
        if (audio == nullptr)
            return nullptr;
        const auto waves = cut (*audio, waveSize);
        return Wavetable::make (waves.data(), (int) (waves.size() / waveSize));
    });
}

std::vector<float> wavesOf (const Entry& entry)
{
    if (entry.isBuiltIn())
    {
        const auto audio = decodeBuiltIn (entry.name);
        return audio != nullptr ? cut (*audio, waveSize) : std::vector<float>();
    }
    const auto sound = sounds::open (entry.file);
    return sound != nullptr && sound->audio != nullptr ? wavesIn (sound) : std::vector<float>();
}

sounds::Reference Entry::getReference() const
{
    return isBuiltIn() ? sounds::Reference { name, {}, false } : sounds::referenceTo (sounds::Kind::wavetable, file, nullptr);
}

std::vector<Entry> inFolder (const juce::File& folder)
{
    std::vector<Entry> list;
    for (const auto& path : sounds::namesInFolder (folder))
        list.push_back ({ path.fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false),
                          path.containsChar ('/') ? path.upToFirstOccurrenceOf ("/", false, false) : juce::String(), {}, folder.getChildFile (path) });
    return list;
}

std::vector<Entry> inPack (const juce::File& packFolder)
{
    const auto found = inFolder (packFolder.getChildFile ("Wavetables"));
    const auto manifest = juce::JSON::parse (packFolder.getChildFile ("pack.json").loadFileAsString());
    const auto* listed = manifest.getProperty ("wavetables", juce::var()).getArray();
    if (listed == nullptr || found.empty())
        return found;

    // The ones it lists, as it does, and then any others.
    std::vector<Entry> list;
    const auto isIn = [&list] (const juce::File& file) { return std::any_of (list.begin(), list.end(), [&file] (const Entry& e) { return e.file == file; }); };
    for (const auto& item : *listed)
    {
        const auto path = item.getProperty ("file", juce::var()).toString();
        const auto file = path.isEmpty() || juce::File::isAbsolutePath (path) ? juce::File() : packFolder.getChildFile (path);
        for (const auto& e : found)
            if (e.file == file && ! isIn (file))
            {
                const auto name = item.getProperty ("name", juce::var()).toString().trim();
                list.push_back ({ name.isNotEmpty() ? name : e.name, item.getProperty ("category", e.category).toString(),
                                  item.getProperty ("description", juce::var()).toString(), file });
            }
    }
    for (const auto& e : found)
        if (! isIn (e.file))
            list.push_back (e);

    // Each category's together, in the order they first come up.
    juce::StringArray categories;
    for (const auto& e : list)
        categories.addIfNotAlreadyThere (e.category);
    std::stable_sort (list.begin(), list.end(), [&categories] (const Entry& a, const Entry& b) { return categories.indexOf (a.category) < categories.indexOf (b.category); });
    return list;
}

std::vector<Section> sections()
{
    std::vector<Section> all;
    all.push_back ({ "Built in", builtIn(), {}, false });
    const auto yours = sounds::folder (sounds::Kind::wavetable);
    all.push_back ({ "Your wavetables", inFolder (yours), yours, false });

    auto packs = packs::folder().findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
    std::sort (packs.begin(), packs.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    for (const auto& pack : packs)
        if (! pack.getFileName().startsWithChar ('.'))
            if (auto tables = inPack (pack); ! tables.empty())
                all.push_back ({ pack.getFileName(), std::move (tables), pack, true });
    return all;
}

bool isWavetable (const sounds::Ptr& sound)
{
    return sound != nullptr && sound->audio != nullptr && waveLengthOf (sound) > 0;
}

std::shared_ptr<const Wavetable> from (const sounds::Ptr& sound)
{
    if (sound == nullptr || sound->audio == nullptr)
        return nullptr;
    return shared ("file/" + sound->id, [&sound]
    {
        const auto waves = wavesIn (sound);
        return Wavetable::make (waves.data(), (int) (waves.size() / waveSize));
    });
}

std::shared_ptr<const Wavetable> fromLists (const juce::var& lists)
{
    const auto* outer = lists.getArray();
    if (outer == nullptr || outer->isEmpty())
        return nullptr;
    const juce::Array<juce::var> one { lists };
    const auto& all = outer->getReference (0).isArray() ? *outer : one;

    const int count = juce::jmin (all.size(), Wavetable::maxWaves);
    std::vector<float> waves ((size_t) count * waveSize);
    for (int w = 0; w < count; ++w)
    {
        const auto* points = all.getReference (w).getArray();
        if (points == nullptr || points->isEmpty())
            return nullptr;
        const int n = points->size();
        for (int i = 0; i < waveSize; ++i)
        {
            const double pos = (double) i * n / waveSize;
            const int a = (int) pos;
            const double va = (double) points->getReference (a % n), vb = (double) points->getReference ((a + 1) % n);
            waves[(size_t) w * waveSize + (size_t) i] = (float) juce::jlimit (-1000.0, 1000.0, va + (vb - va) * (pos - a)); // make() brings it all down to full scale
        }
    }
    return Wavetable::make (waves.data(), count);
}

juce::MemoryBlock toWav (const float* waves, int numWaves)
{
    const juce::String clm = "<!>" + juce::String (waveSize) + " 10000000 wavetable (Gallium)  "; // an even number of letters
    const int samples = numWaves * waveSize, clmSize = (int) clm.getNumBytesAsUTF8() & ~1;

    juce::MemoryOutputStream out;
    out.write ("RIFF", 4);
    out.writeInt (4 + 8 + 16 + 8 + 4 + 8 + clmSize + 8 + samples * 4);
    out.write ("WAVEfmt ", 8);
    out.writeInt (16);
    out.writeShort (3); // floating point
    out.writeShort (1);
    out.writeInt (44100);
    out.writeInt (44100 * 4);
    out.writeShort (4);
    out.writeShort (32);
    out.write ("fact", 4);
    out.writeInt (4);
    out.writeInt (samples);
    out.write ("clm ", 4);
    out.writeInt (clmSize);
    out.write (clm.toRawUTF8(), (size_t) clmSize);
    out.write ("data", 4);
    out.writeInt (samples * 4);
    for (int i = 0; i < samples; ++i)
        out.writeFloat (waves[i]);
    return out.getMemoryBlock();
}

void stretchCycle (const float* cycle, int size, float* wave)
{
    if (size == waveSize)
    {
        std::copy (cycle, cycle + size, wave);
        return;
    }

    // By its harmonics, so nothing's added and only what won't fit goes.
    using Complex = juce::dsp::Complex<float>;
    std::vector<Complex> harmonics ((size_t) waveSize), out ((size_t) waveSize);
    const int top = juce::jmin (size - 1, waveSize - 1) / 2;
    if (juce::isPowerOfTwo (size) && size >= 16)
    {
        std::vector<Complex> in ((size_t) size), all ((size_t) size);
        for (int i = 0; i < size; ++i)
            in[(size_t) i] = cycle[i];
        juce::dsp::FFT (juce::roundToInt (std::log2 (size))).perform (in.data(), all.data(), false);
        for (int h = 0; h <= top; ++h)
            harmonics[(size_t) h] = all[(size_t) h];
    }
    else
        for (int h = 0; h <= top; ++h)
        {
            std::complex<double> sum;
            for (int i = 0; i < size; ++i)
                sum += (double) cycle[i] * std::polar (1.0, -twoPi * (double) ((juce::int64) h * i % size) / size);
            harmonics[(size_t) h] = Complex ((float) sum.real(), (float) sum.imag());
        }

    const float scale = (float) waveSize / (float) size;
    harmonics[0] *= scale;
    for (int h = 1; h <= top; ++h)
    {
        harmonics[(size_t) h] *= scale;
        harmonics[(size_t) (waveSize - h)] = std::conj (harmonics[(size_t) h]);
    }
    juce::dsp::FFT (11).perform (harmonics.data(), out.data(), true);
    for (int i = 0; i < waveSize; ++i)
        wave[i] = out[(size_t) i].real();
}

} // namespace gallium::wavetables
