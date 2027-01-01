#include "MidiInNode.h"

#include <utility>

namespace gallium
{

MidiInNode::MidiInNode (juce::String nodeId)
    : Node (std::move (nodeId), "MIDI In"),
      midiOutput (addOutput ("MIDI", SignalKind::midi)),
      pitchOutput (addOutput ("Pitch", SignalKind::value)),
      gateOutput (addOutput ("Gate", SignalKind::value)),
      velocityOutput (addOutput ("Velocity", SignalKind::value)),
      noteOutput (addOutput ("Note", SignalKind::value)),
      bendOutput (addOutput ("Bend", SignalKind::value)),
      modWheelOutput (addOutput ("Mod Wheel", SignalKind::value)),
      pressureOutput (addOutput ("Pressure", SignalKind::value)),
      ccOutput (addOutput ("CC", SignalKind::value))
{
    midiOutput.midiData = &state;
    for (auto& ch : sounding)
        ch.fill (-1);
}

void MidiInNode::prepare (double newSampleRate, int newMaxBlockSize)
{
    Node::prepare (newSampleRate, newMaxBlockSize);
    filtered.ensureSize ((size_t) 4096);
}

void MidiInNode::reset()
{
    state.reset();
    for (auto& ch : sounding)
        ch.fill (-1);
    for (auto& p : pressed)
        p.reset();
    for (auto& w : pressedWords)
        w.store (0);
    lastNote = 60;
    lastVelocity = 0.0f;

    releaseAll(); // nothing's down after this, however it was pressed
    channelByHand.fill (0);
    for (size_t key = 0; key < byHand.size(); ++key)
        pressesSeen[key] = byHand[key].load() / onePress;
}

// -- By hand ------------------------------------------------------------------------

void MidiInNode::press (int key, float velocity) noexcept
{
    if (! juce::isPositiveAndBelow (key, 128))
        return;
    auto& state = byHand[(size_t) key];
    const auto presses = state.load() / onePress + 1;
    const auto hard = (juce::uint32) juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f));
    state.store (presses * onePress + (hard << 8) + isDown);
    byHandChanges.fetch_add (1);
}

void MidiInNode::release (int key) noexcept
{
    if (juce::isPositiveAndBelow (key, 128) && (byHand[(size_t) key].fetch_and (~isDown) & isDown) != 0)
        byHandChanges.fetch_add (1);
}

void MidiInNode::releaseAll() noexcept
{
    for (int key = 0; key < 128; ++key)
        release (key);
}

bool MidiInNode::isPressedByHand (int key) const noexcept
{
    return juce::isPositiveAndBelow (key, 128) && (byHand[(size_t) key].load (std::memory_order_relaxed) & isDown) != 0;
}

void MidiInNode::playByHand (const BlockContext& ctx, const Filter& filter)
{
    const auto changes = byHandChanges.load();
    const bool changed = std::exchange (isHeard, ctx.playedByHand != nullptr) != (ctx.playedByHand != nullptr);
    if (changes == changesSeen && ! lookAgain && ! changed)
        return;
    changesSeen = changes;
    lookAgain = false;
    if (! isHeard) // a render: nobody's playing
        releaseAll();

    for (int key = 0; key < 128; ++key)
    {
        const auto now = byHand[(size_t) key].load();
        const auto presses = now / onePress;
        auto& sentOn = channelByHand[(size_t) key];

        if (std::exchange (pressesSeen[(size_t) key], presses) != presses && isHeard)
        {
            if (sentOn != 0)
                noteOff (sentOn, key, 0);
            sentOn = filter.channel > 0 ? filter.channel : 1;
            const auto velocity = (juce::uint8) ((now >> 8) & 127);
            noteOn (sentOn, key, velocity, 0, filter);
            ctx.playedByHand->addEvent (juce::MidiMessage::noteOn (sentOn, key, velocity), 0);
            lookAgain = (now & isDown) == 0 || lookAgain; // up again already: it's heard for this block
        }
        else if ((now & isDown) == 0 && sentOn != 0)
        {
            if (! pressed[(size_t) (sentOn - 1)][(size_t) key]) // or it's still down on a keyboard
                noteOff (sentOn, key, 0);
            if (isHeard)
                ctx.playedByHand->addEvent (juce::MidiMessage::noteOff (sentOn, key), 0);
            sentOn = 0;
        }
    }
}

// -- Playing ------------------------------------------------------------------------

void MidiInNode::noteOn (int ch, int key, juce::uint8 velocity, int position, const Filter& filter)
{
    lastIncomingNote.store (key, std::memory_order_relaxed);
    incomingNoteCount.fetch_add (1, std::memory_order_relaxed);

    // A repeat of a key already sounding releases the old one first.
    noteOff (ch, key, position);

    const int note = key + filter.shift;
    if (wasOff || key < filter.low || key > filter.high || ! juce::isPositiveAndBelow (note, 128))
        return;

    sounding[(size_t) (ch - 1)][(size_t) key] = note;
    filtered.addEvent (juce::MidiMessage::noteOn (ch, note, velocity), position);
}

void MidiInNode::noteOff (int ch, int key, int position, juce::uint8 velocity)
{
    // Whatever the filters say now: release what got through.
    if (auto& note = sounding[(size_t) (ch - 1)][(size_t) key]; note >= 0)
        filtered.addEvent (juce::MidiMessage::noteOff (ch, std::exchange (note, -1), velocity), position);
}

void MidiInNode::process (const BlockContext& ctx)
{
    filtered.clear();

    const int lo = juce::jlimit (0, 127, lowNote.load (std::memory_order_relaxed));
    const int hi = juce::jlimit (0, 127, highNote.load (std::memory_order_relaxed));
    const Filter filter { channel.load (std::memory_order_relaxed), juce::jmin (lo, hi), juce::jmax (lo, hi),
                          juce::jlimit (minTranspose, maxTranspose, transpose.load (std::memory_order_relaxed)) };

    if (std::exchange (wasOff, off.load (std::memory_order_relaxed)) != wasOff && wasOff)
        for (int ch = 1; ch <= 16; ++ch)
            for (int key = 0; key < 128; ++key)
                noteOff (ch, key, 0);

    if (ctx.firstPieceOfBlock)
        playByHand (ctx, filter);

    if (ctx.midiEvents != nullptr)
    {
        for (const auto metadata : *ctx.midiEvents)
        {
            const auto msg = metadata.getMessage();
            const int pos = metadata.samplePosition;
            const int ch = msg.getChannel(); // 1 - 16, or 0 for system messages

            if (ch <= 0)
                continue; // nothing here for a note-playing node (clock, sysex...)

            const bool channelOk = filter.channel == 0 || ch == filter.channel;

            if (msg.isNoteOn())
            {
                if (! channelOk)
                    continue;

                pressed[(size_t) (ch - 1)].set ((size_t) msg.getNoteNumber());
                noteOn (ch, msg.getNoteNumber(), msg.getVelocity(), pos, filter);
            }
            else if (msg.isNoteOff())
            {
                const int key = msg.getNoteNumber();
                pressed[(size_t) (ch - 1)].reset ((size_t) key);
                if (channelByHand[(size_t) key] != ch) // or it's still down by hand
                    noteOff (ch, key, pos, msg.getVelocity());
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                pressed[(size_t) (ch - 1)].reset();
                for (int key = 0; key < 128; ++key)
                {
                    noteOff (ch, key, pos);
                    if (channelByHand[(size_t) key] == ch)
                        release (key);
                }
                if (channelOk)
                    filtered.addEvent (msg, pos);
            }
            else if (channelOk)
            {
                filtered.addEvent (msg, pos); // pitch bend, pressure, controllers
            }
        }
    }

    state.processBlock (filtered);

    // Keys down on any channel, for the editor's keyboard (once a block is plenty).
    if (ctx.lastPieceOfBlock)
    {
        std::bitset<128> any;
        for (auto& p : pressed)
            any |= p;
        for (size_t w = 0; w < 4; ++w)
        {
            juce::uint32 word = 0;
            for (size_t b = 0; b < 32; ++b)
                if (any[w * 32 + b])
                    word |= (1u << b);
            pressedWords[w].store (word, std::memory_order_relaxed);
        }
    }

    // -- Values --
    const bool noteHeld = state.isNoteHeld();
    if (noteHeld)
    {
        lastNote = state.getCurrentNote();
        lastVelocity = state.getVelocity();
    }

    const float bend = state.getPitchBendSemitones();
    const auto fill = [&ctx] (OutputPort& out, float value)
    {
        juce::FloatVectorOperations::fill (out.buffer.getWritePointer (0), value, ctx.numSamples);
    };

    fill (midiOutput, noteHeld ? 1.0f : 0.0f); // lights its cable while a note is held
    fill (pitchOutput, MidiState::noteNumberToFrequencyHz (lastNote, bend));
    fill (gateOutput, noteHeld ? 1.0f : 0.0f);
    fill (velocityOutput, lastVelocity);
    fill (noteOutput, (float) lastNote);
    fill (bendOutput, bend);
    fill (modWheelOutput, state.getModWheel());
    fill (pressureOutput, state.getChannelPressure());
    fill (ccOutput, state.getCC (juce::jlimit (0, 127, ccNumber.load (std::memory_order_relaxed))));
}

} // namespace gallium
