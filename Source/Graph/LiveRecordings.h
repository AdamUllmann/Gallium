#pragma once

#include "GraphEngine.h"
#include "Resample.h"

#include <JuceHeader.h>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>

namespace gallium
{

/**
    Keeps a patch's linked recordings (Graph/Resample.h) as they should be.

    A Sampler with something wired into its Left or Right plays a recording of
    that. This looks, several times a second after an edit and once a second
    otherwise (RecentEdits), whether each one was made from the patch as it is
    now. If not, it's made again on a background thread and handed over, so
    turning a knob behind a recording is heard a moment later, in this
    recording and in every one made from it. When the sound it was made from is
    gone (unplugged, or deleted), the recording stays: from then on it's kept
    in the patch (Graph/Recordings.h).

    Opening a patch makes all of them before going on (makeNow()), so nothing
    plays without them: not the first note, and not a host's fast render. They
    take a fraction of real time.

    The host's automation of a macro doesn't change a recording: see
    Macro::byHand. Its tempo does, since they're so many beats long and may
    move in time with it.

    Message thread, but for setTempo(). Some hosts restore a project, or
    prepare it to play, on another one: hold() is for that.
*/
class LiveRecordings : private juce::Timer
{
public:
    LiveRecordings (const NodeGraph& rootGraph, const Project& projectToWatch, GraphEngine& engineToTell);
    ~LiveRecordings() override;

    /** While you have this, it leaves the patch alone: it's being replaced. */
    [[nodiscard]] std::unique_lock<std::recursive_mutex> hold() { return std::unique_lock<std::recursive_mutex> (lock); }

    /** The host's sample rate, once it's known. */
    void setSampleRate (double newRate) noexcept { sampleRate = newRate; }

    /** The host's tempo. Any thread. */
    void setTempo (double bpm) noexcept { hostTempo.store (bpm, std::memory_order_relaxed); }

    /** The tempo recordings are made at now. */
    double getTempo() const noexcept { return hostTempo.load (std::memory_order_relaxed); }

    /** Makes whatever needs making before it returns. */
    void makeNow();

    /** The patch has just changed: looks soon, rather than in its own time. */
    void lookSoon();

    /** Whether everything is as it should be (for tests). */
    bool isUpToDate();

private:
    struct Job;

    void timerCallback() override;

    // The rest with `lock` held.

    /** Goes through them, those that others are made from first. `now`: make
        each on the way; otherwise start the first that needs it. True if
        none did. */
    bool look (bool now);
    void takeResult();
    void keepUnplugged (SamplerNode& sampler);
    void give (SamplerNode& sampler, const juce::String& id, std::shared_ptr<const resample::Audio> sound);

    const NodeGraph& root;
    const Project& project;
    GraphEngine& engine;

    std::recursive_mutex lock;
    std::atomic<double> sampleRate { 0.0 }, hostTempo { 120.0 };
    double usedTempo = 120.0, seenTempo = 120.0;
    juce::uint32 tempoSince = 0; // when it last moved: a sweep is waited out
    double tempoToUse (bool now);

    std::shared_ptr<Job> job; // the one being made
    std::atomic<juce::uint32> lastLook { 0 };

    // The last few made, so going back (undo, a knob put back) is instant.
    std::deque<std::pair<juce::String, std::shared_ptr<const resample::Audio>>> recent;
    static constexpr size_t maxRecent = 24, maxRecentFrames = 48000 * 60;
    std::shared_ptr<const resample::Audio> findRecent (const juce::String& id) const;

    struct Worker : juce::ThreadPool
    {
        Worker() : juce::ThreadPool (juce::ThreadPoolOptions().withThreadName ("Gallium recordings").withNumberOfThreads (1)) {}
    };
    juce::SharedResourcePointer<Worker> worker; // one thread for every Gallium in the process
};

} // namespace gallium
