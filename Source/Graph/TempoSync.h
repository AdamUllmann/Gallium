#pragma once

#include <JuceHeader.h>
#include <vector>

namespace gallium::TempoSync
{

/**
    Shared "tempo sync" building blocks used by both OscillatorNode's
    frequency and DelayNode's time, when either is switched to its BPM
    mode. Keeping this in one place means both nodes agree on exactly what
    "4/4" (straight), "Trip" (triplet), and "Dot" (dotted) mean, and on the
    note-length range (1/128 note through 4 whole notes) requested for
    both.

    Two halves, kept deliberately separate:
      - collectDurationsInSeconds() / snapToNearest(): audio-thread safe
        (fixed-size output arrays, no allocation, no exceptions). This is
        what OscillatorNode/DelayNode's process() calls every block.
      - collectLabeledSteps(): UI-thread only (builds juce::String labels
        and a std::vector -- allocates). This is what the node's own
        editor component (OscillatorNodeComponent/DelayNodeComponent) uses
        to build the discrete step slider.
*/

constexpr int minLengthExponent = -5; // 1/128 note, as a power of two of a quarter note
constexpr int maxLengthExponent = 4;  // 4 whole notes
constexpr int numBaseLengths = maxLengthExponent - minLengthExponent + 1; // 10: 1/128 .. 4 whole
constexpr int maxCandidates = numBaseLengths * 3; // straight + triplet + dotted, all three enabled at once

/**
    Fills `out` (must have room for at least maxCandidates entries) with
    the quarter-note length of every enabled note-length family --
    tempo-independent, no bpm involved at all -- and returns how many
    were written. Same independent-toggle semantics as
    collectDurationsInSeconds() (which is now implemented in terms of
    this). Real-time safe: fixed-size output, no allocation, no
    exceptions.

    This is what lets a node "lock onto" a chosen note length without
    re-searching a candidate pool every block: the length itself never
    needs tempo to be computed, only the eventual frequency/duration
    conversion does -- see OscillatorNode::process() /
    DelayNode::process() for how that split is actually used.
*/
int collectLengthsInQuarterNotes (bool straight, bool triplet, bool dotted,
                                   double (&out)[maxCandidates]) noexcept;

/**
    Fills `out` (must have room for at least maxCandidates entries) with
    the duration, in seconds, of every enabled note-length family at the
    given host tempo, and returns how many were written. Independent
    toggles: each of straight/triplet/dotted that's true contributes its
    own full family of note lengths, not a modifier applied only to the
    others.

    Returns 0 (writing nothing) if bpm is not a usable positive tempo.
*/
int collectDurationsInSeconds (double bpm, bool straight, bool triplet, bool dotted,
                                double (&out)[maxCandidates]) noexcept;

/**
    Returns whichever of the first `numCandidates` entries of `candidates`
    is closest to `value` by logarithmic distance -- appropriate here
    since the candidate set spans several octaves/orders of magnitude,
    where plain linear distance would unfairly favour the large end.
    Returns `value` unchanged if there are no candidates to snap to.
*/
double snapToNearest (double value, const double* candidates, int numCandidates) noexcept;

/**
    One labeled, tempo-synced note length for the discrete step slider.
    lengthInQuarterNotes already has straight/triplet/dotted applied (so a
    triplet quarter note and a dotted quarter note are two different
    entries with two different lengths, both labeled from the same "1/4"
    base name) -- multiplying by (60/bpm) gives the duration in seconds,
    the same value collectDurationsInSeconds() would produce for the
    equivalent family at that tempo.
*/
struct Step
{
    double lengthInQuarterNotes = 0.0;
    juce::String label; // e.g. "1/4", "1/8 t", "1/4."
};

/**
    Builds the list of enabled steps, sorted from shortest/fastest to
    longest/slowest by lengthInQuarterNotes. Independent toggles, same as
    collectDurationsInSeconds() -- including all three producing up to 30
    entries, interleaved by actual length rather than grouped by family
    (a fast triplet can be shorter than the next straight note down).
    UI-thread only: allocates.
*/
std::vector<Step> collectLabeledSteps (bool straight, bool triplet, bool dotted);

/**
    Index into `steps` whose lengthInQuarterNotes is nearest to
    `targetLengthInQuarterNotes` by logarithmic distance (consistent with
    snapToNearest() above) -- or -1 if `steps` is empty or the target isn't
    a usable positive length. UI-thread only (this is what a BPM-mode
    slider uses to display where a modulated/connected input currently
    sits, snapped to the nearest step, as a live read-out).
*/
int findNearestStepIndex (const std::vector<Step>& steps, double targetLengthInQuarterNotes) noexcept;

/**
    Lengths outside the three families, for rhythms that don't fit the bar
    -- a 5/16 or 7/8 cycle against 4/4. They're typed into a BPM slider's
    box (or set with "notelength" in the text view), and stay as they are
    until the slider is moved.

    isOwnLength(): whether a length is one of those: no straight, triplet
    or dotted length matches it.

    lengthToText(): its name, as a fraction of a whole note ("5/16").

    lengthFromText(): the length someone typed -- any fraction of a whole
    note, alone or with the steps' own " t" and "." ("5/16", "7/8", "1/8 t",
    "3/4."), or a number of whole notes ("3"). 0 for anything else.

    UI-thread only.
*/
bool isOwnLength (double lengthInQuarterNotes);
juce::String lengthToText (double lengthInQuarterNotes);

/** What a length is called: as the steps name it ("1/8 t"), or, for one of
    its own, as above. UI-thread only. */
juce::String nameOfLength (double lengthInQuarterNotes);
double lengthFromText (const juce::String& text);

/**
    Quarter-note length equivalent to a frequency at a given tempo -- the
    inverse of the relationship collectDurationsInSeconds() uses
    internally (L = bpm / (60 * frequencyHz)). Returns 0 if bpm or
    frequencyHz aren't usable positive numbers. For OscillatorNode's UI.
*/
double lengthInQuarterNotesFromFrequencyHz (double bpm, double frequencyHz) noexcept;

/**
    Quarter-note length equivalent to a duration in seconds at a given
    tempo (L = durationSeconds * bpm / 60). Returns 0 if bpm isn't a
    usable positive tempo. For DelayNode's UI.
*/
double lengthInQuarterNotesFromDurationSeconds (double bpm, double durationSeconds) noexcept;

/**
    Frequency (Hz) equivalent to a quarter-note length at a given tempo --
    the inverse of lengthInQuarterNotesFromFrequencyHz() above (freq =
    bpm / (60 * L)). Returns 0 if bpm or lengthInQuarterNotes aren't
    usable positive numbers. For writing a selected BPM-mode step back to
    OscillatorNode's frequency input.
*/
double frequencyHzFromLengthInQuarterNotes (double bpm, double lengthInQuarterNotes) noexcept;

/**
    Duration (seconds) equivalent to a quarter-note length at a given
    tempo -- the inverse of lengthInQuarterNotesFromDurationSeconds()
    above (duration = (60 / bpm) * L). Returns 0 if bpm or
    lengthInQuarterNotes aren't usable positive numbers. For writing a
    selected BPM-mode step back to DelayNode's time input.
*/
double durationSecondsFromLengthInQuarterNotes (double bpm, double lengthInQuarterNotes) noexcept;

} // namespace gallium::TempoSync
