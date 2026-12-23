#include "MidiInNode.h"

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
    filtered.ensureSize ((size_t) 20000); // room for a note-off for every key on every channel
}

void MidiInNode::reset()
{
    state.reset();
    for (auto& ch : sounding)
        ch.fill (-1);
    for (auto& p : pressed)
        p.reset();
    for (auto& k : kept)
        k.reset();
    pedals.reset();
    for (auto& w : pressedWords)
        w.store (0);
    lastNote = 60;
    lastVelocity = 0.0f;
}

bool MidiInNode::releaseKept (int position)
{
    bool any = false;
    for (size_t c = 0; c < kept.size(); ++c)
    {
        if (kept[c].none())
            continue;
        any = true;

        for (size_t key = 0; key < 128; ++key)
        {
            auto& note = sounding[c][key];
            if (kept[c][key] && note >= 0)
            {
                filtered.addEvent (juce::MidiMessage::noteOff ((int) c + 1, note), position);
                note = -1;
            }
        }
        kept[c].reset();
    }
    return any;
}

void MidiInNode::process (const BlockContext& ctx)
{
    filtered.clear();

    const int wantChannel = channel.load (std::memory_order_relaxed);
    const int lo = juce::jlimit (0, 127, lowNote.load (std::memory_order_relaxed));
    const int hi = juce::jlimit (0, 127, highNote.load (std::memory_order_relaxed));
    const int shift = juce::jlimit (minTranspose, maxTranspose, transpose.load (std::memory_order_relaxed));
    const bool usePedal = sustainPedal.load (std::memory_order_relaxed);

    const auto pedalDown = [&]
    {
        return usePedal && (wantChannel == 0 ? pedals.any() : pedals[(size_t) wantChannel - 1]);
    };
    bool notesChanged = ctx.midiEvents != nullptr && ! ctx.midiEvents->isEmpty();
    if (! pedalDown() && releaseKept (0)) // the setting, or the channel, changed while the pedal was down
        notesChanged = true;

    if (ctx.midiEvents != nullptr)
    {
        for (const auto metadata : *ctx.midiEvents)
        {
            const auto msg = metadata.getMessage();
            const int pos = metadata.samplePosition;
            const int ch = msg.getChannel(); // 1 - 16, or 0 for system messages

            if (ch <= 0)
                continue; // nothing here for a note-playing node (clock, sysex...)

            const bool channelOk = wantChannel == 0 || ch == wantChannel;
            auto& held = sounding[(size_t) (ch - 1)];

            if (msg.isNoteOn())
            {
                if (! channelOk)
                    continue;

                const int key = msg.getNoteNumber();
                pressed[(size_t) (ch - 1)].set ((size_t) key);
                lastIncomingNote.store (key, std::memory_order_relaxed);
                incomingNoteCount.fetch_add (1, std::memory_order_relaxed);

                // A repeat of a key already sounding releases the old one first.
                if (held[(size_t) key] >= 0)
                {
                    filtered.addEvent (juce::MidiMessage::noteOff (ch, held[(size_t) key]), pos);
                    held[(size_t) key] = -1;
                }
                kept[(size_t) (ch - 1)].reset ((size_t) key);

                const int note = key + shift;
                if (key < juce::jmin (lo, hi) || key > juce::jmax (lo, hi) || ! juce::isPositiveAndBelow (note, 128))
                    continue;

                held[(size_t) key] = note;
                filtered.addEvent (juce::MidiMessage::noteOn (ch, note, msg.getVelocity()), pos);
            }
            else if (msg.isNoteOff())
            {
                // Whatever the filters say now: release what got through.
                const int key = msg.getNoteNumber();
                pressed[(size_t) (ch - 1)].reset ((size_t) key);
                if (held[(size_t) key] >= 0 && pedalDown())
                {
                    kept[(size_t) (ch - 1)].set ((size_t) key);
                }
                else if (held[(size_t) key] >= 0)
                {
                    filtered.addEvent (juce::MidiMessage::noteOff (ch, held[(size_t) key], msg.getVelocity()), pos);
                    held[(size_t) key] = -1;
                }
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                pressed[(size_t) (ch - 1)].reset();
                kept[(size_t) (ch - 1)].reset();
                for (auto& note : held)
                {
                    if (note >= 0)
                        filtered.addEvent (juce::MidiMessage::noteOff (ch, note), pos);
                    note = -1;
                }
                if (channelOk)
                    filtered.addEvent (msg, pos);
            }
            else
            {
                if (msg.isSustainPedalOn() || msg.isSustainPedalOff())
                    pedals.set ((size_t) (ch - 1), msg.isSustainPedalOn());
                else if (msg.isResetAllControllers())
                    pedals.reset ((size_t) (ch - 1));
                if (! pedalDown())
                    releaseKept (pos);

                if (channelOk)
                    filtered.addEvent (msg, pos); // pitch bend, pressure, controllers
            }
        }
    }

    state.processBlock (filtered);

    if (notesChanged)
    {
        // The notes only the pedal is holding: not one that another key plays too.
        std::bitset<128> byPedal, byKey;
        for (size_t c = 0; c < kept.size(); ++c)
            for (size_t key = 0; key < 128; ++key)
                if (sounding[c][key] >= 0)
                    (kept[c][key] ? byPedal : byKey).set ((size_t) sounding[c][key]);
        state.setPedal (pedalDown(), byPedal & ~byKey);
    }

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
