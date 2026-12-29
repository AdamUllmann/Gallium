#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <vector>

namespace gallium
{

/**
    Finds the pitch of one voice or instrument playing one note at a time.

    Every few milliseconds it slides the last stretch of sound back over
    itself and looks for the shift at which it matches best: that's one cycle
    (the normalised square difference of McLeod and Wyvill's "A Smarter Way to
    Find Pitch"). A match always comes back at two cycles, three, ..., so it
    takes the shortest shift that's nearly as good as the best, then measures
    the longest it can see and divides, which is what makes it exact to a few
    cents.

    It works on the sound at about 12 kHz: a quarter of the work, and enough
    for anything from 40 Hz, a low bass, to 3200 Hz, a high whistle. When
    there's little of a sound down there (a piccolo's top notes, a sine swept
    on up to 20 kHz), it looks at the sound as it came instead.

    A low note needs a long look, a high one doesn't: it tries a short stretch
    first and trusts that only when the match is very good, so a high voice is
    found within about 12 ms of starting and a low one within about 50.

    While a voice slides, its cycles match each other less and those of a
    strong overtone can win for a moment, an octave or more too high. So a leap
    has to be clearly better than staying near the pitch it was just at, or
    last longer than such a moment does.
*/
class PitchFinder
{
public:
    static constexpr double minHz = 40.0, maxHz = 20000.0;
    static constexpr double interval = 0.005; // between estimates, in seconds

    void prepare (double sampleRate);
    void reset() noexcept;

    /** One sample. True when that finished a new estimate (every 5 ms). */
    bool push (float x) noexcept;

    /** The last estimate, in Hz, or 0 if there was no clear pitch. */
    double getHz() const noexcept          { return hz; }

    /** How long ago the sound had that pitch, in seconds: the middle of the
        stretch the estimate is of. It's not the same for every pitch, so
        anything that has to follow a slide exactly must take it into account. */
    double getAge() const noexcept         { return age; }

    /** No estimate is older than this, but for notes under 70 Hz. */
    static constexpr double oldest = 0.019;

    /** How good the match was, 0 - 1. */
    double getClarity() const noexcept     { return clarity; }

private:
    /** The last stretch of the sound at some rate, in one piece. */
    struct Ring
    {
        static constexpr int size = 1024;
        std::array<float, size * 2> samples {}; // written twice, so any stretch of it is in one piece
        int write = 0;

        void push (float x) noexcept
        {
            samples[(size_t) write] = samples[(size_t) (write + size)] = x;
            write = (write + 1) % size;
        }
    };

    struct Look
    {
        double hz = 0.0, clarity = 0.0, age = 0.0;
        double nextToEach = 1.0; // how well each sample matches the one before: under 0 for a sound with less than four to a cycle
        bool stayed = false;
    };

    void estimate() noexcept;
    Look look (const Ring& sound, double rate, double highest, double windowSeconds, double lagSeconds) noexcept;

    double lowRate = 12000.0, highRate = 48000.0;
    int step = 4, untilLow = 0, highStep = 1, untilHigh = 0, hop = 60, untilEstimate = 0;

    // The way down to the low rate: two resonant pairs, a 4th-order Butterworth.
    struct Section { double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; };
    std::array<Section, 2> down;
    double slow = 0.0, slowAmount = 0.0; // what's under the lowest pitch
    double downDelay = 0.0;              // how much the way down holds a sound up, in seconds
    double allPower = 0.0, lowPower = 0.0, allAmount = 0.0, lowAmount = 0.0; // before and after the way down

    Ring low, high;
    std::array<float, 640> match {};

    double hz = 0.0, clarity = 0.0, age = 0.0;

    double steadyHz = 0.0;       // the pitch it was at, once a few estimates in a row agreed on it,
    int sinceSteady = 1 << 20;   // how many estimates ago that was,
    int stays = 0;               // and how many in a row stayed near it rather than leap
    double lastHz = 0.0;         // the last estimate that was clear, and how many in a row agreed with it
    int agreeing = 0;
    double lastHighHz = 0.0;     // the same for the looks at the sound as it came
    int highAgreeing = 0;
};

} // namespace gallium
