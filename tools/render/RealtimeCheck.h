#pragma once

#include <cstddef>

/*  gallium-render --rt-check: notices the audio thread allocating or freeing
    memory, or locking a mutex -- each of which can wait on another thread
    or the system for an unbounded time, the classic cause of clicks and
    dropouts under load.

    Linux only: the renderer replaces malloc/free/calloc/realloc/
    posix_memalign/aligned_alloc and pthread_mutex_lock/trylock with
    versions that pass straight through to the C library, but first count
    the call, and keep a stack trace of the first few, when made on a thread
    inside an AudioThreadScope. operator new and delete go through malloc
    and free, so they're covered too. Spin locks (juce::SpinLock) are inline
    atomics and can't be seen this way; none are left on the audio path.  */
namespace gallium::rtcheck
{
    /** Is this build able to check? (false off Linux) */
    bool available() noexcept;

    /** Marks the current thread as the audio thread while it exists. */
    struct AudioThreadScope
    {
        AudioThreadScope() noexcept;
        ~AudioThreadScope() noexcept;
    };

    struct Counts { long allocations = 0, frees = 0, locks = 0; };
    Counts counts() noexcept;

    /** Prints where the first offending calls came from, to stderr. */
    void printReport();
}
