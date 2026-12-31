#include "HeardLately.h"
#include "Graph/Recordings.h"

#include <algorithm>
#include <cmath>

namespace gallium
{

namespace
{
    constexpr float quietest = 1.0e-4f;   // -80 dB: silence, for leaving out
    constexpr float quiet = 1.0e-3f;      // -60 dB: a note has died away
    constexpr double togetherSeconds = 0.03; // keys this close are a chord

    juce::Range<float> both (juce::Range<float> a, juce::Range<float> b)
    {
        return { juce::jmin (a.getStart(), b.getStart()), juce::jmax (a.getEnd(), b.getEnd()) };
    }

    float size (juce::Range<float> r) { return juce::jmax (-r.getStart(), r.getEnd()); }
}

//==============================================================================
/** The temporary file: a slot for each chunk, the left side and then the right. */
class HeardLately::Scratch
{
public:
    static std::shared_ptr<Scratch> create()
    {
        if (folder().createDirectory().failed())
            return nullptr;
        auto s = std::shared_ptr<Scratch> (new Scratch (folder().getChildFile ("heard-" + juce::Uuid().toString() + ".tmp")));
        if (! s->out->openedOk() || ! s->in->openedOk())
            return nullptr;
       #if ! JUCE_WINDOWS
        s->file.deleteFile(); // it's there for as long as it's open, and gone even after a crash
       #endif
        return s;
    }

    /** Deletes what a crash left behind (on Windows; see create()). One that's in use can't be. */
    static void tidyUp()
    {
        for (const auto& old : folder().findChildFiles (juce::File::findFiles, false, "heard-*.tmp"))
            old.deleteFile();
    }

    ~Scratch()
    {
        in = nullptr;
        out = nullptr;
        file.deleteFile();
    }

    /** The slot it went into, or -1: there's no room. */
    int add (const juce::AudioBuffer<float>& chunk)
    {
        const std::lock_guard<std::mutex> guard (lock);
        int slot = numSlots;
        if (! freeSlots.empty())
        {
            slot = freeSlots.back();
        }
        else if (numSlots % 64 == 0 && file.getBytesFreeOnVolume() < (juce::int64) 2 << 30) // leave the last two gigabytes alone
        {
            return -1;
        }

        if (! out->setPosition (slot * slotBytes))
            return -1;
        for (int side = 0; side < 2; ++side) // (as much at once goes straight to the file: flush() would wait for the disk)
            if (! out->write (chunk.getReadPointer (side), sideBytes))
                return -1;

        if (slot == numSlots)
            ++numSlots;
        else
            freeSlots.pop_back();
        return slot;
    }

    bool read (int slot, int side, int from, int numFrames, float* dest)
    {
        const std::lock_guard<std::mutex> guard (lock);
        const auto bytes = numFrames * (int) sizeof (float);
        return in->setPosition (slot * slotBytes + side * sideBytes + from * (juce::int64) sizeof (float)) && in->read (dest, bytes) == bytes;
    }

    void free (int slot)
    {
        const std::lock_guard<std::mutex> guard (lock);
        freeSlots.push_back (slot);
    }

    juce::int64 getSize()
    {
        const std::lock_guard<std::mutex> guard (lock);
        return numSlots * slotBytes;
    }

private:
    static juce::File folder() { return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Gallium"); }

    explicit Scratch (const juce::File& f)
        : file (f), out (std::make_unique<juce::FileOutputStream> (f)), in (std::make_unique<juce::FileInputStream> (f)) {}

    static constexpr juce::int64 sideBytes = chunkFrames * (juce::int64) sizeof (float), slotBytes = 2 * sideBytes;

    const juce::File file;
    std::unique_ptr<juce::FileOutputStream> out;
    std::unique_ptr<juce::FileInputStream> in;
    std::mutex lock;
    std::vector<int> freeSlots;
    int numSlots = 0;
};

/** About a second of it. */
struct HeardLately::Chunk
{
    juce::int64 start = 0;  // in frames kept since the beginning
    int numFrames = 0;
    juce::int64 heardAt = 0;
    std::vector<juce::Range<float>> peaks; // one for every peakFrames

    juce::AudioBuffer<float> audio;        // here,
    std::shared_ptr<Scratch> file;         // or here
    int slot = -1;

    Chunk() = default;
    Chunk (const Chunk& other) // only of one that's in memory
        : start (other.start), numFrames (other.numFrames), heardAt (other.heardAt), peaks (other.peaks), audio (other.audio) {}
    Chunk& operator= (const Chunk&) = delete;

    ~Chunk()
    {
        if (file != nullptr)
            file->free (slot);
    }

    bool read (int side, int from, int count, float* dest) const
    {
        if (file != nullptr)
            return file->read (slot, side, from, count, dest);
        juce::FloatVectorOperations::copy (dest, audio.getReadPointer (side, from), count);
        return true;
    }
};

//==============================================================================
HeardLately::~HeardLately()
{
    if (worker.has_value())
        (*worker)->removeTimeSliceClient (this);
}

void HeardLately::prepare (double newSampleRate)
{
    const std::lock_guard<std::mutex> guard (lock);
    if (juce::approximatelyEqual (sampleRate, newSampleRate))
        return;
    sampleRate = newSampleRate;
    if (wanted)
        openFifo();
}

void HeardLately::startListening()
{
    {
        const std::lock_guard<std::mutex> guard (lock);
        if (std::exchange (wanted, true))
            return;
        if (sampleRate > 0.0)
            openFifo();
    }
    worker.emplace();
    (*worker)->addTimeSliceClient (this);
}

void HeardLately::openFifo()
{
    // What's there is from another sample rate, if there is anything.
    live = nullptr;
    chunks.clear();
    filling = nullptr;
    notes.clear();
    waiting.clear();
    breaks.clear();
    kept = quietFor = 0;
    silent = true;
    beforeFrames = 0;

    fifo = std::make_unique<Fifo> ((int) (5.0 * sampleRate));
    live = fifo.get();
}

void HeardLately::useLength()
{
    const double wantedNow = wantedLength.load (std::memory_order_relaxed);
    if (juce::approximatelyEqual (length, wantedNow))
        return;
    length = wantedNow;
    outOfDisk = false;
    if (length <= inMemory)
        scratch = nullptr; // what's still in it holds on to it
    dropOld();
}

void HeardLately::write (const juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi, const juce::MidiBuffer& byHand) noexcept
{
    auto* f = live.load (std::memory_order_acquire);
    const int n = output.getNumSamples();
    if (f == nullptr || output.getNumChannels() == 0 || f->index.getFreeSpace() < n)
        return;

    // The keys first: whoever sees the sound they made can see them too.
    for (const auto* played : { &byHand, &midi })
        for (const auto event : *played)
        {
            if (event.numBytes != 3)
                continue;
            const int kind = event.data[0] & 0xf0, key = event.data[1];
            const bool on = kind == 0x90 && event.data[2] > 0, off = kind == 0x80 || (kind == 0x90 && ! on);
            const bool allOff = kind == 0xb0 && (key == 120 || key == 123);
            if (! on && ! off && ! allOff)
                continue;

            int start1, size1, start2, size2;
            f->eventIndex.prepareToWrite (1, start1, size1, start2, size2);
            if (size1 > 0)
                f->events[(size_t) start1] = { f->written + juce::jlimit (0, juce::jmax (0, n - 1), event.samplePosition), allOff ? -1 : key, on };
            f->eventIndex.finishedWrite (size1);
        }

    int start1, size1, start2, size2;
    f->index.prepareToWrite (n, start1, size1, start2, size2);
    for (int side = 0; side < 2; ++side)
    {
        const auto* from = output.getReadPointer (juce::jmin (side, output.getNumChannels() - 1));
        juce::FloatVectorOperations::copy (f->audio.getWritePointer (side, start1), from, size1);
        if (size2 > 0)
            juce::FloatVectorOperations::copy (f->audio.getWritePointer (side, start2), from + size1, size2);
    }
    f->index.finishedWrite (size1 + size2);
    f->written += n;
}

juce::int64 HeardLately::getFileSize()
{
    const std::lock_guard<std::mutex> guard (lock);
    return scratch != nullptr ? scratch->getSize() : 0;
}

int HeardLately::useTimeSlice()
{
    if (! std::exchange (tidied, true))
        Scratch::tidyUp();

    const std::lock_guard<std::mutex> guard (lock);
    drain();
    return fifo != nullptr ? 100 : 500;
}

juce::int64 HeardLately::now() const
{
    return juce::Time::currentTimeMillis() - (juce::int64) (1000.0 * fifo->index.getNumReady() / sampleRate);
}

void HeardLately::drain()
{
    useLength();
    if (fifo == nullptr)
        return;

    const auto nextEvent = [this]() -> const Fifo::Event*
    {
        int start1, size1, start2, size2;
        fifo->eventIndex.prepareToRead (1, start1, size1, start2, size2);
        return size1 > 0 ? &fifo->events[(size_t) start1] : nullptr;
    };

    int start1, size1, start2, size2;
    fifo->index.prepareToRead (fifo->index.getNumReady(), start1, size1, start2, size2);
    for (auto [at, left] : { std::pair<int, int> (start1, size1), std::pair<int, int> (start2, size2) })
        while (left > 0)
        {
            auto* event = nextEvent();
            for (; event != nullptr && event->at <= fifo->read; event = nextEvent())
            {
                keyMoved (event->key, event->down);
                fifo->eventIndex.finishedRead (1);
            }

            int n = juce::jmin (left, 64);
            if (event != nullptr)
                n = (int) juce::jmin ((juce::int64) n, event->at - fifo->read);
            hear (fifo->audio.getReadPointer (0, at), fifo->audio.getReadPointer (1, at), n);
            at += n;
            left -= n;
        }
    fifo->index.finishedRead (size1 + size2);
}

void HeardLately::hear (const float* left, const float* right, int n)
{
    const bool isQuiet = ! (size (both (juce::FloatVectorOperations::findMinAndMax (left, n), juce::FloatVectorOperations::findMinAndMax (right, n))) > quietest);

    if (silent && isQuiet)
    {
        // Hold on to the last few milliseconds of it.
        const int room = before.getNumSamples(), stay = juce::jmin (beforeFrames, room - n);
        for (int side = 0; side < 2; ++side)
        {
            auto* b = before.getWritePointer (side);
            std::copy (b + beforeFrames - stay, b + beforeFrames, b);
            std::copy_n (side == 0 ? left : right, n, b + stay);
        }
        beforeFrames = stay + n;
        fifo->read += n;
        return;
    }

    if (silent)
    {
        silent = false;
        breaks.push_back ({ kept, now() });
        for (const auto& w : waiting)
            notes.push_back ({ kept + juce::jlimit ((juce::int64) 0, (juce::int64) beforeFrames, w.at - (fifo->read - beforeFrames)), -1, w.key });
        waiting.clear();
        keep (before.getReadPointer (0), before.getReadPointer (1), std::exchange (beforeFrames, 0));
    }

    keep (left, right, n);
    fifo->read += n;
    quietFor = isQuiet ? quietFor + n : 0;
    silent = (double) quietFor >= sampleRate;
}

void HeardLately::keyMoved (int key, bool down)
{
    // Let go, or pressed again without having been.
    for (auto& note : notes)
        if (note.end < 0 && (key < 0 || note.key == key))
            note.end = kept;
    waiting.erase (std::remove_if (waiting.begin(), waiting.end(), [key] (const auto& w) { return key < 0 || w.key == key; }), waiting.end());

    if (! down)
        return;
    if (silent)
        waiting.push_back ({ fifo->read, key, true });
    else
        notes.push_back ({ kept, -1, key });
}

void HeardLately::keep (const float* left, const float* right, int n)
{
    while (n > 0)
    {
        if (filling == nullptr)
        {
            filling = std::make_shared<Chunk>();
            filling->start = kept;
            filling->heardAt = now();
            filling->audio.setSize (2, chunkFrames);
            filling->peaks.reserve (chunkFrames / peakFrames);
        }

        const int at = filling->numFrames;
        const int count = juce::jmin (n, chunkFrames - at, peakFrames - at % peakFrames);
        for (int side = 0; side < 2; ++side)
        {
            const auto* from = side == 0 ? left : right;
            auto* to = filling->audio.getWritePointer (side, at);
            for (int i = 0; i < count; ++i)
                to[i] = std::abs (from[i]) < 1000.0f ? from[i] : 0.0f; // nor a NaN

            const auto range = juce::FloatVectorOperations::findMinAndMax (to, count);
            if (side == 0 && at % peakFrames == 0)
                filling->peaks.push_back (range);
            else
                filling->peaks.back() = both (filling->peaks.back(), range);
        }

        filling->numFrames += count;
        kept += count;
        left += count;
        right += count;
        n -= count;
        if (filling->numFrames == chunkFrames)
            finishChunk();
    }
}

void HeardLately::finishChunk()
{
    if (length > inMemory)
    {
        if (scratch == nullptr)
            scratch = Scratch::create();

        int slot = scratch != nullptr ? scratch->add (filling->audio) : -1;
        if (slot < 0)
        {
            // No room: it goes where the oldest is.
            outOfDisk = true;
            if (scratch != nullptr && ! chunks.empty() && chunks.front()->slot >= 0)
            {
                chunks.pop_front();
                slot = scratch->add (filling->audio);
            }
        }
        if (slot >= 0)
        {
            filling->file = scratch;
            filling->slot = slot;
            filling->audio.setSize (0, 0);
        }
    }

    chunks.push_back (std::move (filling));
    filling = nullptr;
    dropOld();
}

void HeardLately::dropOld()
{
    const auto wantedFrames = (juce::int64) (length * sampleRate);
    auto held = std::count_if (chunks.begin(), chunks.end(), [] (const auto& c) { return c->slot < 0; });
    const auto mostHeld = (juce::int64) (inMemory * sampleRate) / chunkFrames + 2;

    while (! chunks.empty() && (kept - (chunks.front()->start + chunkFrames) >= wantedFrames || (juce::int64) held > mostHeld))
    {
        held -= chunks.front()->slot < 0 ? 1 : 0;
        chunks.pop_front();
    }

    const auto oldest = chunks.empty() ? kept : chunks.front()->start;
    notes.erase (std::remove_if (notes.begin(), notes.end(), [oldest] (const auto& n) { return n.end >= 0 && n.end <= oldest; }), notes.end());
    while (breaks.size() > 1 && breaks[1].at <= oldest) // the last one before it says when it was
        breaks.pop_front();
}

std::shared_ptr<const HeardLately::Take> HeardLately::take()
{
    const std::lock_guard<std::mutex> guard (lock);
    drain();

    auto t = std::make_shared<Take>();
    if (sampleRate > 0.0)
        t->sampleRate = sampleRate;
    t->chunks = { chunks.begin(), chunks.end() };
    if (filling != nullptr)
        t->chunks.push_back (std::make_shared<Chunk> (*filling));

    t->begin = juce::jmax (t->chunks.empty() ? kept : t->chunks.front()->start, kept - (juce::int64) (length * sampleRate));
    t->length = kept - t->begin;

    for (const auto& n : notes)
        if (n.end < 0 || n.end > t->begin)
            t->notes.push_back ({ juce::jmax ((juce::int64) 0, n.start - t->begin), n.end < 0 ? t->length : n.end - t->begin, n.key });
    for (const auto& b : breaks)
        if (b.at > t->begin)
            t->gaps.push_back ({ b.at - t->begin, juce::Time (b.heardAt) });
    t->findPieces();
    return t;
}

//==============================================================================
void HeardLately::Take::findPieces()
{
    if (length <= 0)
        return;

    const auto together = (juce::int64) (togetherSeconds * sampleRate);
    std::vector<Piece> found { Piece {} };
    size_t gap = 0, note = 0;
    while (gap < gaps.size() || note < notes.size())
    {
        const bool isGap = gap < gaps.size() && (note == notes.size() || gaps[gap].at <= notes[note].start);
        auto& last = found.back();
        if (isGap)
        {
            const auto at = gaps[gap++].at;
            found.push_back ({ juce::Range<juce::int64>::emptyRange (at), {} });
        }
        else
        {
            const auto& n = notes[note++];
            if (n.start - last.range.getStart() > together)
                found.push_back ({ juce::Range<juce::int64>::emptyRange (n.start), { n.key } });
            else
            {
                if (last.keys.empty())
                    last.range = juce::Range<juce::int64>::emptyRange (n.start);
                last.keys.push_back (n.key);
            }
        }
    }

    for (size_t i = 0; i < found.size(); ++i)
    {
        // Up to the next, or until it has died away: as far as the peaks
        // tell, which lie on a grid of their own.
        const auto start = found[i].range.getStart();
        auto end = i + 1 < found.size() ? found[i + 1].range.getStart() : length;
        const auto step = (juce::int64) peakFrames;
        for (auto at = end - (begin + end) % step - step; at > start && size (peak ({ at, at + step })) < quiet; at -= step)
            end = at;
        if (end <= start || size (peak ({ start, end })) < quiet)
            continue;

        auto piece = found[i];
        piece.range = { start, end };
        std::sort (piece.keys.begin(), piece.keys.end());
        piece.keys.erase (std::unique (piece.keys.begin(), piece.keys.end()), piece.keys.end());
        pieces.push_back (std::move (piece));
    }
}

juce::Time HeardLately::Take::timeAt (juce::int64 frame) const
{
    juce::int64 at = 0, heardAt = 0;
    for (const auto& c : chunks)
        if (c->start - begin <= frame || heardAt == 0)
        {
            at = c->start - begin;
            heardAt = c->heardAt;
        }
    for (const auto& g : gaps)
        if (g.at <= frame && g.at >= at)
        {
            at = g.at;
            heardAt = g.heardAt.toMilliseconds();
        }
    return juce::Time (heardAt + (juce::int64) (1000.0 * (double) (frame - at) / sampleRate));
}

int HeardLately::Take::keyFor (juce::Range<juce::int64> stretch) const
{
    const auto together = (juce::int64) (togetherSeconds * sampleRate);

    // The lowest of the keys pressed with this one.
    const auto lowestWith = [&] (const Note& first)
    {
        int key = first.key;
        for (const auto& n : notes)
            if (std::abs (n.start - first.start) <= together)
                key = juce::jmin (key, n.key);
        return key;
    };

    const Note* held = nullptr;  // still down where it starts: the last one pressed
    const Note* first = nullptr; // the first pressed in it
    for (const auto& n : notes)
    {
        if (n.start < stretch.getStart() && n.end > stretch.getStart())
            held = &n;
        if (first == nullptr && stretch.contains (n.start))
            first = &n;
    }
    if (first != nullptr && (held == nullptr || first->start - stretch.getStart() <= together))
        return lowestWith (*first);
    return held != nullptr ? lowestWith (*held) : -1;
}

juce::Range<float> HeardLately::Take::peak (juce::Range<juce::int64> stretch) const
{
    stretch = stretch.getIntersectionWith ({ 0, length }) + begin;
    if (stretch.isEmpty())
        return {};

    juce::Range<float> range;
    bool any = false;
    auto it = std::upper_bound (chunks.begin(), chunks.end(), stretch.getStart(), [] (juce::int64 at, const auto& c) { return at < c->start; });
    for (it = it == chunks.begin() ? it : std::prev (it); it != chunks.end() && (*it)->start < stretch.getEnd(); ++it)
    {
        const auto& c = **it;
        const auto from = juce::jmax ((juce::int64) 0, stretch.getStart() - c.start) / peakFrames;
        const auto to = (juce::jmin ((juce::int64) c.numFrames, stretch.getEnd() - c.start) + peakFrames - 1) / peakFrames;
        for (auto i = from; i < juce::jmin (to, (juce::int64) c.peaks.size()); ++i)
        {
            range = any ? both (range, c.peaks[(size_t) i]) : c.peaks[(size_t) i];
            any = true;
        }
    }
    return range;
}

bool HeardLately::Take::read (juce::int64 start, int numFrames, float* left, float* right) const
{
    juce::FloatVectorOperations::clear (left, numFrames);
    juce::FloatVectorOperations::clear (right, numFrames);

    const auto wanted = juce::Range<juce::int64>::withStartAndLength (start, numFrames).getIntersectionWith ({ 0, length }) + begin;
    if (wanted.isEmpty())
        return true;

    bool ok = true;
    auto it = std::upper_bound (chunks.begin(), chunks.end(), wanted.getStart(), [] (juce::int64 at, const auto& c) { return at < c->start; });
    for (it = it == chunks.begin() ? it : std::prev (it); it != chunks.end() && (*it)->start < wanted.getEnd(); ++it)
    {
        const auto& c = **it;
        const auto here = wanted.getIntersectionWith ({ c.start, c.start + c.numFrames });
        if (here.isEmpty())
            continue;
        const auto to = here.getStart() - begin - start;
        for (int side = 0; side < 2; ++side)
            ok = c.read (side, (int) (here.getStart() - c.start), (int) here.getLength(), (side == 0 ? left : right) + to) && ok;
    }
    return ok;
}

bool HeardLately::Take::readCut (juce::Range<juce::int64> stretch, juce::int64 start, int numFrames, float* left, float* right) const
{
    const bool ok = read (start, numFrames, left, right);

    const auto fade = [&] (juce::int64 edge, int frames, int direction)
    {
        // Only where it isn't quiet already, just inside the cut.
        const auto inside = direction > 0 ? juce::Range<juce::int64> (edge, edge + frames) : juce::Range<juce::int64> (edge - frames, edge);
        if (inside.getIntersectionWith ({ start, start + numFrames }).isEmpty())
            return;
        float l[8], r[8];
        if (! read (direction > 0 ? edge : edge - 8, 8, l, r) || size (both (juce::FloatVectorOperations::findMinAndMax (l, 8), juce::FloatVectorOperations::findMinAndMax (r, 8))) < quiet)
            return;
        for (auto i = juce::jmax (inside.getStart(), start); i < juce::jmin (inside.getEnd(), start + numFrames); ++i)
        {
            const float x = ((float) (direction > 0 ? i - edge : edge - 1 - i) + 0.5f) / (float) frames;
            const float gain = x * x * (3.0f - 2.0f * x);
            left[i - start] *= gain;
            right[i - start] *= gain;
        }
    };
    fade (stretch.getStart(), juce::roundToInt (0.001 * sampleRate), 1);
    fade (stretch.getEnd(), juce::roundToInt (0.005 * sampleRate), -1);
    return ok;
}

std::shared_ptr<const HeardLately::Take::Audio> HeardLately::Take::getSound (juce::Range<juce::int64> stretch) const
{
    stretch = stretch.getIntersectionWith ({ 0, length });
    if (stretch.isEmpty() || stretch.getLength() > (juce::int64) (600.0 * sampleRate))
        return nullptr;

    auto sound = std::make_shared<Audio>();
    sound->recording = true;
    sound->sampleRate = sampleRate;
    sound->numFrames = (int) stretch.getLength();
    sound->numChannels = 2;
    sound->buffer.setSize (2, sound->numFrames);
    auto* left = sound->buffer.getWritePointer (0);
    auto* right = sound->buffer.getWritePointer (1);
    if (! readCut (stretch, stretch.getStart(), sound->numFrames, left, right))
        return nullptr;

    if (std::equal (left, left + sound->numFrames, right)) // the same on both sides: half the size saved
    {
        sound->numChannels = 1;
        sound->buffer.setSize (1, sound->numFrames, true);
    }
    return sound;
}

bool HeardLately::Take::writeWav (juce::Range<juce::int64> stretch, const juce::File& file) const
{
    stretch = stretch.getIntersectionWith ({ 0, length });
    if (stretch.isEmpty())
        return false;

    auto writer = recordings::newWav (file, sampleRate, 2, size (peak (stretch)) > 1.0f);
    juce::AudioBuffer<float> block (2, chunkFrames);
    bool ok = writer != nullptr;
    for (auto at = stretch.getStart(); ok && at < stretch.getEnd(); at += block.getNumSamples())
    {
        const int n = (int) juce::jmin ((juce::int64) block.getNumSamples(), stretch.getEnd() - at);
        ok = readCut (stretch, at, n, block.getWritePointer (0), block.getWritePointer (1)) && writer->writeFromAudioSampleBuffer (block, 0, n);
    }
    if (! ok && writer != nullptr)
    {
        writer.reset();
        file.deleteFile(); // not half of one
    }
    return ok;
}

//==============================================================================
struct TakePlayer::Run
{
    Run (std::shared_ptr<const HeardLately::Take> t, juce::Range<juce::int64> s)
        : take (std::move (t)), stretch (s), index ((int) (0.5 * take->getSampleRate())), ahead (2, index.getTotalSize()),
          fadeFrames (juce::roundToInt (0.005 * take->getSampleRate())), fadeLeft (fadeFrames) {}

    const std::shared_ptr<const HeardLately::Take> take;
    const juce::Range<juce::int64> stretch;

    // Filled by the background thread, emptied by the audio thread.
    mutable juce::AbstractFifo index;
    juce::AudioBuffer<float> ahead;
    juce::int64 filled = 0;
    std::atomic<bool> allThere { false };

    std::atomic<bool> stopping { false };
    mutable std::atomic<bool> done { false };
    mutable std::atomic<juce::int64> played { 0 };

    const int fadeFrames;
    mutable int fadeLeft; // audio thread

    void fill()
    {
        int start1, size1, start2, size2;
        const auto left = stretch.getLength() - filled;
        index.prepareToWrite ((int) juce::jmin (left, (juce::int64) index.getFreeSpace()), start1, size1, start2, size2);
        for (const auto& [at, n] : { std::pair<int, int> (start1, size1), std::pair<int, int> (start2, size2) })
            if (n > 0)
            {
                take->readCut (stretch, stretch.getStart() + filled, n, ahead.getWritePointer (0, at), ahead.getWritePointer (1, at));
                filled += n;
            }
        index.finishedWrite (size1 + size2);
        if (filled == stretch.getLength())
            allThere = true;
    }
};

TakePlayer::~TakePlayer()
{
    if (worker.has_value())
        (*worker)->removeTimeSliceClient (this);
}

void TakePlayer::play (std::shared_ptr<const HeardLately::Take> take, juce::Range<juce::int64> stretch)
{
    stretch = stretch.getIntersectionWith ({ 0, take->getLength() });
    if (stretch.isEmpty())
        return;
    auto run = std::make_shared<Run> (std::move (take), stretch);
    run->fill();

    stop();
    {
        const std::lock_guard<std::mutex> guard (lock);
        current = 1 - current;
        runs[current].publish (std::move (run));
    }
    if (! worker.has_value())
    {
        worker.emplace();
        (*worker)->addTimeSliceClient (this);
    }
    (*worker)->moveToFrontOfQueue (this);
}

void TakePlayer::stop()
{
    const std::lock_guard<std::mutex> guard (lock);
    if (const auto run = runs[current].get())
        std::const_pointer_cast<Run> (run)->stopping = true;
}

juce::int64 TakePlayer::getPosition() const
{
    const std::lock_guard<std::mutex> guard (lock);
    const auto run = runs[current].get();
    return run == nullptr || run->done || run->stopping ? -1 : run->stretch.getStart() + run->played.load();
}

int TakePlayer::useTimeSlice()
{
    const std::lock_guard<std::mutex> guard (lock);
    bool playing = false;
    for (auto& slot : runs)
        if (const auto run = slot.get())
        {
            if (run->done)
            {
                slot.publish (nullptr); // and what it held on to can go
                continue;
            }
            std::const_pointer_cast<Run> (run)->fill();
            playing = true;
        }
    return playing ? 60 : 300;
}

void TakePlayer::addTo (juce::AudioBuffer<float>& output) noexcept
{
    for (auto& slot : runs)
    {
        const RealtimeShared<Run>::ScopedRead run (slot);
        if (run.get() == nullptr || run->done.load (std::memory_order_relaxed))
            continue;

        const bool allThere = run->allThere.load(); // before looking at how much there is
        const bool stopping = run->stopping.load (std::memory_order_relaxed);
        const int wanted = stopping ? juce::jmin (output.getNumSamples(), run->fadeLeft) : output.getNumSamples();

        int start1, size1, start2, size2;
        run->index.prepareToRead (wanted, start1, size1, start2, size2);
        int done = 0;
        for (const auto& [at, n] : { std::pair<int, int> (start1, size1), std::pair<int, int> (start2, size2) })
        {
            if (n <= 0)
                continue;
            for (int side = 0; side < juce::jmin (2, output.getNumChannels()); ++side)
            {
                auto* to = output.getWritePointer (side, done);
                const auto* from = run->ahead.getReadPointer (side, at);
                if (! stopping)
                    juce::FloatVectorOperations::add (to, from, n);
                else
                    for (int i = 0; i < n; ++i)
                        to[i] += from[i] * (float) (run->fadeLeft - i) / (float) run->fadeFrames;
            }
            done += n;
            if (stopping)
                run->fadeLeft -= n;
        }
        run->index.finishedRead (done);
        run->played.fetch_add (done, std::memory_order_relaxed);
        if ((stopping && run->fadeLeft <= 0) || (done < wanted && (allThere || stopping)))
            run->done = true;
    }
}

} // namespace gallium
