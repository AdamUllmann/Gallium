#include "VoiceGroup.h"
#include "GraphEngine.h"
#include "GraphText.h"

#include "../Nodes/ArpeggiatorNode.h"
#include "../Nodes/AudioToMidiNode.h"
#include "../Nodes/EnvelopeNode.h"
#include "../Nodes/MidiInNode.h"
#include "../Nodes/OscillatorNode.h"
#include "../Nodes/SamplerNode.h"

#include <array>
#include <iterator>
#include <unordered_map>
#include <utility>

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

VoiceGroup::VoiceGroup (std::vector<std::shared_ptr<Node>> memberNodes, int numVoices, bool restrike,
                        std::shared_ptr<std::atomic<int>> playingCounter)
    : playing (std::move (playingCounter)), restrikes (restrike)
{
    numVoices = juce::jlimit (1, 64, numVoices);
    voices.resize ((size_t) numVoices);

    std::unordered_map<const Node*, size_t> memberIndex;
    for (auto& m : memberNodes)
    {
        memberIndex[m.get()] = members.size();
        members.push_back ({ m, {}, {}, {}, dynamic_cast<SamplerNode*> (m.get()) });
    }

    // The notes: the first MIDI socket among the members that's wired, or
    // failing that the first MIDI In, Arpeggiator or Audio to MIDI any member
    // reads a value from.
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
            if (midiSourceNode == nullptr && ! in->recorded && in->mode.load() == InputSourceMode::connection)
                if (auto* src = in->sourceNode.load();
                    dynamic_cast<MidiInNode*> (src) != nullptr || dynamic_cast<ArpeggiatorNode*> (src) != nullptr
                        || dynamic_cast<AudioToMidiNode*> (src) != nullptr)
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
        m.lastSettings = serializeNodeProperties (*m.master);
        m.lastSettingsText = juce::JSON::toString (m.lastSettings);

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
                else if (src != nullptr && src == midiSourceNode && (midiSourceIn != nullptr || outIdx <= 4))
                    to.sourceNode = voiceMidi[(size_t) v].get(); // this voice's note, velocity, ... (an Audio to MIDI's Heard isn't one)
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
    to.macroSource.store (from.macroSource.load (std::memory_order_acquire), std::memory_order_relaxed);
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

float VoiceGroup::fadeGain (int sample, int length) noexcept
{
    const float x = juce::jmin (1.0f, (float) sample / (float) length);
    return 1.0f - x * x * (3.0f - 2.0f * x); // 1 to 0, level at both ends
}

void VoiceGroup::beginBlock (const BlockContext& ctx)
{
    if (ctx.blockIndex == lastBlock)
        return;
    lastBlock = ctx.blockIndex;

    for (auto& voice : voices)
    {
        voice.needsSettings = false;   // set again below for a voice that starts in this piece
        if (voice.nextNote >= 0)
            voice.fadeStart += lastPieceLength;
    }
    lastPieceLength = ctx.numSamples;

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

        // Whether each note starts clean: see `restrike` in the class comment.
        const bool clean = restrikes && voices.size() > 1;

        const int interval = GraphEngine::controlInterval;
        fadeLength = interval * juce::jmax (1, (int) std::ceil (stolenFadeSeconds * ctx.sampleRate / interval));

        // A voice starts a note: at once if it's free, or once what it was
        // playing has faded.
        const auto start = [this, clean] (Voice& voice, int note, float velocity)
        {
            const bool alreadyToReset = clean && voice.needsReset; // another note of this chord had it first
            voice.needsReset = alreadyToReset || ! voice.active || voice.nextNote >= 0;
            voice.needsSettings = true;
            voice.active = true;
            voice.held = true;
            voice.note = note;
            voice.velocity = velocity;
            voice.releasedSamples = 0;
            voice.leftBehind = false;
            voice.nextNote = -1;
            newestVoice = (int) (&voice - voices.data());
        };
        juce::uint64 startedNow = 0; // a bit for each voice whose fade ended here (there are at most 64)

        // Keys let go, and voices that have finished.
        for (size_t v = 0; v < voices.size(); ++v)
        {
            auto& voice = voices[v];
            if (! voice.active)
                continue;

            if (voice.nextNote >= 0)
            {
                // Only on the control grid, for the same reason as below.
                if (voice.fadeStart >= fadeLength && ctx.startsOnGrid)
                {
                    start (voice, voice.nextNote, voice.nextVelocity);
                    startedNow |= (juce::uint64) 1 << v;
                }
                continue;
            }

            // Struck again (see the class comment).
            if (clean && src->wasPressed (voice.note))
                voice.leftBehind = true;

            voice.held = ! voice.leftBehind && held.contains (voice.note);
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
        const auto notesBefore = noteCounter;
        for (const int note : held)
        {
            bool has = false;
            for (auto& voice : voices)
                if (voice.active && ! voice.leftBehind && (voice.nextNote >= 0 ? voice.nextNote : voice.note) == note)
                {
                    has = true;
                    if (voice.nextNote >= 0 && src->wasPressed (note))
                        voice.nextVelocity = src->getVelocity(); // struck again before it had begun
                }
            if (has)
                continue;

            Voice* target = nullptr;
            for (auto& voice : voices)
                if (! voice.active) { target = &voice; break; }

            if (target == nullptr && ! src->wasPressed (note))
                continue;

            const auto oldest = [this, &target] (auto&& canTake)
            {
                if (target == nullptr)
                    for (auto& voice : voices)
                        if (canTake (voice) && (target == nullptr || voice.startedAt < target->startedAt))
                            target = &voice;
            };
            const auto taken = [] (const Voice& voice) { return voice.nextNote >= 0; };
            oldest ([&] (const Voice& voice) { return ! taken (voice) && ! voice.held; });
            oldest ([&] (const Voice& voice) { return ! taken (voice); });
            oldest ([] (const Voice&) { return true; });

            const bool heard = target->active && target->startedAt <= notesBefore; // not one from this same chord
            if (clean && (heard || taken (*target)))
            {
                if (! taken (*target))
                    target->fadeStart = 0;
                target->nextNote = note;
                target->nextVelocity = src->getVelocity();
            }
            else
            {
                start (*target, note, src->getVelocity());
            }
            target->startedAt = ++noteCounter;
        }

        const int cc = midiSourceIn != nullptr ? midiSourceIn->ccNumber.load (std::memory_order_relaxed) : 1;
        for (size_t v = 0; v < voices.size(); ++v)
            if (voices[v].active)
            {
                // A key pressed again while its voice still plays: the same
                // voice, its envelopes started again, at the new velocity.
                const bool pressedNow = voices[v].held && voices[v].nextNote < 0 && src->wasPressed (voices[v].note);
                if (pressedNow)
                    voices[v].velocity = src->getVelocity();
                voiceMidi[v]->update (*src, voices[v].note, voices[v].velocity, voices[v].held, cc, ctx.numSamples,
                                      pressedNow || ((startedNow >> v) & 1) != 0);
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
            {
                juce::FloatVectorOperations::clear (out->buffer.getWritePointer (0), n);
                out->setMono();
            }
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
            clone.off.store (master.off.load (std::memory_order_relaxed), std::memory_order_relaxed);
        }

        const bool fading = voices[v].nextNote >= 0; // stolen: what it was playing fades out first
        const int fadeStart = voices[v].fadeStart;

        BlockContext voiceCtx = ctx;
        voiceCtx.midi = &voiceMidi[v]->state; // "midi:..." values read this voice's note
        if (beforeInput)
            clone.processBeforeInput (voiceCtx);
        else
            clone.process (voiceCtx);
        clone.applySwitch (voiceCtx, ! beforeInput);

        for (size_t k = 0; k < master.outputs.size() && k < clone.outputs.size(); ++k)
        {
            auto& dst = master.outputs[k]->buffer;
            auto& srcBuf = clone.outputs[k]->buffer;
            if (dst.getNumSamples() < n || srcBuf.getNumSamples() < n)
                continue;

            const bool value = master.outputs[k]->kind.load() == SignalKind::value;
            addSides (*master.outputs[k], *clone.outputs[k], n, value ? (int) v == newestVoice : first, value, fading ? fadeStart : -1);
            if (fading && ! value)                        // (dst is silent until the first voice, so adding will do)
            {
                auto* d = dst.getWritePointer (0);
                const auto* s = srcBuf.getReadPointer (0);
                for (int i = 0; i < n; ++i)
                    d[i] += s[i] * fadeGain (fadeStart + i, fadeLength);
            }
            else if (value ? (int) v == newestVoice : first)   // a value: the newest note's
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

    // As with copyDisplayStateFrom(): the newest note's.
    if (juce::isPositiveAndBelow (newestVoice, (int) voices.size()) && voices[(size_t) newestVoice].active)
    {
        auto& clone = *m.clones[(size_t) newestVoice];
        for (size_t i = 0; i < master.inputs.size() && i < clone.inputs.size(); ++i)
            if (! master.inputs[i]->acceptsMidi && ! master.inputs[i]->signalOnly)
                master.inputs[i]->watch (*clone.inputs[i], n, nowMs);
    }

    for (auto& out : master.outputs)
    {
        if (out->buffer.getNumSamples() < n)
            continue;
        const auto peak = out->getMagnitude (n);
        const auto held = out->level.load (std::memory_order_relaxed) * decay;
        out->level.store (std::isfinite (peak) ? juce::jmax (peak, held) : held, std::memory_order_relaxed);
        out->levelTimeMs.store (nowMs, std::memory_order_relaxed);
    }
}

void VoiceGroup::addSides (OutputPort& sum, const OutputPort& note, int n, bool alone, bool value, int fadeStart) const noexcept
{
    if (! note.isStereo() && ! sum.isStereo())
        return;
    if (value && ! alone)
        return;

    // The first that's stereo: what the others have added up to so far is the
    // same on both sides.
    if (! sum.isStereo() && ! alone)
        for (int side = 0; side < 2; ++side)
            juce::FloatVectorOperations::copy (sum.sides.getWritePointer (side), sum.buffer.getReadPointer (0), n);

    for (int side = 0; side < 2; ++side)
    {
        float* to = sum.sides.getWritePointer (side);
        const float* from = note.isStereo() ? note.sides.getReadPointer (side) : note.buffer.getReadPointer (0);
        if (alone)
            juce::FloatVectorOperations::clear (to, n);
        for (int i = 0; i < n; ++i)
            to[i] += fadeStart >= 0 && ! value ? from[i] * fadeGain (fadeStart + i, fadeLength) : from[i];
    }
    sum.setStereo();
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
        const auto settings = serializeNodeProperties (*m.master);
        auto text = juce::JSON::toString (settings);
        if (text == m.lastSettingsText)
            continue;
        m.lastSettingsText = std::move (text);
        const auto props = withThoseBackToNormal (settings, std::exchange (m.lastSettings, settings));

        for (auto& c : m.clones)
        {
            juce::String ignored;
            applyNodeProperties (*c, props, ignored, sharedProperties());
            forceSingleVoice (*c);
            if (auto* s = dynamic_cast<SamplerNode*> (c.get()))
                if (const auto* from = dynamic_cast<const SamplerNode*> (m.master.get()))
                    s->shareSampleFrom (*from);
            if (auto* o = dynamic_cast<OscillatorNode*> (c.get()))
                if (const auto* from = dynamic_cast<const OscillatorNode*> (m.master.get()))
                    o->shareTableFrom (*from);
        }
    }
}

void VoiceGroup::shareRecordings()
{
    for (auto& m : members)
        if (m.sampler != nullptr && m.sampler->hasRecording())
            for (auto& c : m.clones)
                if (auto* s = dynamic_cast<SamplerNode*> (c.get()); s != nullptr && s->getCurrentSample() != m.sampler->getCurrentSample())
                    s->shareSampleFrom (*m.sampler);
}

// ---------------------------------------------------------------------------

VoiceMemberNode::VoiceMemberNode (std::shared_ptr<VoiceGroup> g, size_t memberIndex)
    : Node (g->members[memberIndex].master->id + "/voices", "Voices"),
      group (std::move (g)),
      index (memberIndex)
{
}

} // namespace gallium
