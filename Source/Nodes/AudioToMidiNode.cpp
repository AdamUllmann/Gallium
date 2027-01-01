#include "AudioToMidiNode.h"

#include "../Graph/GraphEngine.h"

#include <cmath>
#include <limits>

namespace gallium
{

static_assert (AudioToMidiNode::latency >= GraphEngine::controlInterval,
               "a note can't be due before the piece its crossing is in has ended");

namespace
{
    struct ScaleInfo { const char* name; int notes; }; // a bit for each semitone above the key

    constexpr int bits (std::initializer_list<int> notes)
    {
        int b = 0;
        for (const int n : notes)
            b |= 1 << n;
        return b;
    }

    constexpr ScaleInfo scales[AudioToMidiNode::numScales] = {
        { "Any note",         0xfff },
        { "Major",            bits ({ 0, 2, 4, 5, 7, 9, 11 }) },
        { "Minor",            bits ({ 0, 2, 3, 5, 7, 8, 10 }) },
        { "Harmonic minor",   bits ({ 0, 2, 3, 5, 7, 8, 11 }) },
        { "Dorian",           bits ({ 0, 2, 3, 5, 7, 9, 10 }) },
        { "Phrygian",         bits ({ 0, 1, 3, 5, 7, 8, 10 }) },
        { "Lydian",           bits ({ 0, 2, 4, 6, 7, 9, 11 }) },
        { "Mixolydian",       bits ({ 0, 2, 4, 5, 7, 9, 10 }) },
        { "Major pentatonic", bits ({ 0, 2, 4, 7, 9 }) },
        { "Minor pentatonic", bits ({ 0, 3, 5, 7, 10 }) },
        { "Blues",            bits ({ 0, 3, 5, 6, 7, 10 }) },
    };

    constexpr const char* keyNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    // Following a pitch, in semitones and estimates (5 ms each). Another note
    // has to be this much nearer before a sung one moves to it, so a wavering
    // voice stays where it is.
    constexpr double stickiness = 0.3;
    constexpr int estimatesToStart = 2, estimatesToMove = 4;

    // And it waits while the voice slides (moves further than this in two
    // estimates), or a slide would play every note on the way; but not for
    // longer than this, enough for the 0.1 s or so a voice takes from one
    // note to the next.
    constexpr double sliding = 0.2;
    constexpr int longestWait = 24;

    // In Tune moves to another note once Heard is this far past the middle of
    // the two, in semitones: enough for a pitch right on the edge to stay put.
    constexpr double pastTheMiddle = 0.2;

    // With no clear pitch in a sound for this many estimates (a long S, or a sound
    // too low to follow), there's nothing to tune: In Tune says what Heard does.
    constexpr int estimatesToLose = 20;

    constexpr double picturedSeconds = 2.0;
}

AudioToMidiNode::AudioToMidiNode (juce::String nodeId)
    : Node (std::move (nodeId), "Audio to MIDI"),
      audioInput (addSignalInput ("In")),
      thresholdInput (addInput ("Threshold")),
      noteInput (addInput ("Note")),
      velocityInput (addInput ("Velocity")),
      midiOutput (addOutput ("MIDI", SignalKind::midi)),
      pitchOutput (addOutput ("Pitch", SignalKind::value)),
      gateOutput (addOutput ("Gate", SignalKind::value)),
      velocityOutput (addOutput ("Velocity", SignalKind::value)),
      noteOutput (addOutput ("Note", SignalKind::value)),
      heardOutput (addOutput ("Heard", SignalKind::value)),
      inTuneOutput (addOutput ("In Tune", SignalKind::value))
{
    midiOutput.midiData = &state;
    thresholdInput.constantValue = defaultThresholdDb;
    noteInput.constantValue = 60.0f;
    velocityInput.constantValue = 0.8f;
}

void AudioToMidiNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);
    events.ensureSize (1024);
    holdSamples = juce::jmax (1, juce::roundToInt (0.020 * newSampleRate));
    shortestSamples = juce::jmax (1, juce::roundToInt (0.001 * newSampleRate));
    heardDelay = juce::jmax (1, juce::roundToInt (heardLatency * newSampleRate));
    longestGap = juce::jmax (1, juce::roundToInt (5.0 * PitchFinder::interval * newSampleRate));
    columnSamples = juce::jmax (1, juce::roundToInt (picturedSeconds * newSampleRate / numColumns));
    finder.prepare (newSampleRate);
}

void AudioToMidiNode::reset()
{
    state.reset();
    clock = 0;
    numPending = 0;
    sounding = -1;
    above = false;
    quietFor = 0;
    sinceChange = 1 << 30;
    finder.reset();
    forgetPitch();
    numEstimates = 0;
    heard = inTune = inTuneFrom = inTuneTo = 0.0;
    tunedKey = -1;
    lost = false;
    unclearFor = 0;
    lastNote = 60;
    lastVelocity = 0.0f;
    noteShown.store (-1, std::memory_order_relaxed);
    heardShown.store (-1.0f, std::memory_order_relaxed);
}

// -- Keys and scales ----------------------------------------------------------------

juce::String AudioToMidiNode::scaleName (Scale s)
{
    return scales[juce::jlimit (0, numScales - 1, (int) s)].name;
}

juce::String AudioToMidiNode::scaleToText (Scale s)
{
    return s == Scale::any ? juce::String ("any") : scaleName (s).toLowerCase().removeCharacters (" ");
}

bool AudioToMidiNode::scaleFromText (const juce::String& text, Scale& result)
{
    const auto wanted = text.toLowerCase().removeCharacters (" -_");
    for (int i = 0; i < numScales; ++i)
        if (wanted == scaleToText ((Scale) i) || (i == 0 && wanted == "anynote"))
        {
            result = (Scale) i;
            return true;
        }
    return false;
}

juce::String AudioToMidiNode::keyName (int k)
{
    return keyNames[juce::jlimit (0, 11, k)];
}

int AudioToMidiNode::keyFromText (const juce::String& text)
{
    const auto wanted = text.trim().toUpperCase();
    for (int k = 0; k < 12; ++k)
        if (wanted == keyNames[k])
            return k;
    static constexpr const char* flats[5] = { "DB", "EB", "GB", "AB", "BB" };
    static constexpr int flatKeys[5] = { 1, 3, 6, 8, 10 };
    for (int i = 0; i < 5; ++i)
        if (wanted == flats[i])
            return flatKeys[i];
    return -1;
}

int AudioToMidiNode::nearestInScale (double note, int k, Scale s, int highest) noexcept
{
    note = std::isfinite (note) ? juce::jlimit (0.0, (double) highest, note) : 60.0;
    const int around = (int) std::floor (note + 0.5);

    int best = around;
    double nearest = 1.0e9;
    for (int n = juce::jmax (0, around - 6); n <= juce::jmin (highest, around + 6); ++n)
        if (isInScale (n, k, s))
            if (const double distance = std::abs (n - note); distance < nearest - 1.0e-6)
            {
                nearest = distance;
                best = n;
            }
    return best;
}

bool AudioToMidiNode::isInScale (int note, int k, Scale s) noexcept
{
    return ((scales[juce::jlimit (0, numScales - 1, (int) s)].notes >> ((note - k + 120) % 12)) & 1) != 0;
}

// -- Heard, and In Tune ------------------------------------------------------------------

void AudioToMidiNode::remember (double hz, juce::int64 at, juce::int64 now) noexcept
{
    bool slides = false;
    if (numEstimates > 0)
    {
        const auto& last = estimates[(size_t) numEstimates - 1];
        if (at <= last.at)
            return; // a longer look than the last one, so an older pitch
        const bool goesOn = at - last.at <= longestGap;
        slides = goesOn && std::abs (std::log2 (hz / last.hz)) < 2.0 / 12.0;
        if (! slides)
        {
            // The start of a sound counts from as soon as it can. A leap came some
            // time before the middle of the stretch it was heard in: about halfway.
            const auto soonest = juce::jmin (at, now - heardDelay);
            at = juce::jmax (last.at + 1, goesOn ? (soonest + at) / 2 : soonest);
        }
    }
    if (numEstimates == (int) estimates.size())
    {
        std::copy (estimates.begin() + 1, estimates.end(), estimates.begin());
        --numEstimates;
    }
    estimates[(size_t) numEstimates++] = { at, hz, slides };
}

void AudioToMidiNode::updateHeard (juce::int64 at) noexcept
{
    bool newSound = heard <= 0.0;
    int passed = 0;
    while (passed + 1 < numEstimates && estimates[(size_t) passed + 1].at <= at)
        newSound = ! estimates[(size_t) ++passed].slides || newSound;
    if (passed > 0)
    {
        std::copy (estimates.begin() + passed, estimates.begin() + numEstimates, estimates.begin());
        numEstimates -= passed;
    }

    const auto& now = estimates[0];
    double hz = now.hz;
    if (numEstimates > 1 && estimates[1].slides && at > now.at)
        hz += (estimates[1].hz - now.hz) * (double) (at - now.at) / (double) (estimates[1].at - now.at);
    heard = hz;
    updateInTune (newSound);
}

void AudioToMidiNode::updateInTune (bool newSound) noexcept
{
    const int k = key.load (std::memory_order_relaxed);
    const auto s = scale.load (std::memory_order_relaxed);
    if (! newSound && k == tunedKey && s == tunedScale && heard > inTuneFrom && heard < inTuneTo)
        return;

    tunedKey = k;
    tunedScale = s;
    const int note = nearestInScale (69.0 + 12.0 * std::log2 (heard / 440.0), k, s, 144); // sounds go higher than MIDI's 127
    int below = note - 1, above = note + 1;
    while (! isInScale (below, k, s)) --below;
    while (! isInScale (above, k, s)) ++above;
    const auto hz = [] (double n) { return 440.0 * std::exp2 ((n - 69.0) / 12.0); };
    inTune = hz (note);
    inTuneFrom = hz (0.5 * (below + note) - pastTheMiddle);
    inTuneTo = hz (0.5 * (note + above) + pastTheMiddle);
}

// -- Notes -----------------------------------------------------------------------------

int AudioToMidiNode::samplesToNextNote (const TransportState& transport) const noexcept
{
    juce::ignoreUnused (transport);
    if (numPending == 0)
        return std::numeric_limits<int>::max();
    return (int) juce::jlimit ((juce::int64) 0, (juce::int64) 1000000, pending[0].due - clock);
}

void AudioToMidiNode::queue (juce::int64 due, bool on, int note) noexcept
{
    if (numPending < (int) pending.size())
        pending[(size_t) numPending++] = { due, on, note };
}

void AudioToMidiNode::apply (const Change& change, const BlockContext& ctx)
{
    if (sounding >= 0)
        events.addEvent (juce::MidiMessage::noteOff (1, sounding), 0);
    sounding = -1;

    if (! change.on)
        return;

    const float v = velocityInput.resolve (ctx)[0];
    const int velocity = std::isfinite (v) ? juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 127.0f) : 0;
    if (velocity <= 0)
        return;

    sounding = change.note >= 0 ? change.note
                                : nearestInScale ((double) noteInput.resolve (ctx)[0], key.load (std::memory_order_relaxed),
                                                  scale.load (std::memory_order_relaxed));
    events.addEvent (juce::MidiMessage::noteOn (1, sounding, (juce::uint8) velocity), 0);
    columnStarts = true;
}

void AudioToMidiNode::heardPitch (double hz, juce::int64 due) noexcept
{
    const double note = 69.0 + 12.0 * std::log2 (hz / 440.0);
    const int nearest = nearestInScale (note, key.load (std::memory_order_relaxed), scale.load (std::memory_order_relaxed));
    const double before = heardNotes[0], beforeThat = heardNotes[1];
    heardNotes = { note, before };
    ++numHeard;

    if (chosen < 0)
    {
        // The start of a sound: two estimates that agree.
        if (numHeard > 1 && std::abs (note - before) >= 0.5)
            numHeard = 1;
        if (numHeard >= estimatesToStart)
            choose (nearest, due);
        return;
    }

    if (nearest == chosen || std::abs (note - chosen) <= std::abs (note - nearest) + stickiness)
    {
        away = 0;
        return;
    }
    ++away;
    const bool settled = numHeard > 2 && std::abs (note - before) < sliding && std::abs (note - beforeThat) < sliding;
    if ((settled && away >= estimatesToMove) || away >= longestWait)
        choose (nearest, due);
}

void AudioToMidiNode::choose (int note, juce::int64 due) noexcept
{
    chosen = note;
    away = 0;
    queue (due, true, note);
}

void AudioToMidiNode::forgetPitch() noexcept
{
    chosen = -1;
    away = numHeard = 0;
}

void AudioToMidiNode::process (const BlockContext& ctx)
{
    events.clear();

    // What's due as this piece starts.
    int done = 0;
    while (done < numPending && pending[(size_t) done].due <= clock)
        apply (pending[(size_t) done++], ctx);
    if (done > 0)
    {
        std::copy (pending.begin() + done, pending.begin() + numPending, pending.begin());
        numPending -= done;
    }
    state.processBlock (events);

    // -- Listening --
    const float* in = audioInput.resolve (ctx);
    const float* threshold = thresholdInput.resolve (ctx);
    float* heardOut = heardOutput.buffer.getWritePointer (0);
    float* inTuneOut = inTuneOutput.buffer.getWritePointer (0);
    const bool following = followPitch.load (std::memory_order_relaxed);
    const bool inDb = measure.load (std::memory_order_relaxed) == Measure::level;
    const float untilHeard = MidiState::noteNumberToFrequencyHz (lastNote, 0.0f); // in tune, for now
    const bool byLevel = inDb || following; // a pitch comes from a wave, which is below any value half the time
    const bool isOff = off.load (std::memory_order_relaxed); // then it hears nothing

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        const float x = std::isfinite (in[i]) ? in[i] : 0.0f;
        const juce::int64 due = clock + i + latency;

        bool now = above;
        if (byLevel)
        {
            if (! juce::exactlyEqual (threshold[i], cachedThreshold) || cachedInDb != inDb)
            {
                cachedThreshold = threshold[i];
                cachedInDb = inDb;
                cachedGain = inDb ? juce::Decibels::decibelsToGain (cachedThreshold, -200.0f) : juce::jmax (1.0e-6f, cachedThreshold);
            }
            const float level = std::abs (x);
            if (level > cachedGain)
                now = true;
            quietFor = level > cachedGain * (above ? 0.7079f : 1.0f) ? 0 : quietFor + 1;
            if (above && quietFor >= holdSamples)
                now = false;
        }
        else
        {
            // Crossed faster than this by a sound, it would play notes
            // faster than anything could follow.
            if (sinceChange >= shortestSamples)
                now = x > threshold[i];
        }
        sinceChange = juce::jmin (sinceChange + 1, 1 << 30);
        now = now && ! isOff;

        if (now != above)
        {
            above = now;
            quietFor = 0;
            sinceChange = 0;
            if (! following || ! above) // following, it starts once there's a pitch
                queue (due, above, -1);
            forgetPitch();
        }

        if (following && finder.push (x))
        {
            const double hz = finder.getHz();
            if (hz > 0.0 && above)
            {
                remember (hz, clock + i - juce::roundToInt (finder.getAge() * getSampleRate()), clock + i);
                unclearFor = 0;
                lost = false;
                heardPitch (hz, due);
            }
            else
            {
                numHeard = 0;
                if (++unclearFor > 10)
                    heardShown.store (-1.0f, std::memory_order_relaxed);
                lost = lost || (above && unclearFor > estimatesToLose);
            }
        }
        if (following && numEstimates > 0)
            updateHeard (clock + i - heardDelay);
        heardOut[i] = heard > 0.0 ? (float) heard : untilHeard;
        inTuneOut[i] = heard > 0.0 && ! lost ? (float) inTune : heardOut[i];

        addToPicture (x);
    }
    if (following && unclearFor == 0 && heard > 0.0)
        heardShown.store ((float) (69.0 + 12.0 * std::log2 (heard / 440.0)), std::memory_order_relaxed);
    else if (! following)
        heardShown.store (-1.0f, std::memory_order_relaxed);
    thresholdShown.store (threshold[ctx.numSamples - 1], std::memory_order_relaxed);
    noteShown.store (sounding, std::memory_order_relaxed);

    // -- Values, as a MIDI In gives them --
    const bool noteHeld = state.isNoteHeld();
    if (noteHeld)
    {
        lastNote = state.getCurrentNote();
        lastVelocity = state.getVelocity();
    }
    const auto fill = [&ctx] (OutputPort& out, float value)
    {
        juce::FloatVectorOperations::fill (out.buffer.getWritePointer (0), value, ctx.numSamples);
    };
    fill (midiOutput, noteHeld ? 1.0f : 0.0f);
    fill (pitchOutput, MidiState::noteNumberToFrequencyHz (lastNote, 0.0f));
    fill (gateOutput, noteHeld ? 1.0f : 0.0f);
    fill (velocityOutput, lastVelocity);
    fill (noteOutput, (float) lastNote);

    clock += ctx.numSamples;
}

// -- For the editor --------------------------------------------------------------------

void AudioToMidiNode::addToPicture (float x) noexcept
{
    columnLow = inColumn == 0 ? x : juce::jmin (columnLow, x);
    columnHigh = inColumn == 0 ? x : juce::jmax (columnHigh, x);
    columnNote = columnNote || sounding >= 0;
    if (++inColumn < columnSamples)
        return;

    const auto count = columnCount.load (std::memory_order_relaxed);
    const auto at = (size_t) (count % (juce::uint32) numColumns);
    lows[at].store (columnLow, std::memory_order_relaxed);
    highs[at].store (columnHigh, std::memory_order_relaxed);
    marks[at].store ((juce::uint8) ((columnNote ? 1 : 0) | (columnStarts ? 2 : 0)), std::memory_order_relaxed);
    columnCount.store (count + 1, std::memory_order_release);
    inColumn = 0;
    columnNote = columnStarts = false;
}

AudioToMidiNode::Column AudioToMidiNode::getColumn (int age) const noexcept
{
    const auto count = columnCount.load (std::memory_order_acquire);
    if (! juce::isPositiveAndBelow (age, numColumns) || (juce::uint32) age >= count)
        return {};
    const auto at = (size_t) ((count - 1 - (juce::uint32) age) % (juce::uint32) numColumns);
    const auto mark = marks[at].load (std::memory_order_relaxed);
    return { lows[at].load (std::memory_order_relaxed), highs[at].load (std::memory_order_relaxed), (mark & 1) != 0, (mark & 2) != 0 };
}

} // namespace gallium
