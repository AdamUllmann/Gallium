#include "ArpeggiatorNode.h"

#include "../Graph/TempoSync.h"
#include "../Graph/TransportState.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gallium
{

namespace
{
    // A note is due once it's within this of a piece's start, in samples. The
    // position is worked out afresh from the host's block, so the same moment
    // can come out a hair either side of a whole sample.
    constexpr double dueSamples = 2.0e-3, roundingSamples = 1.0e-3;

    // A move this big, in steps, is the host jumping (a loop, a click
    // somewhere else in the song) and not a tempo change or rounding.
    constexpr double jumpInSteps = 0.25;

    constexpr double chordWaitSeconds = 0.025;

    const MidiState noNotes; // at file scope so it's made at startup: making one allocates

    double quartersPerSample (double bpm, double sampleRate) noexcept
    {
        return (bpm > 0.0 ? bpm : 120.0) / (60.0 * juce::jmax (1.0, sampleRate));
    }

    juce::int64 floorDiv (juce::int64 a, juce::int64 b) noexcept
    {
        const auto q = a / b;
        return a % b != 0 && (a < 0) != (b < 0) ? q - 1 : q;
    }

    int floorMod (juce::int64 a, juce::int64 b) noexcept { return (int) (a - floorDiv (a, b) * b); }

    /** A number that looks random but is always the same for the same `x`. */
    juce::uint64 scramble (juce::uint64 x) noexcept
    {
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    }

    int withinMidi (int note) noexcept
    {
        while (note > 127)
            note -= 12;
        return juce::jmax (0, note);
    }
}

ArpeggiatorNode::ArpeggiatorNode (juce::String nodeId)
    : Node (std::move (nodeId), "Arpeggiator"),
      midiInput (addMidiInput()),
      rateInput (addInput ("Rate")),
      gateInput (addInput ("Gate")),
      swingInput (addInput ("Swing")),
      octavesInput (addInput ("Octaves")),
      densityInput (addInput ("Density")),
      midiOutput (addOutput ("MIDI", SignalKind::midi)),
      pitchOutput (addOutput ("Pitch", SignalKind::value)),
      gateOutput (addOutput ("Gate", SignalKind::value)),
      velocityOutput (addOutput ("Velocity", SignalKind::value)),
      noteOutput (addOutput ("Note", SignalKind::value))
{
    midiOutput.midiData = &state;
    rateInput.constantValue = 4.0f; // 1/16
    gateInput.constantValue = 0.8f;
    swingInput.constantValue = 0.0f;
    octavesInput.constantValue = 1.0f;
    densityInput.constantValue = 1.0f;

    for (auto& v : velocities)
        v.store (100, std::memory_order_relaxed);
}

void ArpeggiatorNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);
    events.ensureSize (4096); // more than every note it can hold going off and on at once
}

void ArpeggiatorNode::reset()
{
    state.reset();
    clock = gridStart = 0.0;
    wasPlaying = running = false;
    nextLine = patternLine = 0;
    sinceStep = 1.0e9;
    numKeys = numSounding = 0;
    waitingRows = 0;
    lastNote = 60;
    lastVelocity = 0.0f;
    currentStep.store (-1, std::memory_order_relaxed);
    heldShown.store (0, std::memory_order_relaxed);
}

// -- Settings ------------------------------------------------------------------------

int ArpeggiatorNode::getNote (int step, int row) const noexcept
{
    if (! juce::isPositiveAndBelow (step, maxSteps) || ! juce::isPositiveAndBelow (row, numRows))
        return 0;
    return cells[(size_t) step][(size_t) row].load (std::memory_order_relaxed);
}

void ArpeggiatorNode::setNote (int step, int row, int length) noexcept
{
    if (juce::isPositiveAndBelow (step, maxSteps) && juce::isPositiveAndBelow (row, numRows))
        cells[(size_t) step][(size_t) row].store ((juce::uint8) juce::jlimit (0, maxSteps, length), std::memory_order_relaxed);
}

void ArpeggiatorNode::clearPattern() noexcept
{
    for (auto& step : cells)
        for (auto& cell : step)
            cell.store (0, std::memory_order_relaxed);
}

bool ArpeggiatorNode::hasPattern() const noexcept
{
    for (auto& step : cells)
        for (auto& cell : step)
            if (cell.load (std::memory_order_relaxed) != 0)
                return true;
    return false;
}

int ArpeggiatorNode::getStepVelocity (int step) const noexcept
{
    return juce::isPositiveAndBelow (step, maxSteps) ? velocities[(size_t) step].load (std::memory_order_relaxed) : 0;
}

void ArpeggiatorNode::setStepVelocity (int step, int percent) noexcept
{
    if (juce::isPositiveAndBelow (step, maxSteps))
        velocities[(size_t) step].store ((juce::uint8) juce::jlimit (0, 100, percent), std::memory_order_relaxed);
}

bool ArpeggiatorNode::playsAt (double howDense, int step) const noexcept
{
    const auto hasNotes = [this] (int s)
    {
        if (getStepVelocity (s) <= 0)
            return false;
        bool any = getShape() != Shape::pattern;
        for (int r = 0; r < numRows && ! any; ++r)
            any = getNote (s, r) > 0;
        return any;
    };
    // The step's number with its bits the other way round: halfway through
    // comes before a quarter, a quarter before an eighth.
    const auto offTheBeat = [] (int s) { return (s & 1) << 4 | (s & 2) << 2 | (s & 4) | (s & 8) >> 2 | (s & 16) >> 4; };

    if (! hasNotes (step))
        return false;
    if (howDense >= 1.0)
        return true;

    int all = 0, ahead = 0;
    const int level = getStepVelocity (step);
    for (int s = 0; s < getSteps(); ++s)
        if (hasNotes (s))
        {
            ++all;
            const int other = getStepVelocity (s);
            if (other > level || (other == level && offTheBeat (s) < offTheBeat (step)))
                ++ahead;
        }
    return ahead < juce::jmax (1, juce::roundToInt (howDense * all));
}

int ArpeggiatorNode::countPlayedSteps (int end) const noexcept
{
    int count = 0;
    for (int s = 0; s < end; ++s)
        count += getStepVelocity (s) > 0 ? 1 : 0;
    return count;
}

double ArpeggiatorNode::rateForLength (double quarterNotes) noexcept
{
    return std::log2 (4.0 / juce::jmax (1.0e-6, quarterNotes));
}

double ArpeggiatorNode::lengthForRate (double rate) noexcept
{
    // Every note length, and any simple fraction of a bar, is a whole number
    // of 192nds of a quarter note. Rate can't hold a triplet's exactly, and
    // over a long song that would add up to steps landing off the grid.
    const double units = 192.0 * 4.0 * std::exp2 (-juce::jlimit (-6.0, 9.0, rate));
    const double whole = std::round (units);
    return (whole >= 1.0 && std::abs (units - whole) <= 2.0e-6 * units ? whole : units) / 192.0;
}

double ArpeggiatorNode::stepLengthNow (const BlockContext& ctx) noexcept
{
    const double rate = (double) rateInput.resolve (ctx)[0];
    const auto mode = rateInput.mode.load (std::memory_order_relaxed);
    const bool byHand = mode == InputSourceMode::constant;
    const bool straight = syncStraight.load (std::memory_order_relaxed),
               triplet = syncTriplet.load (std::memory_order_relaxed),
               dotted = syncDotted.load (std::memory_order_relaxed);
    const int families = byHand ? 0 : 8 + (straight ? 1 : 0) + (triplet ? 2 : 0) + (dotted ? 4 : 0);

    if (families == cachedFamilies && juce::exactlyEqual (rate, cachedRate))
        return cachedLength;

    double length = lengthForRate (rate);
    if (! byHand)
    {
        double lengths[TempoSync::maxCandidates];
        const int count = TempoSync::collectLengthsInQuarterNotes (straight, triplet, dotted, lengths);
        length = lengthForRate (rateForLength (TempoSync::snapToNearest (length, lengths, count)));
    }

    cachedFamilies = families;
    cachedRate = rate;
    cachedLength = length;
    return length;
}

// -- As text -------------------------------------------------------------------------

juce::String ArpeggiatorNode::patternToText() const
{
    int count = getSteps();
    for (int s = count; s < maxSteps; ++s) // kept, though they don't play until there are more steps
        for (int r = 0; r < numRows; ++r)
            if (getNote (s, r) > 0)
                count = s + 1;

    juce::StringArray words;
    for (int s = 0; s < count; ++s)
    {
        juce::StringArray notes;
        for (int r = 0; r < numRows; ++r)
            if (const int length = getNote (s, r); length > 0)
                notes.add (juce::String (r + 1) + (length > 1 ? ":" + juce::String (length) : juce::String()));
        words.add (notes.isEmpty() ? juce::String ("-") : notes.joinIntoString ("+"));
    }
    return words.joinIntoString (" ");
}

bool ArpeggiatorNode::patternFromText (const juce::String& text)
{
    const auto words = juce::StringArray::fromTokens (text.trim(), " \t\r\n", {});
    std::array<std::array<int, numRows>, maxSteps> read {};
    int step = 0;
    for (const auto& word : words)
    {
        if (word.isEmpty())
            continue;
        if (step >= maxSteps || ! word.containsOnly ("0123456789:+-"))
            return false;
        if (word != "-")
            for (const auto& note : juce::StringArray::fromTokens (word, "+", {}))
            {
                const int row = note.upToFirstOccurrenceOf (":", false, false).getIntValue();
                const int length = note.containsChar (':') ? note.fromFirstOccurrenceOf (":", false, false).getIntValue() : 1;
                if (row < 1 || row > numRows || length < 1 || length > maxSteps)
                    return false;
                read[(size_t) step][(size_t) (row - 1)] = length;
            }
        ++step;
    }

    for (int s = 0; s < maxSteps; ++s)
        for (int r = 0; r < numRows; ++r)
            setNote (s, r, read[(size_t) s][(size_t) r]);
    if (step > 0)
        setSteps (step);
    return true;
}

juce::String ArpeggiatorNode::velocitiesToText() const
{
    int count = getSteps();
    for (int s = count; s < maxSteps; ++s)
        if (getStepVelocity (s) != 100)
            count = s + 1;

    juce::StringArray words;
    for (int s = 0; s < count; ++s)
        words.add (juce::String (getStepVelocity (s)));
    return words.joinIntoString (" ");
}

bool ArpeggiatorNode::velocitiesFromText (const juce::String& text)
{
    if (! text.containsOnly ("0123456789 \t\r\n"))
        return false;

    int step = 0;
    for (const auto& word : juce::StringArray::fromTokens (text.trim(), " \t\r\n", {}))
        if (word.isNotEmpty())
            setStepVelocity (step++, word.getIntValue());
    for (; step < maxSteps; ++step)
        setStepVelocity (step, 100);
    return true;
}

juce::String ArpeggiatorNode::shapeName (Shape s)
{
    switch (s)
    {
        case Shape::up:       return "Up";
        case Shape::down:     return "Down";
        case Shape::upDown:   return "Up and down";
        case Shape::asPlayed: return "As played";
        case Shape::random:   return "Random";
        case Shape::pattern:  return "Pattern";
    }
    return "Up";
}

juce::String ArpeggiatorNode::shapeToText (Shape s)
{
    return s == Shape::upDown ? "updown" : shapeName (s).toLowerCase().removeCharacters (" ");
}

bool ArpeggiatorNode::shapeFromText (const juce::String& text, Shape& result)
{
    const auto wanted = text.toLowerCase().removeCharacters (" -_/");
    for (int i = 0; i < numShapes; ++i)
        if (wanted == shapeToText ((Shape) i))
        {
            result = (Shape) i;
            return true;
        }
    return false;
}

// -- Which note ----------------------------------------------------------------------

int ArpeggiatorNode::noteForRow (const int* sortedNotes, int numNotes, int row) noexcept
{
    // With one key every row is an octave, and eight octaves is too far: they start over after four.
    return numNotes > 0 ? sortedNotes[row % numNotes] + 12 * ((row / numNotes) % maxOctaves) : -1;
}

int ArpeggiatorNode::shapeIndex (Shape s, juce::int64 position, int count) noexcept
{
    if (count <= 1)
        return 0;
    switch (s)
    {
        case Shape::down:
            return count - 1 - floorMod (position, count);
        case Shape::upDown:
        {
            const int there = floorMod (position, 2 * count - 2); // the ends play once each time
            return there < count ? there : 2 * count - 2 - there;
        }
        case Shape::up:
        case Shape::asPlayed:
        case Shape::random:
        case Shape::pattern:
        default:
            return floorMod (position, count);
    }
}

int ArpeggiatorNode::randomIndex (juce::int64 line, int count) noexcept
{
    const auto pick = [] (juce::int64 l, int choices) { return (int) (scramble ((juce::uint64) l) % (juce::uint64) choices); };
    if (count <= 2)
        return count == 2 ? pick (line, 2) : 0;
    if ((line & 1) == 0)
        return pick (line, count);

    // An odd line picks from whatever its neighbours didn't.
    const int before = pick (line - 1, count), after = pick (line + 1, count);
    const int low = juce::jmin (before, after), high = juce::jmax (before, after);
    int index = pick (line, low == high ? count - 1 : count - 2);
    if (index >= low)
        ++index;
    if (low != high && index >= high)
        ++index;
    return index;
}

int ArpeggiatorNode::noteForStep (juce::int64 position, juce::int64 line, int& key) const noexcept
{
    const auto s = getShape();
    const int count = numKeys * octaves;
    const int index = s == Shape::random ? randomIndex (line, count) : shapeIndex (s, position, count);
    key = (s == Shape::asPlayed ? played : sorted)[(size_t) (index % numKeys)];
    return withinMidi (key + 12 * (index / numKeys));
}

int ArpeggiatorNode::getHeldNotes (std::array<int, numRows>& notes) const noexcept
{
    const auto packed = heldShown.load (std::memory_order_relaxed);
    int count = 0;
    for (int i = 0; i < numRows; ++i)
        if (const int byte = (int) ((packed >> (8 * i)) & 0xff); byte > 0)
            notes[(size_t) count++] = byte - 1;
    return count;
}

void ArpeggiatorNode::showKeys() noexcept
{
    juce::uint64 packed = 0;
    for (int i = 0; i < juce::jmin (numKeys, (int) numRows); ++i)
        packed |= (juce::uint64) (sorted[(size_t) i] + 1) << (8 * i);
    heldShown.store (packed, std::memory_order_relaxed);
}

// -- When ------------------------------------------------------------------------------

double ArpeggiatorNode::lineTime (juce::int64 line) const noexcept
{
    return gridStart + ((double) line + ((line & 1) != 0 ? 0.5 * swing : 0.0)) * stepLength;
}

juce::int64 ArpeggiatorNode::lineAt (double position, double tolerance) const noexcept
{
    // The last line at or before `position`.
    auto line = (juce::int64) std::floor ((position + tolerance - gridStart) / stepLength);
    if (lineTime (line + 1) <= position + tolerance)
        ++line;
    if (lineTime (line) > position + tolerance)
        --line; // a late one, with swing
    return line;
}

juce::int64 ArpeggiatorNode::nextLineFrom (double position, double tolerance) const noexcept
{
    // The first line no more than `tolerance` before `position`.
    const auto line = lineAt (position, 0.0);
    return lineTime (line) >= position - tolerance ? line : line + 1;
}

juce::int64 ArpeggiatorNode::nearestLine (double position) const noexcept
{
    const auto line = lineAt (position, 0.0);
    return position - lineTime (line) <= lineTime (line + 1) - position ? line : line + 1;
}

int ArpeggiatorNode::samplesToNextNote (const TransportState& transport) const noexcept
{
    if (! running)
        return std::numeric_limits<int>::max();

    double position = clock;
    if (transport.isPlaying)
    {
        position = transport.ppqPosition;
        if (! wasPlaying || std::abs (position - clock) > jumpInSteps * stepLength)
            return 0; // where the steps are now has yet to be worked out
    }

    double next = lineTime (nextLine) - position;
    for (int i = 0; i < numSounding; ++i)
        next = juce::jmin (next, sounding[(size_t) i].left);
    if (waitingRows != 0)
        next = juce::jmin (next, waitLeft);

    const double samples = next / quartersPerSample (transport.bpm, sampleRate);
    if (samples <= dueSamples)
        return 0;
    return samples > 1.0e6 ? 1000000 : juce::jmax (1, (int) std::ceil (samples - roundingSamples));
}

// -- Playing -----------------------------------------------------------------------------

bool ArpeggiatorNode::readKeys (const MidiState* in) noexcept
{
    const int before = numKeys;
    bool same = true, allNew = true;
    numKeys = 0;

    if (in != nullptr)
        for (const int note : in->getHeldNotes())
        {
            if (! juce::isPositiveAndBelow (note, 128) || numKeys >= (int) played.size())
                continue;
            auto& slot = played[(size_t) numKeys++];
            same = same && slot == note;
            slot = note;
            keyVelocity[(size_t) note] = juce::jmax (1, in->getVelocityOf (note));
            allNew = allNew && in->wasPressed (note);
        }

    if (! same || numKeys != before)
    {
        std::copy_n (played.begin(), numKeys, sorted.begin());
        std::sort (sorted.begin(), sorted.begin() + numKeys);
        showKeys();
    }

    // A new chord: nothing held is left over from before.
    return numKeys > 0 && (allNew || ! running);
}

void ArpeggiatorNode::endNote (int index)
{
    events.addEvent (juce::MidiMessage::noteOff (1, sounding[(size_t) index].note), 0);
    sounding[(size_t) index] = sounding[(size_t) --numSounding];
}

void ArpeggiatorNode::endAllNotes()
{
    while (numSounding > 0)
        endNote (numSounding - 1);
}

void ArpeggiatorNode::startNote (int note, double endPosition, double position, double perSample, int velocity)
{
    for (int i = 0; i < numSounding; ++i)
        if (sounding[(size_t) i].note == note)
        {
            endNote (i); // struck again
            break;
        }
    if (numSounding >= (int) sounding.size())
        endNote (0);

    events.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, velocity)), 0);
    sounding[(size_t) numSounding++] = { note, juce::jmax (perSample, gate * (endPosition - position)) };
}

void ArpeggiatorNode::playStep (juce::int64 line, double position, double perSample, bool chordMayStillArrive)
{
    const int numSteps = getSteps();
    const int step = floorMod (line - patternLine, numSteps);
    const auto round = floorDiv (line - patternLine, numSteps);
    const auto roundStart = round * countPlayedSteps (numSteps);

    sinceStep = 0.0;
    waitingRows = 0;
    currentStep.store (step, std::memory_order_relaxed);
    shapePositionShown.store (roundStart, std::memory_order_relaxed);

    // Random goes by the line of the song, so it's the same at every playback.
    const auto songLine = line + (juce::int64) std::llround (gridStart / stepLength);
    firstLineShown.store (songLine - step, std::memory_order_relaxed);

    if (! playsAt (density, step))
        return; // a rest, or thinned out

    const int level = getStepVelocity (step);
    if (getShape() != Shape::pattern)
    {
        int key = 0;
        const int note = noteForStep (roundStart + countPlayedSteps (step), songLine, key);
        startNote (note, lineTime (line + 1), position, perSample, juce::roundToInt (keyVelocity[(size_t) key] * level / 100.0));
        return;
    }

    // Notes that start together have one velocity between them (see
    // MidiState::getVelocity()): the hardest-struck key's.
    int velocity = 0;
    for (int row = 0; row < numRows; ++row)
        if (getNote (step, row) > 0)
            velocity = juce::jmax (velocity, keyVelocity[(size_t) sorted[(size_t) (row % numKeys)]]);

    const int octave = 12 * floorMod (round, octaves);
    for (int row = 0; row < numRows; ++row)
    {
        const int length = juce::jmin (getNote (step, row), numSteps - step);
        if (length <= 0)
            continue;
        if (row >= numKeys && chordMayStillArrive)
        {
            waitingRows |= 1u << row;
            continue;
        }
        startNote (withinMidi (noteForRow (sorted.data(), numKeys, row) + octave), lineTime (line + length),
                   position, perSample, juce::roundToInt (velocity * level / 100.0));
    }

    waitingLine = line;
    waitLeft = chordWaitSeconds * perSample * sampleRate;
}

void ArpeggiatorNode::playWaitingRows (double position, double perSample, bool wrap)
{
    const int numSteps = getSteps();
    const int step = floorMod (waitingLine - patternLine, numSteps);
    const int octave = 12 * floorMod (floorDiv (waitingLine - patternLine, numSteps), octaves);
    const auto noteOf = [&] (int row) { return withinMidi (noteForRow (sorted.data(), numKeys, row) + octave); };
    const auto isSounding = [this] (int note)
    {
        for (int i = 0; i < numSounding; ++i)
            if (sounding[(size_t) i].note == note)
                return true;
        return false;
    };

    for (int row = 0; row < numRows; ++row)
    {
        if (((waitingRows >> row) & 1u) == 0 || (row >= numKeys && ! wrap))
            continue;
        waitingRows &= ~(1u << row);

        // Its own note, or, if a key that came first turned out to be that
        // one, the note the key was standing in for.
        int from = row;
        if (isSounding (noteOf (row)))
        {
            from = -1;
            for (int r = 0; r < juce::jmin (numKeys, (int) numRows) && from < 0; ++r)
                if (getNote (step, r) > 0 && ! isSounding (noteOf (r)))
                    from = r;
        }
        if (from < 0)
            continue;

        const int length = juce::jmin (getNote (step, from), numSteps - step);
        if (length > 0)
            startNote (noteOf (from), lineTime (waitingLine + length), position, perSample,
                       juce::roundToInt (keyVelocity[(size_t) sorted[(size_t) (from % numKeys)]] * getStepVelocity (step) / 100.0));
    }
}

void ArpeggiatorNode::process (const BlockContext& ctx)
{
    const TransportState stopped {};
    const auto& transport = ctx.transport != nullptr ? *ctx.transport : stopped;
    const double perSample = quartersPerSample (transport.bpm, ctx.sampleRate);
    const double due = dueSamples * perSample;

    events.clear();

    const double newLength = stepLengthNow (ctx);
    const bool lengthChanged = ! juce::exactlyEqual (newLength, stepLength);
    stepLength = newLength;
    gate = juce::jlimit ((double) minGate, (double) maxGate, (double) gateInput.resolve (ctx)[0]);
    swing = juce::jlimit (0.0, 1.0, (double) swingInput.resolve (ctx)[0]);
    octaves = juce::jlimit (1, maxOctaves, juce::roundToInt (octavesInput.resolve (ctx)[0]));
    density = juce::jlimit (0.0, 1.0, (double) densityInput.resolve (ctx)[0]);
    densityShown.store ((float) density, std::memory_order_relaxed);

    const bool playing = transport.isPlaying;
    const double position = playing ? transport.ppqPosition : clock;
    const bool hostStarted = playing && ! wasPlaying;
    const bool jumped = playing && wasPlaying && std::abs (position - clock) > jumpInSteps * stepLength;
    const bool followsSong = playing && ! restartOnChord.load (std::memory_order_relaxed);

    for (int i = numSounding; --i >= 0;)
        if (sounding[(size_t) i].left <= due)
            endNote (i);

    const auto* in = midiInput.midiSource();
    const int keysBefore = numKeys;
    const bool newChord = readKeys (in);

    if (numKeys == 0)
    {
        endAllNotes();
        waitingRows = 0;
        if (running)
            currentStep.store (-1, std::memory_order_relaxed);
        running = false;
    }
    else if (newChord || hostStarted)
    {
        endAllNotes();
        running = true;
        gridStart = playing ? 0.0 : position;

        // The step this belongs to: the one the song is on, unless it's
        // nearly over; or, starting afresh, whichever line is nearest, so a
        // key struck a little early or late still leaves the rest on time.
        const auto first = followsSong ? lineAt (position, due) : playing ? nearestLine (position) : 0;
        patternLine = followsSong ? 0 : first;
        nextLine = first + 1;
        waitingRows = 0;
        if (! followsSong || position - lineTime (first) < 0.5 * (lineTime (first + 1) - lineTime (first)))
        {
            // Exactly on a line is a chord the host is playing, with all its
            // keys at once. Otherwise there may be more on the way.
            const bool onTheLine = playing && std::abs (lineTime (first) - position) <= 2.0 * perSample;
            playStep (first, position, perSample, ! onTheLine);
        }
    }
    else
    {
        if (followsSong)
            patternLine = 0;

        if (jumped || lengthChanged)
        {
            // Carry on with the next step at the next line from here --
            // or this one, if the host landed just past it (looping back,
            // say), but never two steps on top of each other.
            const auto index = nextLine - patternLine;
            const double secondsToQuarters = perSample * ctx.sampleRate;
            nextLine = nextLineFrom (position, juce::jmin (0.25 * stepLength, 0.005 * secondsToQuarters));
            if (lineTime (nextLine) - position + sinceStep < 0.5 * stepLength)
                ++nextLine;
            if (! followsSong)
                patternLine = nextLine - index;
        }

        if (const auto line = lineAt (position, due); line >= nextLine)
        {
            nextLine = line + 1;
            playStep (line, position, perSample, false);
        }
        else if (waitingRows != 0 && (waitLeft <= due || numKeys > keysBefore))
        {
            playWaitingRows (position, perSample, waitLeft <= due);
        }
    }

    state.processBlock (events);
    if (in != nullptr)
        state.copyControllersFrom (*in);

    // Off, the keys go through as they're played.
    const auto& goingOut = ! off.load (std::memory_order_relaxed) ? state : in != nullptr ? *in : noNotes;
    midiOutput.midiData = &goingOut;

    // -- Values, as a MIDI In gives them --
    const bool noteHeld = goingOut.isNoteHeld();
    if (noteHeld)
    {
        lastNote = goingOut.getCurrentNote();
        lastVelocity = goingOut.getVelocity();
    }
    const auto fill = [&ctx] (OutputPort& out, float value)
    {
        juce::FloatVectorOperations::fill (out.buffer.getWritePointer (0), value, ctx.numSamples);
    };
    fill (midiOutput, noteHeld ? 1.0f : 0.0f);
    fill (pitchOutput, MidiState::noteNumberToFrequencyHz (lastNote, goingOut.getPitchBendSemitones()));
    fill (gateOutput, noteHeld ? 1.0f : 0.0f);
    fill (velocityOutput, lastVelocity);
    fill (noteOutput, (float) lastNote);

    const double length = ctx.numSamples * perSample;
    clock = position + length;
    wasPlaying = playing;
    sinceStep += length;
    waitLeft -= length;
    for (int i = 0; i < numSounding; ++i)
        sounding[(size_t) i].left -= length;
}

} // namespace gallium
