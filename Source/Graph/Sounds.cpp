#include "Sounds.h"
#include "NodeTypes.h"
#include "PackLibrary.h"
#include "Recordings.h"
#include "SampleLibrary.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>

namespace gallium::sounds
{

using recordings::isId;

struct Sound::Data
{
    std::mutex lock;
    juce::MemoryBlock contents; // one of these two; neither if it's too big
    juce::MemoryBlock text;     // (in base64)
    juce::int64 loopEnd = 0;    // where the first loop in the file ends, if it has any
    std::shared_ptr<const Audio> recording;
};

Sound::Sound() : data (std::make_unique<Data>()) {}
Sound::~Sound() = default;

namespace
{
    const juce::StringArray types { ".wav", ".aif", ".aiff", ".flac", ".ogg", ".mp3", ".m4a", ".wma" };

    juce::String folderName (Kind kind) { return kind == Kind::wavetable ? "Wavetables" : "Sounds"; }

    //==========================================================================
    // JUCE's Base64 goes through a stream a letter at a time. These are for whole samples.
    constexpr char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    juce::MemoryBlock toBase64 (const juce::MemoryBlock& data)
    {
        juce::MemoryBlock text ((data.getSize() + 2) / 3 * 4);
        const auto* in = static_cast<const juce::uint8*> (data.getData());
        auto* out = static_cast<char*> (text.getData());
        auto left = data.getSize();
        for (; left >= 3; left -= 3, in += 3, out += 4)
        {
            const auto n = (juce::uint32) (in[0] << 16 | in[1] << 8 | in[2]);
            out[0] = letters[n >> 18];
            out[1] = letters[(n >> 12) & 63];
            out[2] = letters[(n >> 6) & 63];
            out[3] = letters[n & 63];
        }
        if (left > 0)
        {
            const auto n = (juce::uint32) (in[0] << 16 | (left > 1 ? in[1] << 8 : 0));
            out[0] = letters[n >> 18];
            out[1] = letters[(n >> 12) & 63];
            out[2] = left > 1 ? letters[(n >> 6) & 63] : '=';
            out[3] = '=';
        }
        return text;
    }

    bool fromBase64 (const char* text, size_t length, juce::MemoryBlock& data)
    {
        static const auto values = []
        {
            std::array<int, 256> v;
            v.fill (-1);
            for (int i = 0; i < 64; ++i)
                v[(size_t) (juce::uint8) letters[i]] = i;
            return v;
        }();
        const auto valueOf = [&text] (int i) { return values[(size_t) (juce::uint8) text[i]]; };

        while (length > 0 && text[length - 1] == '=')
            --length;
        if (length % 4 == 1)
            return false;
        data.setSize (length / 4 * 3 + (length % 4 == 0 ? 0 : length % 4 - 1));
        auto* out = static_cast<juce::uint8*> (data.getData());
        for (; length >= 4; length -= 4, text += 4, out += 3)
        {
            const int n = valueOf (0) << 18 | valueOf (1) << 12 | valueOf (2) << 6 | valueOf (3);
            if (n < 0)
                return false; // one of them was -1
            out[0] = (juce::uint8) (n >> 16);
            out[1] = (juce::uint8) (n >> 8);
            out[2] = (juce::uint8) n;
        }
        if (length > 0)
        {
            const int n = valueOf (0) << 18 | valueOf (1) << 12 | (length == 3 ? valueOf (2) << 6 : 0);
            if (n < 0)
                return false;
            out[0] = (juce::uint8) (n >> 16);
            if (length == 3)
                out[1] = (juce::uint8) (n >> 8);
        }
        return true;
    }

    //==========================================================================
    /** What was in a file when we last read it. */
    struct Stamp
    {
        juce::int64 size = -1, modified = 0;
        juce::String id;

        static Stamp of (const juce::File& file) { return { file.getSize(), file.getLastModificationTime().toMilliseconds(), {} }; }
        bool isStill (const juce::File& file) const
        {
            const auto now = of (file);
            return file.existsAsFile() && now.size == size && now.modified == modified;
        }
    };

    struct Shelf
    {
        std::mutex lock;
        std::map<juce::String, std::weak_ptr<const Sound>> sounds;
        std::map<juce::String, Stamp> files;          // by full path
        std::map<juce::String, juce::String> changed; // the id of a file that has another now, and that
    };

    Shelf& shelf()
    {
        static Shelf s;
        return s;
    }

    Ptr onShelf (const juce::String& id)
    {
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        const auto it = s.sounds.find (id);
        return it != s.sounds.end() ? it->second.lock() : nullptr;
    }

    Ptr put (const std::shared_ptr<const Sound>& sound)
    {
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        for (auto it = s.sounds.begin(); it != s.sounds.end();)
            it = it->second.expired() ? s.sounds.erase (it) : std::next (it);

        auto& place = s.sounds[sound->id];
        if (auto already = place.lock())
            return already; // another thread was reading it too
        place = sound;
        return sound;
    }

    void remember (const juce::File& file, Stamp stamp, const juce::String& id)
    {
        stamp.id = id;
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        s.files[file.getFullPathName()] = stamp;
    }

    //==========================================================================
    void registerFormats (juce::AudioFormatManager& formats, juce::InputStream& in)
    {
       #if JUCE_USE_MP3AUDIOFORMAT
        // JUCE's own MP3 reader, which only Linux needs, makes noise of all
        // sorts of files that aren't MP3s. These start like one.
        juce::uint8 start[3] {};
        const bool wasRead = in.read (start, 3) == 3;
        in.setPosition (0);
        if (wasRead && (std::memcmp (start, "ID3", 3) == 0 || (start[0] == 0xff && (start[1] & 0xe0) == 0xe0 && (start[1] & 0x06) != 0)))
        {
            formats.registerFormat (new juce::MP3AudioFormat(), true);
            return;
        }
        formats.registerFormat (new juce::WavAudioFormat(), true);
        formats.registerFormat (new juce::AiffAudioFormat(), false);
        formats.registerFormat (new juce::FlacAudioFormat(), false);
        formats.registerFormat (new juce::OggVorbisAudioFormat(), false);
       #else
        juce::ignoreUnused (in);
        formats.registerBasicFormats();
       #endif
    }

    /** What's in a file, for whoever works out what it holds. JUCE goes round
        and round a damaged one whose parts say they're longer than it is, so
        after reading many times what there is, that's the end of it. */
    class PatientStream : public juce::InputStream
    {
    public:
        explicit PatientStream (std::unique_ptr<juce::InputStream> streamToRead) : in (std::move (streamToRead)), left (in->getTotalLength() * 16 + (1 << 24)) {}

        void sayItsReadable() { left = std::numeric_limits<juce::int64>::max(); }

        juce::int64 getTotalLength() override { return in->getTotalLength(); }
        juce::int64 getPosition() override    { return left > 0 ? in->getPosition() : in->getTotalLength(); }
        bool isExhausted() override           { return left <= 0 || in->isExhausted(); }

        bool setPosition (juce::int64 to) override
        {
            --left;
            return left > 0 && in->setPosition (to);
        }

        int read (void* to, int most) override
        {
            if (left <= 0)
                return 0;
            const int n = in->read (to, most);
            left -= juce::jmax (1, n);
            return n;
        }

    private:
        std::unique_ptr<juce::InputStream> in;
        std::atomic<juce::int64> left; // Windows reads from threads of its own
    };

    void decode (Sound& sound, std::unique_ptr<juce::InputStream> file)
    {
        auto in = std::make_unique<PatientStream> (std::move (file));
        auto* stream = in.get();
        juce::AudioFormatManager formats;
        registerFormats (formats, *in);

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::move (in)));
        if (reader == nullptr)
            return;
        stream->sayItsReadable();
        if (reader->metadataValues.getValue ("NumSampleLoops", "0").getIntValue() > 0)
            sound.data->loopEnd = reader->metadataValues.getValue ("Loop0End", "-1").getLargeIntValue() + 1;
        sound.audio = samples::decode (std::move (reader));
    }

    /** The id of what's in a file now, read afresh; empty if it can't be. */
    juce::String idInside (const juce::File& file)
    {
        if (! file.existsAsFile())
            return {};
        const auto stamp = Stamp::of (file);
        juce::FileInputStream in (file);
        if (in.failedToOpen())
            return {};

        juce::HeapBlock<char> part (1 << 20);
        recordings::IdMaker maker;
        for (juce::int64 left = stamp.size; left > 0;)
        {
            const int n = in.read (part, (int) juce::jmin (left, (juce::int64) (1 << 20)));
            if (n <= 0)
                return {};
            maker.add (part, (size_t) n);
            left -= n;
        }
        const auto id = maker.getId();
        remember (file, stamp, id);
        return id;
    }

    //==========================================================================
    std::mutex folderLock;
    std::map<Kind, juce::File> chosenFolders;
    std::map<Kind, std::vector<juce::File>> earlierFolders;

    juce::String relativePath (const juce::File& file, const juce::File& dir)
    {
        return file.getRelativePathFrom (dir).replaceCharacter ('\\', '/');
    }

    /** Whether it's a full path: here, or on the computer it's from ("D:\Drums\kick.wav"). */
    bool isFullPath (const juce::String& name)
    {
        return juce::File::isAbsolutePath (name) || name.startsWithChar ('/') || name.startsWithChar ('\\')
            || (name.length() > 2 && name[1] == ':' && (name[2] == '\\' || name[2] == '/'));
    }

    juce::String fileNameIn (const juce::String& path)
    {
        return path.substring (juce::jmax (path.lastIndexOfChar ('/'), path.lastIndexOfChar ('\\')) + 1);
    }

    /** `name` as a path inside some folder, or empty if it isn't one (someone else may have written it). */
    juce::String safePath (const juce::String& name)
    {
        if (name.isEmpty() || isFullPath (name))
            return {};
        const auto path = name.replaceCharacter ('\\', '/');
        for (const auto& part : juce::StringArray::fromTokens (path, "/", ""))
            if (part.trim().isEmpty() || part == "." || part == "..")
                return {};
        return path;
    }

    /** A file in `dir`, whatever its capitals: a patch made on Windows or a Mac may not have them right. */
    juce::File childOf (const juce::File& dir, const juce::String& path)
    {
        if (const auto file = dir.getChildFile (path); file.existsAsFile())
            return file;

        auto at = dir;
        const auto parts = juce::StringArray::fromTokens (path, "/", "");
        for (int i = 0; i < parts.size(); ++i)
        {
            const bool last = i == parts.size() - 1;
            auto next = at.getChildFile (parts[i]);
            if (last ? ! next.existsAsFile() : ! next.isDirectory())
            {
                next = juce::File();
                for (const auto& entry : juce::RangedDirectoryIterator (at, false, "*", last ? juce::File::findFiles : juce::File::findDirectories))
                    if (entry.getFile().getFileName().equalsIgnoreCase (parts[i]))
                    {
                        next = entry.getFile();
                        break;
                    }
                if (next == juce::File())
                    return {};
            }
            at = next;
        }
        return at;
    }

    /** Where a patch's own sounds can be: beside it, or in a "Sounds" folder there. */
    std::vector<juce::File> placesBeside (Kind kind, const juce::File& patchFolder)
    {
        std::vector<juce::File> places;
        if (patchFolder == juce::File())
            return places;
        const auto add = [&] (const juce::File& dir)
        {
            places.push_back (dir);
            places.push_back (dir.getChildFile (folderName (kind)));
        };
        add (patchFolder);

        // In a pack, the pack's own folder too, wherever it is.
        std::vector<juce::File> above;
        const auto packs = packs::folder();
        for (auto dir = patchFolder.getParentDirectory(); above.size() < 6 && dir != dir.getParentDirectory(); dir = dir.getParentDirectory())
        {
            above.push_back (dir);
            if (dir.getChildFile ("pack.json").existsAsFile() || dir.getParentDirectory() == packs)
            {
                std::for_each (above.begin(), above.end(), add);
                break;
            }
        }

        // The folder that Save writes beside "Bass.json": "Bass/project.json", "Bass/graphs/lead.json".
        if (patchFolder.getChildFile ("project.json").existsAsFile())
            add (patchFolder.getParentDirectory());
        if (patchFolder.getFileName() == "graphs" && patchFolder.getSiblingFile ("project.json").existsAsFile())
            add (patchFolder.getParentDirectory().getParentDirectory());
        return places;
    }

    /** `name` made fit for a file on every system: "Drums/kick 10:30?.wav" to "Drums/kick 10-30-.wav". */
    juce::String legalPath (const juce::String& name)
    {
        static const juce::StringArray reserved { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                                  "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
        static const juce::String illegal { "<>:\"|?*" };

        juce::StringArray parts;
        for (const auto& part : juce::StringArray::fromTokens (isFullPath (name) ? fileNameIn (name) : name.replaceCharacter ('\\', '/'), "/", ""))
        {
            juce::String clean;
            for (auto c = part.getCharPointer(); ! c.isEmpty();)
            {
                const auto letter = c.getAndAdvance();
                clean += letter < 32 || letter == 127 || illegal.containsChar (letter) ? (juce::juce_wchar) '-' : letter;
            }
            clean = clean.trimCharactersAtEnd (". ").trimCharactersAtStart (". "); // which Windows would drop, and others hide
            if (clean.isEmpty())
                continue; // "..", say
            if (reserved.contains (clean.upToFirstOccurrenceOf (".", false, false), true))
                clean = "_" + clean;

            const auto type = clean.length() > 5 && clean.lastIndexOfChar ('.') > clean.length() - 6 ? clean.fromLastOccurrenceOf (".", true, false) : juce::String();
            auto stem = clean.dropLastCharacters (type.length());
            while (stem.getNumBytesAsUTF8() > 180) // most systems stop at 255 bytes
                stem = stem.dropLastCharacters (1).trimEnd();
            parts.add (stem + type);
        }
        return parts.isEmpty() ? "Sound" : parts.joinIntoString ("/");
    }

    /** Puts a sound where a patch in `patchFolder` will find it, unless it's
        there already, and returns the name it goes by. Never writes over
        anything. Empty if it can't. */
    juce::String store (Kind kind, const Ptr& sound, const juce::String& name, const juce::File& patchFolder)
    {
        const auto dir = folder (kind);
        const auto isIt = [&sound] (const juce::File& file) { return file.getSize() == sound->size && idInside (file) == sound->id; };

        // Where the patch says, beside it (a name nobody else's file has, that
        // is: what's in its own folder comes first).
        if (const auto file = locate (kind, name, patchFolder); file != juce::File() && ! isFullPath (name) && isIt (file))
            return name;

        const auto wanted = legalPath (name);
        const auto dot = wanted.lastIndexOfChar ('.');
        const auto stem = dot > 0 ? wanted.substring (0, dot) : wanted, type = dot > 0 ? wanted.substring (dot) : juce::String();
        for (int n = 1; n < 1000; ++n)
        {
            const auto candidate = n == 1 ? wanted : stem + " " + juce::String (n) + type;
            if (const auto file = locate (kind, candidate, patchFolder); file != juce::File())
            {
                if (isIt (file))
                    return candidate;
                continue;
            }

            const auto target = dir.getChildFile (candidate);
            if (target.exists())
                continue; // a folder with a file's name
            if (target.getParentDirectory().createDirectory().failed())
                return {};

            const auto in = sound->read();
            if (in == nullptr)
                return {};
            juce::TemporaryFile temp (target, juce::TemporaryFile::useHiddenFile);
            {
                juce::FileOutputStream out (temp.getFile());
                if (out.failedToOpen() || out.writeFromInputStream (*in, -1) != sound->size || (out.flush(), out.getStatus().failed()))
                    return {};
            }
            if (idInside (temp.getFile()) != sound->id)
                return {};
            if (target.exists())
                continue; // somebody else was quicker
            if (! temp.getFile().moveFileTo (target))
                return {};
            remember (target, Stamp::of (target), sound->id);
            return candidate;
        }
        return {};
    }

    //==========================================================================
    /** Which of a node's properties name a sound. */
    struct Keys
    {
        NodeType node;
        Kind kind;
        juce::String own, inPack, recording;

        /** A table's name without a type is a built-in one. */
        bool isFile (const juce::String& name) const { return kind != Kind::wavetable || name.containsChar ('.'); }
    };

    const std::vector<Keys>& keys()
    {
        static const std::vector<Keys> all { { NodeType::sampler, Kind::sound, "file", "packsample", "recording" },
                                             { NodeType::oscillator, Kind::wavetable, "table", "packtable", {} } };
        return all;
    }

    /** One that does, in some patch. */
    struct Place
    {
        const Keys* keys;
        juce::DynamicObject::Ptr properties;
        juce::Identifier key;
        bool inPack = false, isRecording = false;

        juce::String getText() const { return properties->getProperty (key).toString(); }
        void setText (const juce::String& text) const { properties->setProperty (key, text); }

        Reference get() const { return Reference::fromString (getText(), inPack); }
        void set (const Reference& r)
        {
            if (r.inPack != inPack && ! isRecording)
            {
                properties->removeProperty (key);
                key = r.inPack ? keys->inPack : keys->own;
                inPack = r.inPack;
            }
            setText (r.toString());
        }

        /** One of the recordings held in the patch itself, by its id alone. */
        bool isInside() const { return isRecording && isId (getText()); }
    };

    void findPlaces (const juce::var& v, std::vector<Place>& found)
    {
        if (const auto* items = v.getArray())
        {
            for (const auto& item : *items)
                findPlaces (item, found);
            return;
        }

        const auto* object = v.getDynamicObject();
        if (object == nullptr)
            return;

        const auto type = object->getProperty ("type");
        const auto properties = object->getProperty ("properties");
        if (type.isString() && properties.isObject())
        {
            const auto node = nodeTypeFromIdentifier (type.toString());
            for (const auto& k : keys())
                if (node == k.node)
                    for (const auto& p : properties.getDynamicObject()->getProperties())
                    {
                        const auto name = p.name.toString().toLowerCase().removeCharacters (" _-");
                        const bool inPack = name == k.inPack, isRecording = name == k.recording;
                        if ((inPack || isRecording || name == k.own) && p.value.isString() && k.isFile (p.value.toString()))
                            found.push_back ({ &k, properties.getDynamicObject(), p.name, inPack, isRecording });
                    }
            return;
        }

        for (const auto& p : object->getProperties())
            if (p.value.isArray() || p.value.isObject())
                findPlaces (p.value, found);
    }

    std::vector<Place> placesIn (const juce::var& patch)
    {
        std::vector<Place> found;
        findPlaces (patch, found);
        return found;
    }

    /** Adds a sound to the files that go with a patch, unless it's there already, and returns the name it goes by. */
    juce::String addTo (Files& files, Kind kind, const Ptr& sound, const juce::String& name, const juce::File& packFolder)
    {
        const auto wanted = legalPath (name);
        const auto dot = wanted.lastIndexOfChar ('.');
        const auto stem = dot > 0 ? wanted.substring (0, dot) : wanted, type = dot > 0 ? wanted.substring (dot) : juce::String();
        for (int n = 1;; ++n)
        {
            const auto candidate = n == 1 ? wanted : stem + " " + juce::String (n) + type;
            const auto path = folderName (kind) + "/" + candidate;
            const auto same = std::find_if (files.begin(), files.end(), [&path] (const auto& f) { return f.first.equalsIgnoreCase (path); });
            if (same != files.end() ? same->second->id != sound->id : packFolder != juce::File() && packFolder.getChildFile (path).exists())
                continue;
            files.emplace (path, sound);
            return candidate;
        }
    }

    juce::String recordingNameFor (const juce::String& patchName)
    {
        const auto name = legalPath (patchName.replaceCharacter ('/', '-').replaceCharacter ('\\', '-'));
        return (patchName.trim().isEmpty() ? juce::String ("Gallium") : name) + " recording.wav";
    }
}

//==============================================================================
std::unique_ptr<juce::InputStream> Sound::read() const
{
    if (tooBig)
    {
        const auto file = fileOf (id);
        auto in = std::make_unique<juce::FileInputStream> (file);
        if (file == juce::File() || in->failedToOpen())
            return nullptr;
        return in;
    }

    const std::lock_guard<std::mutex> guard (data->lock);
    if (data->text.isEmpty())
        return std::make_unique<juce::MemoryInputStream> (data->contents, true);
    juce::MemoryBlock contents;
    fromBase64 (static_cast<const char*> (data->text.getData()), data->text.getSize(), contents);
    return std::make_unique<juce::MemoryInputStream> (std::move (contents));
}

void Sound::writeAsText (juce::OutputStream& out) const
{
    const std::lock_guard<std::mutex> guard (data->lock);
    if (data->text.isEmpty())
    {
        data->text = toBase64 (data->contents);
        data->contents.reset();
    }
    out.write (data->text.getData(), data->text.getSize());
}

Ptr fromContents (juce::MemoryBlock&& contents)
{
    const auto id = recordings::idFor (contents.getData(), contents.getSize());
    if (auto already = onShelf (id))
        return already;

    auto sound = std::make_shared<Sound>();
    sound->id = id;
    sound->size = (juce::int64) contents.getSize();
    sound->data->contents = std::move (contents);
    decode (*sound, std::make_unique<juce::MemoryInputStream> (sound->data->contents, false));
    return put (sound);
}

Ptr open (const juce::File& file)
{
    if (! file.existsAsFile())
        return nullptr;

    const auto stamp = Stamp::of (file); // first, so that a change while it's read counts as one
    if (stamp.size > maxKept)
    {
        const auto id = idInside (file);
        if (id.isEmpty())
            return nullptr;
        if (auto already = onShelf (id))
            return already;

        auto sound = std::make_shared<Sound>();
        sound->id = id;
        sound->size = stamp.size;
        sound->tooBig = true;
        if (auto in = std::make_unique<juce::FileInputStream> (file); in->openedOk())
            decode (*sound, std::move (in));
        return put (sound);
    }

    juce::FileInputStream in (file);
    juce::MemoryBlock contents ((size_t) stamp.size);
    if (in.failedToOpen() || in.read (contents.getData(), (int) stamp.size) != (int) stamp.size)
        return nullptr;
    auto sound = fromContents (std::move (contents));
    remember (file, stamp, sound->id);
    return sound;
}

juce::File fileOf (const juce::String& id)
{
    std::vector<std::pair<juce::File, Stamp>> known;
    {
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        for (const auto& [path, stamp] : s.files)
            if (stamp.id == id)
                known.emplace_back (juce::File (path), stamp);
    }

    juce::File found;
    for (const auto& [file, stamp] : known)
        if (stamp.isStill (file))
        {
            if (file.isAChildOf (folder (Kind::sound)) || file.isAChildOf (folder (Kind::wavetable)))
                return file; // the one that's there to stay
            if (found == juce::File())
                found = file;
        }
    return found;
}

Ptr find (const juce::String& id)
{
    auto wanted = id;
    for (int i = 0; i < 8 && wanted.isNotEmpty(); ++i)
    {
        if (auto sound = onShelf (wanted))
            return sound;
        if (const auto file = fileOf (wanted); file != juce::File())
            if (auto sound = open (file); sound != nullptr && sound->id == wanted)
                return sound;

        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        const auto it = s.changed.find (wanted);
        wanted = it != s.changed.end() ? it->second : juce::String();
    }
    return nullptr;
}

std::shared_ptr<const Audio> audioOf (const Ptr& sound)
{
    return sound != nullptr && sound->audio != nullptr ? std::shared_ptr<const Audio> (sound, sound->audio.get()) : nullptr;
}

std::shared_ptr<const Audio> recordingOf (const Ptr& sound)
{
    if (sound == nullptr || sound->audio == nullptr)
        return nullptr;

    const std::lock_guard<std::mutex> guard (sound->data->lock);
    if (sound->data->recording == nullptr)
    {
        auto recording = std::make_shared<Audio> (*sound->audio);
        recording->recording = true;
        // Its loop ends where the recording does; what's left is what came after it.
        const auto after = recording->numFrames - sound->data->loopEnd;
        if (sound->data->loopEnd > 0 && after > 0 && after < recording->sampleRate)
        {
            recording->afterEnd = (int) after;
            recording->numFrames -= (int) after;
        }
        sound->data->recording = recording;
    }
    return { sound, sound->data->recording.get() };
}

//==============================================================================
juce::File defaultFolder (Kind kind)
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Gallium").getChildFile (folderName (kind));
}

juce::File folder (Kind kind)
{
    const std::lock_guard<std::mutex> guard (folderLock);
    const auto it = chosenFolders.find (kind);
    return it != chosenFolders.end() ? it->second : defaultFolder (kind);
}

void setFolder (Kind kind, const juce::File& newFolder, std::vector<juce::File> earlier)
{
    const std::lock_guard<std::mutex> guard (folderLock);
    earlierFolders[kind] = std::move (earlier);
    if (newFolder == juce::File())
        chosenFolders.erase (kind);
    else
        chosenFolders[kind] = newFolder;
}

void moved (const juce::File& from, const juce::File& to)
{
    std::vector<std::pair<juce::File, juce::String>> known;
    {
        auto& s = shelf();
        const std::lock_guard<std::mutex> guard (s.lock);
        for (const auto& [path, stamp] : s.files)
            if (const juce::File file (path); file.isAChildOf (from))
                known.emplace_back (to.getChildFile (file.getRelativePathFrom (from)), stamp.id);
    }
    for (const auto& [file, id] : known)
        if (file.existsAsFile())
            remember (file, Stamp::of (file), id);
}

juce::String filePatterns()
{
    juce::StringArray patterns;
    for (const auto& type : types)
        patterns.add ("*" + type);
    return patterns.joinIntoString (";");
}

juce::StringArray namesInFolder (Kind kind)
{
    return namesInFolder (folder (kind));
}

juce::StringArray namesInFolder (const juce::File& base)
{
    constexpr int most = 5000, deepest = 5;
    juce::StringArray names;
    const std::function<void (const juce::File&, int)> lookIn = [&] (const juce::File& dir, int depth)
    {
        const auto children = [&dir] (int what)
        {
            auto found = dir.findChildFiles (what | juce::File::ignoreHiddenFiles, false);
            std::sort (found.begin(), found.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
            return found;
        };
        if (depth < deepest)
            for (const auto& inside : children (juce::File::findDirectories))
                if (names.size() < most && ! inside.getFileName().startsWithChar ('.'))
                    lookIn (inside, depth + 1);
        for (const auto& file : children (juce::File::findFiles))
            if (names.size() < most && ! file.getFileName().startsWithChar ('.') && types.contains (file.getFileExtension(), true))
                names.add (relativePath (file, base));
    };
    lookIn (base, 0);
    return names;
}

juce::File locate (Kind kind, const juce::String& name, const juce::File& patchFolder)
{
    const bool full = isFullPath (name);
    if (full && juce::File::isAbsolutePath (name))
        if (const juce::File file (name); file.existsAsFile())
            return file;

    const auto path = safePath (full ? fileNameIn (name) : name);
    if (path.isEmpty())
        return {};
    for (const auto& dir : placesBeside (kind, patchFolder))
        if (const auto file = childOf (dir, path); file != juce::File())
            return file;
    if (full)
        return {};

    std::vector<juce::File> shared { folder (kind) };
    {
        const std::lock_guard<std::mutex> guard (folderLock);
        shared.insert (shared.end(), earlierFolders[kind].begin(), earlierFolders[kind].end());
    }
    shared.push_back (defaultFolder (kind));
    for (const auto& dir : shared)
        if (const auto file = childOf (dir, path); file != juce::File())
            return file;
    return {};
}

//==============================================================================
juce::String Reference::getFileName() const { return fileNameIn (name); }

Reference Reference::fromString (const juce::String& text, bool inPack)
{
    const int bar = text.lastIndexOfChar ('|');
    if (bar >= 0 && isId (text.substring (bar + 1)))
        return { text.substring (0, bar), text.substring (bar + 1), inPack };
    return { text, {}, inPack };
}

Reference referenceTo (Kind kind, const juce::File& file, const Ptr& sound)
{
    const auto id = sound != nullptr ? sound->id : juce::String();
    if (const auto inPack = packs::referenceTo (file); inPack.isNotEmpty())
        return { inPack, id, true };
    const auto dir = folder (kind);
    return { file.isAChildOf (dir) ? relativePath (file, dir) : file.getFileName(), id, false };
}

Ptr fetch (Kind kind, Reference& r, const juce::File& patchFolder)
{
    if (r.name.isEmpty())
        return nullptr;
    if (auto sound = find (r.id))
    {
        r.id = sound->id;
        return sound;
    }

    const auto file = r.inPack ? packs::fileFor (r.name) : locate (kind, r.name, patchFolder);
    const auto sound = open (file);
    if (sound == nullptr || (r.id.isNotEmpty() && sound->id != r.id))
        return nullptr; // nothing there, or some other sound with its name

    if (! r.inPack && isFullPath (r.name))
        r = referenceTo (kind, file, sound);
    r.id = sound->id;
    return sound;
}

bool isNewInFiles (const juce::String& file)
{
    return file.isNotEmpty() && ! isFullPath (file);
}

//==============================================================================
void resolve (juce::var& patch, const juce::File& patchFolder, std::vector<Held>& held, const Shown& shown)
{
    for (auto& place : placesIn (patch))
    {
        if (const auto meant = shown.find (place.getText()); meant != shown.end())
            place.setText (meant->second);
        if (place.isInside())
            continue;

        auto r = place.get();
        if (auto sound = fetch (place.keys->kind, r, patchFolder))
        {
            if (place.isRecording && r.inPack)
                r = { r.getFileName(), r.id, false };
            place.set (r);
            held.push_back (std::move (sound));
        }
    }
}

void prepareForFile (juce::var& patch, const juce::File& patchFolder, const juce::String& patchName, juce::StringArray& problems)
{
    std::map<juce::String, juce::String> done; // the text one had, and what it has now
    for (auto& place : placesIn (patch))
    {
        const auto text = place.getText();
        if (const auto before = done.find (text); before != done.end() && ! place.inPack)
        {
            place.setText (before->second);
            continue;
        }

        Ptr sound;
        auto r = place.get();
        if (place.isInside())
        {
            auto wav = recordings::toWav (text);
            if (wav.isEmpty())
                continue; // it came without it
            sound = fromContents (std::move (wav));
            r = { recordingNameFor (patchName), sound->id, false };
        }
        else
        {
            if (r.id.isEmpty())
                continue; // it couldn't be found: it stays as it was written
            sound = find (r.id);
            if (r.inPack && (sound == nullptr || idInside (packs::fileFor (r.name)) == r.id))
            {
                place.set ({ r.name, {}, true });
                continue;
            }
            if (r.inPack)
                r = { r.getFileName(), r.id, false }; // that pack has gone, or has another version of it
        }
        if (sound == nullptr)
        {
            place.set ({ r.name, {}, false });
            continue;
        }

        const auto name = store (place.keys->kind, sound, r.name, patchFolder);
        if (name.isNotEmpty())
        {
            place.set ({ name, {}, false });
            done[text] = name;
            continue;
        }

        // It can't go there, so it goes in the patch file itself.
        const auto cant = "\"" + r.getFileName() + "\" couldn't be copied to " + folder (place.keys->kind).getFullPathName();
        const auto check = juce::String (". Check that there's room, and that Gallium's allowed to save there. Then save again.");
        const auto where = fileOf (sound->id);
        if (place.isInside())
            problems.addIfNotAlreadyThere (cant + ", so it's inside the patch file instead" + check);
        else if (! sound->tooBig)
        {
            place.set (r);
            problems.addIfNotAlreadyThere (cant + ", so it's inside the patch file instead" + check);
        }
        else if (where != juce::File())
        {
            place.set ({ where.getFullPathName(), {}, false });
            problems.addIfNotAlreadyThere (cant + ", so this patch only plays while the file stays where it is, " + where.getFullPathName() + check);
        }
        else
        {
            place.set ({ r.name, {}, false });
            problems.addIfNotAlreadyThere ("\"" + r.getFileName() + "\" isn't where it was any more, and it's too big for Gallium to have kept a copy, so this patch is missing it.");
        }
    }
}

void prepareToShare (juce::var& patch, const juce::String& patchName, Files& files, juce::StringArray& missing)
{
    for (auto& place : placesIn (patch))
    {
        Ptr sound;
        auto r = place.get();
        if (place.isInside())
        {
            if (auto wav = recordings::toWav (place.getText()); ! wav.isEmpty())
                sound = fromContents (std::move (wav));
            r = { recordingNameFor (patchName), sound != nullptr ? sound->id : juce::String(), false };
        }
        else
            sound = fetch (place.keys->kind, r);

        if (sound == nullptr || (sound->tooBig && fileOf (sound->id) == juce::File()))
        {
            missing.addIfNotAlreadyThere (r.getFileName());
            place.set ({ r.inPack ? r.name : r.getFileName(), {}, r.inPack });
            continue;
        }

        place.set ({ addTo (files, place.keys->kind, sound, r.inPack ? r.getFileName() : r.name, {}), {}, false });
    }
}

bool prepareForPack (juce::var& patch, const juce::File& patchFolder, const juce::File& packFolder, Files& files, juce::StringArray& missing)
{
    bool changed = false;
    for (auto& place : placesIn (patch))
    {
        if (place.isInside())
            continue; // the patch file holds it
        auto r = place.get();
        const auto file = r.inPack ? packs::fileFor (r.name) : locate (place.keys->kind, r.name, patchFolder);
        if (file.isAChildOf (packFolder))
            continue; // it comes along anyway

        const auto sound = open (file);
        if (sound == nullptr)
        {
            missing.addIfNotAlreadyThere (r.getFileName());
            continue;
        }
        const auto before = place.getText();
        place.set ({ addTo (files, place.keys->kind, sound, r.inPack || isFullPath (r.name) ? r.getFileName() : r.name, packFolder), {}, false });
        changed = changed || place.getText() != before || r.inPack;
    }
    return changed;
}

std::vector<Held> keepBigOnes (const juce::File& patchFolder)
{
    std::vector<Held> held;
    for (const auto& file : patchFolder.findChildFiles (juce::File::findFiles, true))
        if (file.getSize() > maxKept)
            if (auto sound = open (file))
            {
                store (file.getParentDirectory().getFileName() == folderName (Kind::wavetable) ? Kind::wavetable : Kind::sound, sound, file.getFileName(), {});
                held.push_back (std::move (sound));
            }
    return held;
}

Shown makeReadable (juce::var& graph)
{
    Shown shown;
    for (auto& place : placesIn (graph))
    {
        const auto text = place.getText();
        const auto r = place.get();
        if (r.id.isEmpty())
            continue;

        auto name = r.name;
        const auto there = r.inPack ? packs::fileFor (r.name) : locate (place.keys->kind, r.name, {});
        if (idInside (there) != r.id)
        {
            const auto dir = folder (place.keys->kind);
            if (const auto file = r.inPack ? juce::File() : fileOf (r.id); file != juce::File())
                name = file.isAChildOf (dir) ? relativePath (file, dir) : file.getFullPathName();
            else if (there.existsAsFile())
                name = text; // that's some other sound
        }
        if (const auto before = shown.find (name); before != shown.end() && before->second != text)
            name = text; // two sounds with one name
        shown[name] = text;
        place.setText (name);
    }
    return shown;
}

//==============================================================================
juce::StringArray idsIn (const juce::String& text)
{
    juce::StringArray ids;
    const char* const start = text.toRawUTF8();
    const char* const end = start + std::strlen (start);
    for (auto* p = start; (p = static_cast<const char*> (std::memchr (p, '|', (size_t) (end - p)))) != nullptr; ++p)
        if (end - p > 17 && p[17] == '"' && std::all_of (p + 1, p + 17, [] (char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
            ids.addIfNotAlreadyThere (juce::String (p + 1, (size_t) 16));
    return ids;
}

std::vector<Held> holdOn (const juce::StringArray& ids)
{
    constexpr juce::int64 big = 10 * 1024 * 1024;
    std::vector<Held> held;
    for (const auto& id : ids)
        if (auto sound = onShelf (id))
            if (sound->size < big || fileOf (id) == juce::File())
                held.push_back (std::move (sound));
    return held;
}

void write (juce::OutputStream& out, const juce::String& projectText, Carry carry)
{
    // What a host can take from us at once is under 2 GB.
    constexpr juce::int64 most = 1 << 30;

    struct Item { juce::String id; Ptr sound; juce::File file; };
    std::vector<Item> items;
    juce::int64 size = 0;
    for (const auto& id : idsIn (projectText))
    {
        const auto sound = find (id);
        const bool keep = sound != nullptr && ! sound->tooBig;
        const bool fits = keep && size + sound->size / 3 * 4 < most;
        const auto file = carry == Carry::whatsNeeded || ! fits ? fileOf (sound != nullptr ? sound->id : id) : juce::File();

        if (file != juce::File())
            items.push_back ({ id, nullptr, file });
        else if (keep)
            items.push_back ({ id, sound, {} });
        if (keep && file == juce::File())
            size += sound->size / 3 * 4;
    }

    const int end = projectText.lastIndexOfChar ('}');
    if (items.empty() || end < 0)
    {
        out << projectText;
        return;
    }

    if (auto* memory = dynamic_cast<juce::MemoryOutputStream*> (&out))
        memory->preallocate ((size_t) memory->getPosition() + projectText.getNumBytesAsUTF8() + (size_t) size + items.size() * 1200);

    // takeFrom() reads this back, just as it's written here.
    const auto rest = projectText.substring (0, end).trimEnd();
    out << rest << (rest.endsWithChar ('{') ? "" : ",") << "\n  \"sounds\": {";
    for (size_t i = 0; i < items.size(); ++i)
    {
        out << (i == 0 ? "" : ",") << "\n    \"" << items[i].id << "\": { ";
        if (items[i].sound == nullptr)
            out << "\"path\": " << juce::JSON::toString (items[i].file.getFullPathName());
        else
        {
            out << "\"data\": \"";
            items[i].sound->writeAsText (out);
            out << "\"";
        }
        out << " }";
    }
    out << "\n  }\n}";
}

juce::String addTo (const juce::String& projectText, Carry carry)
{
    if (idsIn (projectText).isEmpty())
        return projectText;
    juce::MemoryOutputStream text;
    write (text, projectText, carry);
    return text.toUTF8();
}

namespace
{
    /** One of those that write() wrote: its data, in base64, or where its file is. */
    void read (const juce::String& id, const char* text, size_t length, const juce::String& path, std::vector<Held>& held)
    {
        auto sound = onShelf (id);
        if (sound == nullptr && length > 0)
        {
            juce::MemoryBlock contents;
            if (fromBase64 (text, length, contents))
                sound = fromContents (std::move (contents));
        }
        else if (sound == nullptr && juce::File::isAbsolutePath (path))
        {
            sound = open (juce::File (path));
            if (sound != nullptr && sound->id != id)
            {
                // It's been changed since. It's the file they picked, still.
                auto& s = shelf();
                const std::lock_guard<std::mutex> guard (s.lock);
                s.changed[id] = sound->id;
            }
        }
        if (sound != nullptr)
            held.push_back (std::move (sound));
    }
}

std::vector<Held> fromVar (const juce::var& saved)
{
    std::vector<Held> held;
    if (const auto* all = saved.getDynamicObject())
        for (const auto& p : all->getProperties())
            if (isId (p.name.toString()))
            {
                const auto text = p.value.getProperty ("data", {}).toString();
                read (p.name.toString(), text.toRawUTF8(), text.getNumBytesAsUTF8(), p.value.getProperty ("path", {}).toString(), held);
            }
    return held;
}

juce::String takeFrom (const char* text, size_t size, std::vector<Held>& held)
{
    const char* const end = text + size;
    const auto starts = [end] (const char*& at, const char* with)
    {
        const auto length = std::strlen (with);
        if ((size_t) (end - at) < length || std::memcmp (at, with, length) != 0)
            return false;
        at += length;
        return true;
    };

    // A line break is never part of a text in JSON, so this is really where it starts.
    constexpr char start[] = "\n  \"sounds\": {";
    const auto* const section = std::search (text, end, start, start + std::strlen (start));

    struct Item { juce::String id, path; const char* data = nullptr; size_t length = 0; };
    std::vector<Item> items;
    const auto* at = section;
    bool whole = starts (at, start);
    while (whole)
    {
        Item item;
        whole = starts (at, "\n    \"") && end - at > 20;
        if (! whole)
            break;
        item.id = juce::String::fromUTF8 (at, 16);
        at += 16;
        if (! isId (item.id) || ! starts (at, "\": { "))
            whole = false;
        else if (starts (at, "\"data\": \""))
        {
            item.data = at;
            at = std::find (at, end, '"');
            item.length = (size_t) (at - item.data);
            whole = starts (at, "\" }");
        }
        else if (starts (at, "\"path\": "))
        {
            const auto* const line = std::find (at, end, '\n');
            const auto rest = juce::String::fromUTF8 (at, (int) (line - at));
            item.path = juce::JSON::fromString (rest.upToLastOccurrenceOf ("\"", true, false)).toString();
            at = line - (rest.endsWithChar (',') ? 1 : 0);
            whole = rest.trimCharactersAtEnd (",").endsWith (" }");
        }
        else
            whole = false;

        items.push_back (std::move (item));
        if (whole && ! starts (at, ","))
        {
            whole = starts (at, "\n  }\n}");
            break;
        }
    }
    if (! whole) // it isn't there, or somebody else wrote it
        return juce::String::fromUTF8 (text, (int) size);

    for (const auto& item : items)
        read (item.id, item.data, item.length, item.path, held);
    const auto before = juce::String::fromUTF8 (text, (int) (section - text));
    return (before.endsWithChar (',') ? before.dropLastCharacters (1) : before) + "\n}" + juce::String::fromUTF8 (at, (int) (end - at));
}

} // namespace gallium::sounds
