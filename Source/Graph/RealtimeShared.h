#pragma once

#include <JuceHeader.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace gallium
{

/**
    An immutable object (a wave table, a loaded sample) that other threads
    replace and one audio thread reads -- without the audio thread ever
    locking, allocating or freeing.

    Writers publish() a new shared_ptr; they and any other non-audio thread
    read it with get() (those take a mutex among themselves; the audio
    thread never does). The audio thread reads through a ScopedRead, which
    marks the object it's using in a hazard pointer (store it, then check
    it's still the live one, retrying if not) and clears the mark when it
    goes. A replaced object is freed by the next publish() -- or with this
    object -- once the audio thread isn't using it, so never on the audio
    thread. Same scheme as GraphEngine's sequence handoff.

    One audio thread reads at a time (each node has its own).
*/
template <typename T>
class RealtimeShared
{
public:
    /** Any thread but the audio thread. */
    void publish (std::shared_ptr<const T> next)
    {
        const std::lock_guard<std::mutex> lock (writers);
        if (owned != nullptr)
            retired.push_back (owned);
        owned = std::move (next);
        live.store (owned.get());

        const T* busy = inUse.load();
        retired.erase (std::remove_if (retired.begin(), retired.end(),
                                       [busy] (const std::shared_ptr<const T>& r) { return r.get() != busy; }),
                       retired.end());
    }

    /** Any thread but the audio thread. */
    std::shared_ptr<const T> get() const
    {
        const std::lock_guard<std::mutex> lock (writers);
        return owned;
    }

    /** Audio thread: the current object, safe to use until this goes. */
    class ScopedRead
    {
    public:
        explicit ScopedRead (RealtimeShared& s) noexcept : shared (s)
        {
            const T* p = shared.live.load();
            for (;;)
            {
                shared.inUse.store (p);
                const T* again = shared.live.load();
                if (again == p)
                    break;
                p = again;
            }
            object = p;
        }
        ~ScopedRead() noexcept { shared.inUse.store (nullptr); }

        const T* get() const noexcept { return object; }
        const T* operator->() const noexcept { return object; }
        const T& operator*() const noexcept { return *object; }
        explicit operator bool() const noexcept { return object != nullptr; }

        ScopedRead (const ScopedRead&) = delete;
        ScopedRead& operator= (const ScopedRead&) = delete;

    private:
        RealtimeShared& shared;
        const T* object = nullptr;
    };

private:
    mutable std::mutex writers;                    // writers and get() only -- never the audio thread
    std::shared_ptr<const T> owned;
    std::vector<std::shared_ptr<const T>> retired; // replaced, freed once the audio thread isn't on them
    std::atomic<const T*> live { nullptr };
    std::atomic<const T*> inUse { nullptr };
};

} // namespace gallium
