#pragma once

#include "HalfBand.h"
#include "../Graph/BlockContext.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

namespace gallium
{

/**
    An Oscillator playing every note as a crowd: up to 16 copies of it, a little
    apart in pitch and spread from left to right.

    **Spacing.** Copies in equal steps all come round together again and again, so
    the sound pulses, once for every step's worth of beating. Smooth's steps are
    uneven, chosen so that no two pairs of copies beat at the same rate: what the
    loudness does now says next to nothing about what it does later (a likeness of
    0.24 for seven copies, where equal steps give 1), and it shimmers instead.

    **Left and right.** Each copy has a side, chosen so that the two sides are as
    loud as each other, come out at the same pitch and beat as much. The middle one
    of an odd number stays in the middle. At any Width a copy is as loud in all, and
    everything's still there in mono.

    **Loudness.** However many copies there are, and however they're blended, they
    come to what one by itself would, as long as they aren't in step.

    **Starting.** In step, copies start with a bang many times as loud. So each
    starts somewhere else in its cycle, by as much as Phase Spread says, somewhere
    new for every note; of a few throws, the one that starts nearest full size, or
    now and then a note would begin hollow.
*/
class Unison
{
public:
    static constexpr int maxCopies = 16;
    static constexpr float maxSpread = 1200.0f; // cents from the middle to the furthest

    // In files by name (GraphText.cpp), so only ever added to.
    enum class Spacing : int { smooth = 0, even, close, random };
    enum class Stack : int { none = 0, octaveUp, fifthAndOctave, twoOctaves, octaveBelow };

    /** One note's copies. */
    struct Note
    {
        std::array<double, maxCopies> phase {}; // 0..1
        std::array<float, maxCopies> place {};  // how far each is from the middle, when that's random
    };

    /** What each copy does for a few samples: its level on each side, and how
        far the copies are apart, all moving evenly from `from` to `to`. */
    struct Stretch
    {
        int from = 0, to = 0;
        std::array<float, maxCopies> left {}, right {}, leftStep {}, rightStep {};
        float spread = 0.0f, spreadAfter = 0.0f;   // cents
        float tables = 0.0f, tablesAfter = 0.0f;   // WT Spread
    };
    struct Plan
    {
        std::array<Stretch, BlockContext::longestPiece / 8 + 2> stretches;
        int count = 0;
        int copies = 0;      // how many are heard, with any on their way out
        bool wide = false;   // the sides differ
    };

    struct Settings
    {
        int copies = 1;
        Spacing spacing = Spacing::smooth;
        Stack stack = Stack::none;
        const float *spread = nullptr, *width = nullptr, *blend = nullptr, *tables = nullptr; // one for each sample
    };

    explicit Unison (juce::int64 seed) : random (seed) {}

    /** Works out the next `numSamples` for every note at once. */
    const Plan& plan (const Settings& settings, int numSamples, double sampleRate) noexcept;

    const Plan& getPlan() const noexcept { return now; }
    int getCopies() const noexcept { return set.copies; }

    /** The next plan() starts where it's set to be, rather than going there from where it was. */
    void jump() noexcept { fresh = true; }

    /** It starts from the middle copy by itself, and brings the others in. */
    void startFromOne (int copies) noexcept;

    /** Puts a new note's copies at their starts, `apart` of the way to anywhere at all. */
    void start (Note& note, double startPhase, float apart, int copies) noexcept;

    /** A note that one copy was playing: that one goes on, and the others come in from nothing. */
    void takeOver (Note& note, double phase, int copies) noexcept;

    /** Only one copy's left of what was more, and it's as loud as it will be. */
    bool isOver() const noexcept { return over; }

    /** How many times the note's frequency each copy is, `spread` cents apart. */
    void ratios (const Note& note, float spread, std::array<double, maxCopies>& ratio) const noexcept;

    /** How far each copy is from the middle: -1 is the flattest, 1 the sharpest. */
    const float* places (const Note& note) const noexcept;

    /** What's settled about a copy before any note is played: how far it is from the
        middle (as places() has it), its side at full Width (-1 is left), and what a
        Stack adds. For the editor to draw. Random's places are made up. */
    struct Copy { float place = 0.0f, side = 0.0f; int semitones = 0; };
    static std::array<Copy, maxCopies> copiesOf (int copies, Spacing spacing, Stack stack) noexcept;

    /** The copy in the middle. */
    static int middleOf (int copies) noexcept { return copies / 2; }

    HalfBand rightDown; // for the right side of what's at twice the sample rate

private:
    static constexpr int grid = 16; // samples from one look at the settings to the next

    Plan now;
    std::array<float, maxCopies> left {}, right {}, leftStep {}, rightStep {};
    float spread = 0.0f, tables = 0.0f, spreadStep = 0.0f, tablesStep = 0.0f;
    void look (int sample, float slowing) noexcept;
    int toGrid = 0;
    bool fresh = true, over = false;
    Settings set;
    juce::Random random;
};

} // namespace gallium
