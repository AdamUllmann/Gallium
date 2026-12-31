#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace gallium
{

/**
    What a Delay or a Feedback remembers: a ring of samples, and a second one
    for the right side of a stereo cable (OutputPort::sides).

    The second is there from the start, since the audio thread mustn't allocate,
    but the memory is only taken up once something's written to it: a big zeroed
    block costs nothing until it's touched.
*/
class DelayRing
{
public:
    /** Makes room for `samples`, cleared -- unless it has just that already, and then it keeps what it holds. Message thread. */
    void setSize (int samples)
    {
        if (samples == size)
            return;
        size = samples;
        left.calloc ((size_t) size);
        right.calloc ((size_t) size);
        written = writePos = 0;
        stereo = rightUsed = false;
    }

    void clear() noexcept
    {
        juce::FloatVectorOperations::clear (left, size);
        if (std::exchange (rightUsed, false))
            juce::FloatVectorOperations::clear (right, size);
        written = writePos = 0;
        stereo = false;
    }

    /** Before the right side is written: from here on there are two, both going on from what the one was. */
    void makeStereo() noexcept
    {
        if (std::exchange (stereo, true))
            return;
        rightUsed = true;
        // Only what has been written: all there is before that is silence.
        const int recent = juce::jmin (written, size), from = writePos - recent;
        if (from >= 0)
            juce::FloatVectorOperations::copy (right + from, left + from, recent);
        else
        {
            juce::FloatVectorOperations::copy (right, left, writePos);
            juce::FloatVectorOperations::copy (right + (from + size), left + (from + size), -from);
        }
    }
    bool isStereo() const noexcept { return stereo; }

    /** From here on only the left is written, and stands for both. Only once
        everything in the ring is the same on both sides. */
    void makeMono() noexcept { stereo = false; }

    /** Moves on by one sample. After however many: wrote(). */
    void advance() noexcept { writePos = (writePos + 1) % size; }
    void wrote (int samples) noexcept { written = juce::jmin (written + samples, size); }

    /** Writes a run of them, the same on both sides unless there's a `newRight`, and moves on. */
    void write (const float* newLeft, const float* newRight, int samples) noexcept
    {
        for (int done = 0; done < samples;)
        {
            const int now = juce::jmin (samples - done, size - writePos);
            std::copy_n (newLeft + done, now, left + writePos);
            if (newRight != nullptr)
                std::copy_n (newRight + done, now, right + writePos);
            writePos = (writePos + now) % size;
            done += now;
        }
        wrote (samples);
    }

    /** `delay` samples before `writePos`, between two samples if it falls there. */
    struct Place { int first, second; float between; };
    Place before (float delay) const noexcept
    {
        float position = (float) writePos - delay;
        while (position < 0.0f)
            position += (float) size;
        const int whole = (int) position;
        // The modulo though it's in range already: a read outside would be a
        // memory bug, not just a wrong sample, so the sums alone aren't trusted.
        const int first = whole % size;
        return { first, (first + 1) % size, position - (float) whole };
    }
    static float read (const float* ring, const Place& at) noexcept { return ring[at.first] + at.between * (ring[at.second] - ring[at.first]); }

    juce::HeapBlock<float> left, right;
    int size = 0, writePos = 0;

private:
    int written = 0;     // since it was last empty, up to size
    bool stereo = false;
    bool rightUsed = false; // since it was last cleared
};

} // namespace gallium
