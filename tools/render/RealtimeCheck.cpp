#include "RealtimeCheck.h"

// Not in a build with a sanitizer, which has replacements of its own.
#if defined(__linux__) && ! defined(__SANITIZE_ADDRESS__) && ! defined(__SANITIZE_THREAD__)

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <unistd.h>

namespace
{
    using MallocFn   = void* (*) (size_t);
    using FreeFn     = void (*) (void*);
    using CallocFn   = void* (*) (size_t, size_t);
    using ReallocFn  = void* (*) (void*, size_t);
    using MemalignFn = int (*) (void**, size_t, size_t);
    using AlignedFn  = void* (*) (size_t, size_t);
    using LockFn     = int (*) (pthread_mutex_t*);

    MallocFn   realMalloc   = nullptr;
    FreeFn     realFree     = nullptr;
    CallocFn   realCalloc   = nullptr;
    ReallocFn  realRealloc  = nullptr;
    MemalignFn realMemalign = nullptr;
    AlignedFn  realAligned  = nullptr;
    LockFn     realLock     = nullptr;
    LockFn     realTryLock  = nullptr;

    // dlsym() itself allocates a little while the real functions are being
    // looked up: served from here, and never freed.
    alignas (16) char bootstrap[16384];
    std::atomic<size_t> bootstrapUsed { 0 };
    std::atomic<bool> resolving { false };

    bool inBootstrap (const void* p) noexcept
    {
        return p >= bootstrap && p < bootstrap + sizeof (bootstrap);
    }

    void* bootstrapAlloc (size_t n) noexcept
    {
        const size_t size = (n + 15) & ~size_t (15);
        const size_t at = bootstrapUsed.fetch_add (size);
        return at + size <= sizeof (bootstrap) ? bootstrap + at : nullptr;
    }

    void resolve() noexcept
    {
        if (realMalloc != nullptr || resolving.exchange (true))
            return;
        realCalloc   = (CallocFn)   dlsym (RTLD_NEXT, "calloc");
        realMalloc   = (MallocFn)   dlsym (RTLD_NEXT, "malloc");
        realFree     = (FreeFn)     dlsym (RTLD_NEXT, "free");
        realRealloc  = (ReallocFn)  dlsym (RTLD_NEXT, "realloc");
        realMemalign = (MemalignFn) dlsym (RTLD_NEXT, "posix_memalign");
        realAligned  = (AlignedFn)  dlsym (RTLD_NEXT, "aligned_alloc");
        realLock     = (LockFn)     dlsym (RTLD_NEXT, "pthread_mutex_lock");
        realTryLock  = (LockFn)     dlsym (RTLD_NEXT, "pthread_mutex_trylock");
        resolving = false;
    }

    // -- what's recorded --------------------------------------------------

    thread_local bool onAudioThread = false;
    thread_local bool recording = false; // inside note(): don't count ourselves

    std::atomic<long> allocations { 0 }, frees { 0 }, locks { 0 };

    struct Trace { const char* what; int depth; void* frames[24]; };
    constexpr int maxTraces = 12;
    Trace traces[maxTraces];
    std::atomic<int> numTraces { 0 };

    void note (std::atomic<long>& counter, const char* what) noexcept
    {
        if (! onAudioThread || recording)
            return;
        counter.fetch_add (1, std::memory_order_relaxed);

        recording = true;
        const int slot = numTraces.load();
        if (slot < maxTraces)
        {
            void* frames[24];
            const int depth = backtrace (frames, 24);
            // Keep one trace per distinct call site (the frames just above
            // the allocator), so a loop doesn't fill every slot.
            bool seen = false;
            for (int i = 0; i < slot && ! seen; ++i)
                seen = traces[i].what == what && traces[i].depth > 3 && depth > 3
                    && std::memcmp (traces[i].frames + 2, frames + 2, sizeof (void*) * 2) == 0;
            int expected = slot;
            if (! seen && numTraces.compare_exchange_strong (expected, slot + 1))
            {
                traces[slot].what = what;
                traces[slot].depth = depth;
                std::memcpy (traces[slot].frames, frames, sizeof (frames));
            }
        }
        recording = false;
    }
}

// -- the replacements (found ahead of the C library's at link time) --------

extern "C" void* malloc (size_t n)
{
    resolve();
    if (realMalloc == nullptr)
        return bootstrapAlloc (n);
    note (allocations, "allocation (malloc / new)");
    return realMalloc (n);
}

extern "C" void* calloc (size_t count, size_t n)
{
    resolve();
    if (realCalloc == nullptr)
    {
        void* p = bootstrapAlloc (count * n);
        if (p != nullptr) std::memset (p, 0, count * n);
        return p;
    }
    note (allocations, "allocation (calloc)");
    return realCalloc (count, n);
}

extern "C" void* realloc (void* p, size_t n)
{
    resolve();
    if (inBootstrap (p) || realRealloc == nullptr)
    {
        void* q = malloc (n);
        if (q != nullptr && p != nullptr) std::memcpy (q, p, n); // bootstrap blocks are small and never reused
        return q;
    }
    note (allocations, "allocation (realloc)");
    return realRealloc (p, n);
}

extern "C" void free (void* p)
{
    if (p == nullptr || inBootstrap (p))
        return;
    resolve();
    note (frees, "free (free / delete)");
    realFree (p);
}

extern "C" int posix_memalign (void** out, size_t alignment, size_t n)
{
    resolve();
    note (allocations, "allocation (posix_memalign / aligned new)");
    return realMemalign (out, alignment, n);
}

extern "C" void* aligned_alloc (size_t alignment, size_t n)
{
    resolve();
    note (allocations, "allocation (aligned_alloc)");
    return realAligned (alignment, n);
}

extern "C" int pthread_mutex_lock (pthread_mutex_t* m)
{
    resolve();
    note (locks, "mutex lock");
    return realLock (m);
}

extern "C" int pthread_mutex_trylock (pthread_mutex_t* m)
{
    resolve();
    note (locks, "mutex try-lock");
    return realTryLock (m);
}

namespace gallium::rtcheck
{
    bool available() noexcept { return true; }

    AudioThreadScope::AudioThreadScope() noexcept
    {
        // backtrace() loads libgcc the first time it runs on a thread -- do
        // that now, not while recording.
        thread_local bool warmed = false;
        if (! warmed)
        {
            void* frames[2];
            recording = true;
            backtrace (frames, 2);
            recording = false;
            warmed = true;
        }
        onAudioThread = true;
    }

    AudioThreadScope::~AudioThreadScope() noexcept { onAudioThread = false; }

    Counts counts() noexcept { return { allocations.load(), frees.load(), locks.load() }; }

    void printReport()
    {
        const int n = numTraces.load();
        for (int i = 0; i < n; ++i)
        {
            std::fprintf (stderr, "\n  %s on the audio thread, from:\n", traces[i].what);
            std::fflush (stderr);
            // Skip the frames inside this file.
            backtrace_symbols_fd (traces[i].frames + 2, traces[i].depth - 2, STDERR_FILENO);
        }
    }
}

#else

namespace gallium::rtcheck
{
    bool available() noexcept { return false; }
    AudioThreadScope::AudioThreadScope() noexcept {}
    AudioThreadScope::~AudioThreadScope() noexcept {}
    Counts counts() noexcept { return {}; }
    void printReport() {}
}

#endif
