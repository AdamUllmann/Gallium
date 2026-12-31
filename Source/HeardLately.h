#pragma once

#include "Graph/RealtimeShared.h"
#include "Nodes/SamplerNode.h"

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace gallium
{

/**
    What this Gallium has played lately, for Keep that.

    From the moment its window is first opened, everything it sends to the
    host is remembered, up to a length you choose (30 seconds to an hour), with
    the notes that were played. Silence longer than a second is left out, so
    it's that much sound rather than that much time.

    The audio thread only copies each block into a few seconds of FIFO. A
    background thread shared by every Gallium in the process takes it from
    there and stores it in chunks of about a second: in memory, or, when more
    than `inMemory` seconds are to be remembered, in a temporary file that
    goes when this does (an hour is about 1.4 GB). What's older than the
    length is dropped a chunk at a time. The length is the same for every
    Gallium in the process.

    take() gives what's there at that moment as a Take. That holds on to the
    chunks themselves, so it stays as it was while more is played and older
    chunks are dropped here.
*/
class HeardLately : private juce::TimeSliceClient
{
    struct Chunk;
    class Scratch;

public:
    static constexpr double shortest = 30.0, longest = 3600.0; // seconds
    static constexpr double inMemory = 120.0;

    HeardLately() = default;
    ~HeardLately() override;

    /** The host's sample rate. What was heard at another one is forgotten. Not while audio runs. */
    void prepare (double newSampleRate);

    /** Starts remembering, if it hasn't yet. Message thread. */
    void startListening();
    bool isListening() const noexcept { return live.load (std::memory_order_relaxed) != nullptr; }

    /** How much to remember, in seconds: this one and every other. Any thread. */
    static void setLength (double seconds) noexcept { wantedLength.store (juce::jlimit (shortest, longest, seconds), std::memory_order_relaxed); }

    /** Whether the disk had no room for as much as that, so there's less. */
    bool isOutOfDisk() const noexcept { return outOfDisk.load (std::memory_order_relaxed); }

    /** How big its temporary file is, in bytes. 0 without one. */
    juce::int64 getFileSize();

    /** What's gone out in this block, and the notes that came in, or were played by hand. Audio thread. */
    void write (const juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi, const juce::MidiBuffer& byHand) noexcept;

    /** Everything remembered up to now. */
    class Take;
    std::shared_ptr<const Take> take();

private:
    static constexpr int chunkFrames = 32768, peakFrames = 256;

    /** A key that was down, in frames kept since the beginning. end: -1 while it's still down. */
    struct Note { juce::int64 start = 0, end = -1; int key = 60; };

    /** Where silence was left out before `at`. `heardAt`: the time of day it went on. */
    struct Break { juce::int64 at = 0, heardAt = 0; };

    struct Fifo
    {
        explicit Fifo (int numFrames) : index (numFrames), audio (2, numFrames) {}

        struct Event { juce::int64 at; int key; bool down; }; // key -1: every key

        juce::AbstractFifo index;
        juce::AudioBuffer<float> audio;
        juce::AbstractFifo eventIndex { 1024 };
        std::array<Event, 1024> events {};
        juce::int64 written = 0; // the audio thread's: frames put in so far
        juce::int64 read = 0;    // and taken out
    };

    int useTimeSlice() override;

    // All of these with `lock` held.
    void openFifo();
    void useLength();
    void drain();
    void hear (const float* left, const float* right, int numFrames);
    void keep (const float* left, const float* right, int numFrames);
    void keyMoved (int key, bool down);
    void finishChunk();
    void dropOld();
    juce::int64 now() const; // the time of day of what's being taken from the FIFO

    inline static std::atomic<double> wantedLength { shortest };

    std::mutex lock; // the background thread and the message thread: never the audio thread
    double sampleRate = 0.0, length = shortest;
    bool wanted = false;

    std::unique_ptr<Fifo> fifo;
    std::atomic<Fifo*> live { nullptr }; // the audio thread's view of it

    juce::int64 kept = 0;             // frames kept
    juce::int64 quietFor = 0;         // frames since the last sound
    bool silent = true;               // nothing is being kept
    juce::AudioBuffer<float> before { 2, 256 }; // the end of the silence, so what breaks it starts whole
    int beforeFrames = 0;

    std::deque<std::shared_ptr<const Chunk>> chunks;
    std::shared_ptr<Chunk> filling;
    std::deque<Note> notes;
    std::vector<Fifo::Event> waiting; // keys pressed in silence: they start with the sound
    std::deque<Break> breaks;

    std::shared_ptr<Scratch> scratch;
    std::atomic<bool> outOfDisk { false };

    struct Worker : juce::TimeSliceThread
    {
        Worker() : juce::TimeSliceThread ("Gallium keep that") { startThread(); }
    };
    std::optional<juce::SharedResourcePointer<Worker>> worker; // once there's something for it to do
    bool tidied = false; // the background thread's

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HeardLately)

    friend class TakePlayer;
};

/** What was remembered at one moment. Positions are in frames from its start. Any thread but the audio thread. */
class HeardLately::Take
{
public:
    using Audio = SamplerNode::LoadedSample;

    double getSampleRate() const noexcept { return sampleRate; }
    juce::int64 getLength() const noexcept { return length; }

    /** A stretch that goes together: a note (or a chord) up to the next one,
        or, where no notes were played, the sound between two silences. */
    struct Piece
    {
        juce::Range<juce::int64> range;
        std::vector<int> keys; // pressed at its start, lowest first
    };
    const std::vector<Piece>& getPieces() const noexcept { return pieces; }

    /** Where silence was left out, with the time of day it went on. */
    struct Gap { juce::int64 at; juce::Time heardAt; };
    const std::vector<Gap>& getGaps() const noexcept { return gaps; }

    /** The time of day something was heard. */
    juce::Time timeAt (juce::int64 frame) const;

    /** The key that `stretch` is a recording of: the first pressed in it, or
        the one still down when it starts (the lowest, if there are several).
        -1 if there's none. */
    int keyFor (juce::Range<juce::int64> stretch) const;

    /** The lowest and highest either side goes in `stretch`, to draw it: exact to a few milliseconds. */
    juce::Range<float> peak (juce::Range<juce::int64> stretch) const;

    /** Reads frames; silence outside it. False if they couldn't be read. */
    bool read (juce::int64 start, int numFrames, float* left, float* right) const;

    /** The same, with the ends of `stretch` faded over a few milliseconds
        where it was cut in the middle of a sound, so there's no click. */
    bool readCut (juce::Range<juce::int64> stretch, juce::int64 start, int numFrames, float* left, float* right) const;

    /** A stretch as a sound for a Sampler. nullptr if it can't be read. */
    std::shared_ptr<const Audio> getSound (juce::Range<juce::int64> stretch) const;

    /** A stretch, however long, as a new 24-bit WAV file (32-bit float where it goes over full scale). */
    bool writeWav (juce::Range<juce::int64> stretch, const juce::File& file) const;

private:
    friend class HeardLately;

    void findPieces();

    double sampleRate = 48000.0;
    juce::int64 begin = 0, length = 0;               // `begin`: its start, in frames kept since the beginning
    std::vector<std::shared_ptr<const Chunk>> chunks; // one after another
    std::vector<Note> notes;                          // from its start
    std::vector<Piece> pieces;
    std::vector<Gap> gaps;
};

/**
    Plays part of a Take through the plugin's own output: Keep that's Play.

    The message thread reads the first of it before starting and the same
    background thread keeps half a second ahead, so the audio thread only
    copies.
*/
class TakePlayer : private juce::TimeSliceClient
{
public:
    TakePlayer() = default;
    ~TakePlayer() override;

    /** Message thread. */
    void play (std::shared_ptr<const HeardLately::Take> take, juce::Range<juce::int64> stretch);
    void stop();

    /** Where it is in the take, or -1 when it isn't playing. */
    juce::int64 getPosition() const;

    /** Audio thread. */
    void addTo (juce::AudioBuffer<float>& output) noexcept;

private:
    struct Run;

    int useTimeSlice() override;

    mutable std::mutex lock;             // message and background threads
    RealtimeShared<Run> runs[2];         // the one playing, and the one before it, fading out
    int current = 0;

    std::optional<juce::SharedResourcePointer<HeardLately::Worker>> worker; // from the first time

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TakePlayer)
};

} // namespace gallium
