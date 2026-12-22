#include "VoiceGroup.h"
#include "GraphText.h"

#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/SamplerNode.h"

#include <array>
#include <iterator>
#include <unordered_map>

namespace gallium
{

// ---------------------------------------------------------------------------

VoiceMidiNode::VoiceMidiNode (const juce::String& id)
    : Node (id, "Voice MIDI")
{
    // The same outputs, in the same order, as a MIDI In -- so a cable from
    // the MIDI In's Velocity (say) can be pointed at a voice's own.
    addOutput ("MIDI", SignalKind::midi).midiData = &state;
    for (auto* name : { "Pitch", "Gate", "Velocity", "Note", "Bend", "Mod Wheel", "Pressure", "CC" })
        addOutput (name, SignalKind::value);
}

void VoiceMidiNode::update (const MidiState& source, int note, float velocity, bool gateOpen, int ccNumber, int numSamples, bool pressedNow)
{
    state.setVoice (source, note, velocity, gateOpen, pressedNow);

    const float bend = state.getPitchBendSemitones();
    const float values[] = {
        gateOpen ? 1.0f : 0.0f,
        note >= 0 ? MidiState::noteNumberToFrequencyHz (note, bend) : 0.0f,
        gateOpen ? 1.0f : 0.0f,
        velocity,
        (float) juce::jmax (0, note),
        bend,
        state.getModWheel(),
        state.getChannelPressure(),
        state.getCC (juce::jlimit (0, 127, ccNumber))
    };

    for (size_t k = 0; k < outputs.size() && k < std::size (values); ++k)
        if (outputs[k]->buffer.getNumSamples() >= numSamples)
            juce::FloatVectorOperations::fill (outputs[k]->buffer.getWritePointer (0), values[k], numSamples);
}

// ---------------------------------------------------------------------------

VoiceGroup::VoiceGroup (std::vector<std::shared_ptr<Node>> memberNodes, int numVoices,
                        std::shared_ptr<std::atomic<int>> playingCounter)
    : playing (std::move (playingCounter))
{
    numVoices = juce::jlimit (1, 64, numVoices);
    voices.resize ((size_t) numVoices);

    std::unordered_map<const Node*, size_t> memberIndex;
    for (auto& m : memberNodes)
    {
        memberIndex[m.get()] = members.size();
        members.push_back ({ m, {}, {}, dynamic_cast<SamplerNode*> (m.get()) });
    }

    // The notes: the first MIDI socket among the members that's wired, or
    // failing that the first MIDI In any member reads a value from.
    for (auto& m : members)
        for (auto& in : m.master->inputs)
            if (midiSourceNode == nullptr && in->acceptsMidi && in->mode.load() == InputSourceMode::connection)
                if (auto* src = in->sourceNode.load(); src != nullptr && ! memberIndex.count (src))
                {
                    midiSourceNode = src;
                    midiSourceOutput = juce::jmax (0, in->sourceOutputIndex.load());
                }
    for (auto& m : members)
        for (auto& in : m.master->inputs)
            if (midiSourceNode == nullptr && in->mode.load() == InputSourceMode::connection)
                if (auto* src = dynamic_cast<MidiInNode*> (in->sourceNode.load()))
                    midiSourceNode = src;
    midiSourceIn = dynamic_cast<MidiInNode*> (midiSourceNode);

    const double rate = members.empty() ? 44100.0 : members.front().master->getSampleRate();
    const int block = members.empty() ? 512 : members.front().master->getMaxBlockSize();

    for (int v = 0; v < numVoices; ++v)
    {
        auto vm = std::make_shared<VoiceMidiNode> ("voice-midi-" + juce::String (v));
        vm->prepare (rate, block);
        voiceMidi.push_back (vm);
    }

    // The copies...
    for (auto& m : members)
    {
        m.lastSettings = juce::JSON::toString (serializeNodeProperties (*m.master));

        for (int v = 0; v < numVoices; ++v)
        {
            auto clone = cloneNodeForVoice (*m.master);
            jassert (clone != nullptr && clone->inputs.size() == m.master->inputs.size());
            forceSingleVoice (*clone);
            clone->prepare (rate, block);
            m.clones.push_back (clone);
        }
    }

    // ...wired like the members.
    for (auto& m : members)
    {
        for (int v = 0; v < numVoices; ++v)
        {
            auto& clone = *m.clones[(size_t) v];

            for (size_t i = 0; i < m.master->inputs.size() && i < clone.inputs.size(); ++i)
            {
                auto& from = *m.master->inputs[i];
                auto& to = *clone.inputs[i];
                copyPortState (from, to);

                if (from.mode.load() != InputSourceMode::connection)
                    continue;

                auto* src = from.sourceNode.load();
                const int outIdx = from.sourceOutputIndex.load();

                if (auto it = memberIndex.find (src); it != memberIndex.end())
                    to.sourceNode = members[it->second].clones[(size_t) v].get();
                else if (src != nullptr && src == midiSourceNode)
                    to.sourceNode = voiceMidi[(size_t) v].get(); // this voice's note, velocity, ...
                else
                    to.sourceNode = src; // outside the group: shared by every voice

                to.sourceOutputIndex = outIdx;
                to.mode = InputSourceMode::connection;
            }
        }
    }
}

bool VoiceGroup::contains (const Node* n) const noexcept
{
    for (auto& m : members)
        if (m.master.get() == n)
            return true;
    return false;
}

void VoiceGroup::copyPortState (const InputPort& from, InputPort& to) noexcept
{
    to.constantValue.store (from.constantValue.load (std::memory_order_relaxed), std::memory_order_relaxed);
    to.midiType.store (from.midiType.load (std::memory_order_relaxed), std::memory_order_relaxed);
    to.midiControllerNumber.store (from.midiControllerNumber.load (std::memory_order_relaxed), std::memory_order_relaxed);
    to.macroSource.store (from.macroSource.load (std::memory_order_relaxed), std::memory_order_relaxed);
    to.macroRangeMin.store (from.macroRangeMin.load (std::memory_order_relaxed), std::memory_order_relaxed);
    to.macroRangeMax.store (from.macroRangeMax.load (std::memory_order_relaxed), std::memory_order_relaxed);

    const auto mode = from.mode.load (std::memory_order_relaxed);
    if (mode != InputSourceMode::connection) // a copy's cables are its own (wired in the constructor)
        to.mode.store (mode, std::memory_order_relaxed);
}

void VoiceGroup::forceSingleVoice (Node& clone) noexcept
{
    if (auto* osc = dynamic_cast<OscillatorNode*> (&clone))
        osc->setPolyMode (false);
    if (auto* s = dynamic_cast<SamplerNode*> (&clone))
    {
        s->polyMode = false;
        s->playOnLoad = false; // a voice's copy plays its note
    }
}

namespace
{
    // At file scope, so it's built at startup: a function-local static would
    // be built -- allocating its note list -- the first time the audio
    // thread got here.
    const MidiState noNotes;
}

void VoiceGroup::beginBlock (const BlockContext& ctx)
{
    if (ctx.blockIndex == lastBlock)
        return;
    lastBlock = ctx.blockIndex;

    for (auto& voice : voices)
        voice.needsSettings = false;   // set again below for a voice that starts in this piece

    const MidiState* src = nullptr;
    if (midiSourceNode != nullptr && juce::isPositiveAndBelow (midiSourceOutput, (int) midiSourceNode->outputs.size()))
        src = midiSourceNode->outputs[(size_t) midiSourceOutput]->midiData;

    if (src == nullptr)
    {
        // No notes to follow: one voice, always on.
        if (! voices[0].active)
            voices[0].needsReset = voices[0].needsSettings = true;
        voices[0].active = true;
        voices[0].held = true;
        for (size_t v = 1; v < voices.size(); ++v)
            voices[v].active = false;
        voiceMidi[0]->update (ctx.midi != nullptr ? *ctx.midi : noNotes, -1, 0.0f, false, 1, ctx.numSamples);
    }
    else
    {
        const auto& held = src->getHeldNotes();

        // Keys let go, and voices that have finished.
        for (size_t v = 0; v < voices.size(); ++v)
        {
            auto& voice = voices[v];
            if (! voice.active)
                continue;

            voice.held = held.contains (voice.note);
            if (voice.held)
            {
                voice.releasedSamples = 0;
                continue;
            }

            // Finished once no node in it is still sounding (an Envelope, or
            // an Oscillator's own Volume envelope, releasing) -- and at least
            // 20 ms on, so the click guard has faded it. Counted in time,
            // not blocks: blocks can be any length (MIDI splits them).
            // Only on the control grid, so a voice with a tail still ringing
            // (an echo inside the voice box) is cut at the same moment at any
            // host block size.
            const bool longEnough = voice.releasedSamples >= (int) (0.02 * ctx.sampleRate);
            voice.releasedSamples += ctx.numSamples;
            bool finished = longEnough && ctx.startsOnGrid;
            for (auto& m : members)
                finished = finished && ! m.clones[v]->isStillSounding();

            if (finished)
            {
                voice.active = false;
                voice.note = -1;
            }
        }

        // New keys get a voice: a free one, or the oldest (released ones first).
        // Stealing happens only as the key goes down. A held key that lost
        // its voice to a newer one doesn't steal it back (it takes a voice
        // again only if one comes free): otherwise, with more keys held than
        // voices, they'd take turns stealing from each other every piece,
        // restarting notes over and over.
        for (const int note : held)
        {
            bool has = false;
            for (auto& voice : voices)
                has = has || (voice.active && voice.note == note);
            if (has)
                continue;

            Voice* target = nullptr;
            for (auto& voice : voices)
                if (! voice.active) { target = &voice; break; }

            if (target == nullptr && ! src->wasPressed (note))
                continue;

            if (target == nullptr)
                for (auto& voice : voices)
                    if (! voice.held && (target == nullptr || voice.startedAt < target->startedAt))
                        target = &voice;

            if (target == nullptr)
                for (auto& voice : voices)
                    if (target == nullptr || voice.startedAt < target->startedAt)
                        target = &voice;

            target->needsReset = ! target->active;
            target->needsSettings = true;
            target->active = true;
            target->held = true;
            target->note = note;
            target->velocity = src->getVelocity();
            target->releasedSamples = 0;
            target->startedAt = ++noteCounter;
            newestVoice = (int) (target - voices.data());
        }

        const int cc = midiSourceIn != nullptr ? midiSourceIn->ccNumber.load (std::memory_order_relaxed) : 1;
        for (size_t v = 0; v < voices.size(); ++v)
            if (voices[v].active)
            {
                // A key pressed again while its voice still plays: the same
                // voice, its envelopes started again, at the new velocity.
                const bool pressedNow = voices[v].held && src->wasPressed (voices[v].note);
                if (pressedNow)
                    voices[v].velocity = src->getVelocity();
                voiceMidi[v]->update (*src, voices[v].note, voices[v].velocity, voices[v].held, cc, ctx.numSamples, pressedNow);
            }
    }

    int count = 0;
    for (size_t v = 0; v < voices.size(); ++v)
    {
        auto& voice = voices[v];
        if (voice.active && voice.needsReset)
        {
            for (auto& m : members)
                m.clones[v]->reset();
            voice.needsReset = false;
        }
        count += voice.active ? 1 : 0;
    }
    voicesPlaying = count;
    activeVoices.store (count, std::memory_order_relaxed);
    if (playing != nullptr)
        playing->store (count, std::memory_order_relaxed);
}

void VoiceGroup::finishMemberInput (size_t memberIndex, const BlockContext& ctx)
{
    auto& m = members[memberIndex];
    for (size_t v = 0; v < voices.size(); ++v)
    {
        if (! voices[v].active)
            continue;
        BlockContext voiceCtx = ctx;
        voiceCtx.midi = &voiceMidi[v]->state;
        m.clones[v]->finishDeferredInput (voiceCtx);
    }
}

void VoiceGroup::processMember (size_t memberIndex, const BlockContext& ctx, bool beforeInput)
{
    beginBlock (ctx);

    auto& m = members[memberIndex];
    auto& master = *m.master;
    const int n = ctx.numSamples;

    // Nothing playing: silence, written once and left there.
    if (voicesPlaying > 0 || n > m.silentSamples)
    {
        for (auto& out : master.outputs)
            if (out->buffer.getNumSamples() >= n)
                juce::FloatVectorOperations::clear (out->buffer.getWritePointer (0), n);
        m.silentSamples = voicesPlaying > 0 ? 0 : n;
    }

    bool first = true;
    for (size_t v = 0; v < voices.size(); ++v)
    {
        if (! voices[v].active)
            continue;

        auto& clone = *m.clones[v];
        if (ctx.firstPieceOfBlock || voices[v].needsSettings)   // edits arrive between blocks
        {
            for (size_t i = 0; i < master.inputs.size() && i < clone.inputs.size(); ++i)
                if (! master.inputs[i]->acceptsMidi)
                    copyPortState (*master.inputs[i], *clone.inputs[i]);
        }

        BlockContext voiceCtx = ctx;
        voiceCtx.midi = &voiceMidi[v]->state; // "midi:..." values read this voice's note
        if (beforeInput)
            clone.processBeforeInput (voiceCtx);
        else
            clone.process (voiceCtx);

        for (size_t k = 0; k < master.outputs.size() && k < clone.outputs.size(); ++k)
        {
            auto& dst = master.outputs[k]->buffer;
            auto& srcBuf = clone.outputs[k]->buffer;
            if (dst.getNumSamples() < n || srcBuf.getNumSamples() < n)
                continue;

            const bool value = master.outputs[k]->kind.load() == SignalKind::value;
            if (value ? (int) v == newestVoice : first)   // a value: the newest note's
                juce::FloatVectorOperations::copy (dst.getWritePointer (0), srcBuf.getReadPointer (0), n);
            else if (! value)                             // sound: every note together
                juce::FloatVectorOperations::add (dst.getWritePointer (0), srcBuf.getReadPointer (0), n);
        }
        first = false;

        if ((int) v == newestVoice)
            master.copyDisplayStateFrom (clone); // the editor shows the newest note's copy
    }

    // A Sampler's playheads: one for each note playing it.
    if (auto* sampler = m.sampler)
    {
        std::array<const SamplerNode*, 64> playing {};
        size_t count = 0;
        for (size_t v = 0; v < voices.size() && count < playing.size(); ++v)
            if (voices[v].active)
                playing[count++] = dynamic_cast<const SamplerNode*> (m.clones[v].get());
        sampler->showPlayheadsOf (playing.data(), count);
    }

    // The cable meters (GraphEngine meters the nodes it runs, and this
    // member's own outputs aren't on one of those).
    if (OutputPort::watchers.load (std::memory_order_relaxed) == 0)
        return;

    const auto nowMs = ctx.meterTimeMs;
    const auto decay = ctx.meterDecay;
    for (auto& out : master.outputs)
    {
        if (out->buffer.getNumSamples() < n)
            continue;
        const auto peak = out->buffer.getMagnitude (0, 0, n);
        const auto held = out->level.load (std::memory_order_relaxed) * decay;
        out->level.store (std::isfinite (peak) ? juce::jmax (peak, held) : held, std::memory_order_relaxed);
        out->levelTimeMs.store (nowMs, std::memory_order_relaxed);
    }
}

void VoiceGroup::resetMember (size_t memberIndex)
{
    for (auto& c : members[memberIndex].clones)
        c->reset();
    for (auto& v : voices)
        v = {};
}

void VoiceGroup::syncSettings()
{
    for (auto& m : members)
    {
        const auto props = serializeNodeProperties (*m.master);
        auto text = juce::JSON::toString (props);
        if (text == m.lastSettings)
            continue;
        m.lastSettings = std::move (text);

        for (auto& c : m.clones)
        {
            juce::String ignored;
            applyNodeProperties (*c, props, ignored, { "file", "packsample", "sample" });
            forceSingleVoice (*c);
            if (auto* s = dynamic_cast<SamplerNode*> (c.get()))
                s->shareSampleFrom (dynamic_cast<const SamplerNode&> (*m.master));
        }
    }
}

// ---------------------------------------------------------------------------

VoiceMemberNode::VoiceMemberNode (std::shared_ptr<VoiceGroup> g, size_t memberIndex)
    : Node (g->members[memberIndex].master->id + "/voices", "Voices"),
      group (std::move (g)),
      index (memberIndex)
{
}

} // namespace gallium
