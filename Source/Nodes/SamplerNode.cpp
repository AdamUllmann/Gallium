#include "SamplerNode.h"
#include "../Graph/SampleLibrary.h"
#include "../Graph/Sounds.h"

#include <cmath>

namespace gallium
{

namespace
{
    // Built at startup (see noHeldNotes()), not the first time the audio
    // thread needs it: building one allocates.
    const MidiState::NoteList emptyNoteList;
    const MidiState::NoteList& noHeldNotes() noexcept { return emptyNoteList; }
}

SamplerNode::SamplerNode (juce::String nodeId)
    : Node (std::move (nodeId), "Sampler"),
      midiInput (addMidiInput()),
      speedInput (addInput ("Speed")),
      startInput (addInput ("Start")),
      endInput (addInput ("End")),
      volumeInput (addInput ("Volume")),
      recordLeft (addRecordingInput ("Left")),
      recordRight (addRecordingInput ("Right")),
      audioOutputLeft (addOutput ("Left", SignalKind::audio)),
      audioOutputRight (addOutput ("Right", SignalKind::audio)),
      audioOutputStereo (addOutput ("Stereo", SignalKind::audio))
{
    speedInput.constantValue = 1.0f; // 1.0 == the file's own natural speed
    startInput.constantValue = 0.0f; // the whole file, unmodified, until cropped
    endInput.constantValue = 1.0f;
    volumeInput.constantValue = 1.0f; // as recorded

    for (auto& p : playheads)
        p.store (-1.0f); // nothing playing yet
}

void SamplerNode::shareSampleFrom (const SamplerNode& other)
{
    auto shared = other.getCurrentSample();
    if (shared != nullptr && shared->recording)
    {
        setRecording (std::move (shared), other.recordingId);
        return;
    }
    soundName = other.soundName;
    soundInPack = other.soundInPack;
    sound = other.sound;
    builtInName = other.builtInName;
    recordingId = {};
    currentSample.publish (std::move (shared));
}

void SamplerNode::setRecording (std::shared_ptr<const LoadedSample> recording, const juce::String& keptId)
{
    recordingId = keptId;
    soundName = {};
    sound = nullptr;
    builtInName = {};
    if (recording == currentSample.get())
        return;

    lastTake.publish (currentSample.get()); // first, so it's there once the new one plays
    currentSample.publish (std::move (recording));
}

bool SamplerNode::hasRecording() const
{
    const auto sample = currentSample.get();
    return sample != nullptr && sample->recording;
}

bool SamplerNode::loadBuiltIn (const juce::String& name)
{
    auto loaded = samples::load (name);
    if (loaded == nullptr)
        return false; // like a file that won't load: whatever was there stays

    builtInName = name;
    recordingId = {};
    soundName = {};
    sound = nullptr;
    currentSample.publish (std::move (loaded));
    lastTake.publish (nullptr);
    return true;
}

bool SamplerNode::loadFile (const juce::File& file)
{
    const auto loaded = sounds::open (file);
    if (loaded == nullptr || loaded->audio == nullptr)
        return false; // whatever was there stays
    const auto reference = sounds::referenceTo (sounds::Kind::sound, file, loaded);
    setSound (reference.toString(), reference.inPack);
    return true;
}

void SamplerNode::setSound (const juce::String& name, bool inPack)
{
    auto reference = sounds::Reference::fromString (name, inPack);
    const auto found = sounds::fetch (sounds::Kind::sound, reference);
    soundName = reference.toString();
    soundInPack = reference.inPack;
    sound = found;
    builtInName = {};
    recordingId = {};
    currentSample.publish (sounds::audioOf (found)); // see this class's own header comment on the handoff
    lastTake.publish (nullptr);
}

bool SamplerNode::hasLoadedSample() const noexcept
{
    return currentSample.get() != nullptr;
}

std::shared_ptr<const SamplerNode::LoadedSample> SamplerNode::getCurrentSample() const
{
    return currentSample.get();
}

void SamplerNode::reset()
{
    // Playback state only -- the loaded sample itself is untouched, the
    // same way a host transport relocate/loop has no business unloading
    // a file. Manual Play/Stop's own pending flags are deliberately left
    // alone too -- see their own comment where they're declared.
    manualVoice = Voice();
    midiVoice = Voice();
    for (auto& v : polyVoices)
        v = Voice();
    for (auto& v : stolenVoices)
        v = Voice();
    previousMidiNote = -1;
    lastCropStartFrame = -1;
    changingOver = 0;
    firstBlockPlayed = false; // "Play on load" starts again
}

float SamplerNode::noteNumberToSpeedRatio (int noteNumber, float pitchBendSemitones) const noexcept
{
    if (noteNumber < 0)
        return 1.0f; // no note assigned -- an inert fallback; shouldn't be reachable while the owning voice is actually active
    return std::pow (2.0f, ((float) noteNumber + pitchBendSemitones - (float) rootNote.load (std::memory_order_relaxed)) / 12.0f);
}

SamplerNode::Between SamplerNode::framesAround (double position, bool looping, int startFrame, int lengthFrames) noexcept
{
    double p = position;

    if (looping)
    {
        if (p < 0.0 || p >= (double) lengthFrames) // hardly ever: advanceVoice() keeps it inside
        {
            p = std::fmod (p, (double) lengthFrames);
            if (p < 0.0)
                p += lengthFrames;
        }
    }
    else
    {
        p = juce::jlimit (0.0, (double) lengthFrames - 1.0, p);
    }

    const int i0 = juce::jmin ((int) std::floor (p), lengthFrames - 1);
    const int i1 = i0 + 1 < lengthFrames ? i0 + 1 : looping ? 0 : i0; // round to the *start of the crop*, not the next file frame past it

    // Only here, once both neighbours are resolved in crop-relative
    // terms, does the actual file offset get added -- see this method's
    // own header comment.
    return { startFrame + i0, startFrame + i1, p - (double) i0 };
}

float SamplerNode::readRecording (const LoadedSample& sample, int channel, double position, int looped,
                                  int startFrame, int lengthFrames) noexcept
{
    const int total = sample.numFrames + sample.afterEnd;
    const float* data = sample.buffer.getReadPointer (juce::jmin (channel, sample.numChannels - 1));

    const auto at = [data, total] (double p) noexcept
    {
        const int i = (int) std::floor (p);
        const float x = (float) (p - (double) i);
        const auto get = [data, total] (int k) noexcept { return data[juce::jlimit (0, total - 1, k)]; };
        const float y1 = get (i);
        if (juce::exactlyEqual (x, 0.0f))
            return y1; // at its own pitch, exactly what was recorded
        const float y0 = get (i - 1), y2 = get (i + 1), y3 = get (i + 2);
        const float a = 0.5f * (y3 - y0) + 1.5f * (y1 - y2), b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c = 0.5f * (y2 - y0);
        return ((a * x + b) * x + c) * x + y1;
    };

    const double here = startFrame + juce::jlimit (0.0, (double) lengthFrames, position);
    const float value = at (here);
    if (looped == 0)
        return value;

    // Just round the loop: what came after the end it left by (or before the
    // start, going backwards) fades out under this, as far as there is any.
    const double join = juce::jmin (loopJoinSeconds * sample.sampleRate, lengthFrames * 0.5);
    const double since = looped > 0 ? position : lengthFrames - position;
    if (since >= join)
        return value;
    const double there = here + looped * (double) lengthFrames;
    const float under = there >= 0.0 && there <= (double) (total - 1) ? at (there) : 0.0f;
    return under + (value - under) * (float) juce::jlimit (0.0, 1.0, since / join);
}

void SamplerNode::advanceVoice (Voice& voice, const Playing& now, float speedMultiplier,
                                 double attack, double release, float lastTakeGain,
                                 float& outL, float& outR) const noexcept
{
    if (! voice.active)
        return;

    // A seek, or the playhead being held, fades the voice out first, so
    // the jump (or the pause) doesn't click; the seek lands once it's silent.
    const bool quiet = now.holding || voice.pendingSeek >= 0.0;
    if (voice.pendingSeek >= 0.0 && voice.gateEnvelope <= 0.0)
    {
        voice.startAt (voice.pendingSeek);
        voice.pendingSeek = -1.0;
    }

    const double target = voice.held && ! quiet ? 1.0 : 0.0;
    if (voice.gateEnvelope < target)
        voice.gateEnvelope = juce::jmin (target, voice.gateEnvelope + attack);
    else if (voice.gateEnvelope > target)
        voice.gateEnvelope = juce::jmax (target, voice.gateEnvelope - release);

    float l = 0.0f, r = 0.0f;
    const bool stereo = now.sample.numChannels > 1; // a mono file goes to both outputs
    if (! now.sample.recording)
    {
        if (now.cropLength > 0)
        {
            const auto at = framesAround (voice.readPosition, now.loop, now.cropStart, now.cropLength);
            const auto read = [&at] (const float* frames) noexcept
            {
                const float s0 = frames[at.first], s1 = frames[at.second];
                return (float) ((double) s0 + ((double) s1 - (double) s0) * at.fraction);
            };
            l = read (now.sample.buffer.getReadPointer (0));
            r = stereo ? read (now.sample.buffer.getReadPointer (1)) : l;
        }
    }
    else
    {
        const auto read = [&voice, &now] (const LoadedSample& sample, int channel) noexcept
        {
            return readRecording (sample, channel, voice.readPosition, now.loop ? voice.looped : 0, now.cropStart, now.cropLength);
        };
        l = read (now.sample, 0);
        r = stereo ? read (now.sample, 1) : l;
        if (now.lastTake != nullptr && lastTakeGain > 0.0f)
        {
            const float before = read (*now.lastTake, 0);
            l += (before - l) * lastTakeGain;
            r += ((now.lastTake->numChannels > 1 ? read (*now.lastTake, 1) : before) - r) * lastTakeGain;
        }
    }

    const float g = (float) voice.gateEnvelope;
    outL += l * g;
    outR += r * g;

    if (now.holding)
        return; // stays where it is, and stays active, until released

    const double increment = (now.sample.sampleRate / now.engineSampleRate) * (double) speedMultiplier;
    voice.readPosition += increment;

    if (now.loop)
    {
        if (voice.readPosition >= (double) now.cropLength || voice.readPosition < 0.0)
        {
            voice.looped = voice.readPosition < 0.0 ? -1 : 1;
            voice.readPosition = std::fmod (voice.readPosition, (double) now.cropLength);
            if (voice.readPosition < 0.0)
                voice.readPosition += now.cropLength;
        }
    }
    else if (voice.readPosition >= (double) now.cropLength || voice.readPosition < 0.0)
    {
        // Reached an end (End going forward, or Start going backward at
        // negative speed) -- click-guard fades it out from here rather
        // than an instant cut, same as any other stop.
        voice.held = false;
        voice.readPosition = juce::jlimit (0.0, (double) now.cropLength - 1.0, voice.readPosition);
    }

    if (! voice.held && voice.gateEnvelope <= 0.0)
        voice.active = false; // fully faded out and not wanted -- genuinely idle now
}

void SamplerNode::fadeOutStolen (const Voice& voice, int limit) noexcept
{
    if (! voice.active || voice.gateEnvelope <= 0.0)
        return;

    auto* slot = &stolenVoices[0]; // a free one, or the one nearest its end
    for (int i = 0; i < limit; ++i)
        if (auto& v = stolenVoices[(size_t) i]; ! v.active || (slot->active && v.gateEnvelope < slot->gateEnvelope))
            slot = &v;
    *slot = voice;
    slot->held = false; // so it fades
    slot->pendingSeek = -1.0;
}

void SamplerNode::updatePolyVoices (const MidiState* midi, bool onlyWhileHeld, double startPosition, int limit, int inUse) noexcept
{
    const auto playing = juce::Span<Voice> (polyVoices.data(), (size_t) inUse);
    const auto available = juce::Span<Voice> (polyVoices.data(), (size_t) limit);
    const auto& heldNotes = midi != nullptr ? midi->getHeldNotes() : noHeldNotes();

    // Whose key was down last block -- a key down now that wasn't (or one
    // pressed again within the block) is a new press, see below.
    for (auto& v : playing)
    {
        v.keyWasDown = v.noteNumber >= 0 && v.keyDown;
        v.keyDown = v.noteNumber >= 0 && heldNotes.contains (v.noteNumber);
    }

    // Mark each already-assigned voice's own `held` flag -- only actually
    // tracks note-hold state when onlyWhileHeld is on; otherwise a voice
    // keeps `held == true` (playing/looping through release) exactly as
    // it was set when assigned below, per playOnlyWhileMidiHeld's own
    // comment in SamplerNode.h.
    if (onlyWhileHeld)
        for (auto& v : playing)
            if (v.noteNumber >= 0)
                v.held = heldNotes.contains (v.noteNumber);

    for (const int note : heldNotes)
    {
        Voice* existing = nullptr;
        for (auto& v : playing)
        {
            if (v.noteNumber == note)
            {
                existing = &v;
                break;
            }
        }
        if (existing != nullptr)
        {
            // Sticky -- see this class's own header comment -- but the key
            // pressed again plays it again from the start, on the same voice.
            if (! existing->keyWasDown || (midi != nullptr && midi->wasPressed (note)))
            {
                fadeOutStolen (*existing, limit);
                existing->held = true;
                existing->active = true;
                existing->startAt (startPosition);
                existing->gateEnvelope = 0.0;
                existing->assignedAtCounter = ++voiceAssignCounter;
            }
            continue;
        }

        // A key gets a voice only as it goes down, as in OscillatorNode: one
        // whose sample has ended, or whose voice went to a newer key, stays
        // silent until it's pressed again.
        if (midi == nullptr || ! midi->wasPressed (note))
            continue;

        Voice* target = nullptr;
        for (auto& v : available)
        {
            if (v.noteNumber < 0)
            {
                target = &v;
                break;
            }
        }

        // No genuinely free voice (one still finishing its own release
        // fade doesn't count as free -- see the Voice struct's own
        // comment in SamplerNode.h): steal whichever was assigned
        // longest ago.
        if (target == nullptr)
        {
            for (auto& v : available)
                if (target == nullptr || v.assignedAtCounter < target->assignedAtCounter)
                    target = &v;
        }

        fadeOutStolen (*target, limit);
        target->noteNumber = note;
        target->held = true;
        target->keyDown = true;
        target->active = true;
        target->startAt (startPosition); // always a clean retrigger on a fresh assignment -- see this class's own header comment
        target->gateEnvelope = 0.0;
        target->assignedAtCounter = ++voiceAssignCounter;
    }
}

void SamplerNode::process (const BlockContext& ctx)
{
    const RealtimeShared<LoadedSample>::ScopedRead sample (currentSample);
    const RealtimeShared<LoadedSample>::ScopedRead before (lastTake);

    // Always consumed, even with nothing loaded -- otherwise a Play/Stop
    // click before any file is loaded would sit pending and fire
    // unexpectedly the instant one finally is.
    const bool doManualPlay = manualPlayRequested.exchange (false);
    const bool doManualStop = manualStopRequested.exchange (false);

    if (! sample || sample->numFrames <= 0)
    {
        seekRequest.store (-1.0f);
        hidePlayheadsFrom (0);
        audioOutputLeft.buffer.clear (0, ctx.numSamples);
        audioOutputRight.buffer.clear (0, ctx.numSamples);
        audioOutputStereo.buffer.clear (0, ctx.numSamples);
        audioOutputStereo.setMono();
        return;
    }

    const float* speedValues = speedInput.resolve (ctx);
    const float* volumeValues = volumeInput.resolve (ctx);
    const double gateIncrement = 1.0 / (gateRampSeconds * ctx.sampleRate);
    const double releaseIncrement = sample->recording ? 1.0 / (recordingReleaseSeconds * ctx.sampleRate) : gateIncrement;

    // A recording made again while it plays changes over to the new one.
    const int changeLength = juce::jmax (1, (int) (newTakeSeconds * ctx.sampleRate));
    if (sample.get() != playedLast)
    {
        const bool sameAgain = before && before.get() == playedLast && before->recording && sample->recording
                               && before->numFrames == sample->numFrames && juce::exactlyEqual (before->sampleRate, sample->sampleRate);
        changingOver = sameAgain ? changeLength : 0;
        playedLast = sample.get();
    }

    // Start/End, like MIDI pitch below, resolved once a block rather
    // than per-sample -- a crop boundary that moves within a single
    // block would be a strange thing for "crop" to mean, and every
    // voice below reads through this same pair regardless of Loop/
    // MIDI/Poly/manual Play -- see this class's own header comment.
    const float* startValues = startInput.resolve (ctx);
    const float* endValues = endInput.resolve (ctx);
    const float startFrac = juce::jlimit (0.0f, 1.0f, startValues[0]);
    const float endFrac = juce::jlimit (0.0f, 1.0f, endValues[0]);

    int cropStartFrame = (int) std::lround ((double) startFrac * sample->numFrames);
    int cropEndFrame = (int) std::lround ((double) endFrac * sample->numFrames);

    // Clamped and ordered defensively regardless of what Start/End
    // actually are -- a user (or a macro, or a connection) dragging
    // Start past End, or either to the same spot, still produces a
    // valid, at-least-one-frame crop rather than a zero/negative-length
    // region advanceVoice()/framesAround() would have to special-case.
    cropStartFrame = juce::jlimit (0, sample->numFrames - 1, cropStartFrame);
    cropEndFrame = juce::jlimit (cropStartFrame + 1, sample->numFrames, cropEndFrame);
    const int cropLengthFrames = cropEndFrame - cropStartFrame;

    // Voices count their position from Start, so when Start moves, shift
    // them back by the same amount: what's playing keeps its place in the
    // file instead of jumping along with Start. One that Start has moved
    // past lands on Start, with the click-guard fade around the jump.
    // (Positions past End are handled as usual by advanceVoice(): Loop
    // wraps them, otherwise the voice stops.) A newly loaded file starts
    // fresh rather than comparing against the old one's Start.
    if (sample.get() == lastCropSample && lastCropStartFrame >= 0 && cropStartFrame != lastCropStartFrame)
    {
        const double shift = (double) (lastCropStartFrame - cropStartFrame);
        auto keepPlace = [shift] (Voice& v)
        {
            if (! v.active)
                return;
            if (v.pendingSeek >= 0.0)
                v.pendingSeek = juce::jmax (0.0, v.pendingSeek + shift);
            v.readPosition += shift;
            if (v.readPosition < 0.0)
            {
                v.readPosition = 0.0;
                v.pendingSeek = 0.0;
            }
        };
        keepPlace (manualVoice);
        keepPlace (midiVoice);
        for (auto& v : polyVoices)
            keepPlace (v);
    }
    lastCropSample = sample.get();
    lastCropStartFrame = cropStartFrame;

    const bool loopNow = loop.load();
    // Where Play and new notes start: Start, or going backwards, End. (With
    // Loop on, going back past Start comes round to End by itself.)
    const double startPosition = speedValues[0] < 0.0f && ! loopNow ? (double) cropLengthFrames - 1.0 : 0.0;
    // The notes it plays: its MIDI socket's, or (a patch from before MIDI
    // sockets, not yet reloaded) the whole MIDI stream.
    const MidiState* notes = midiInput.midiSource();
    if (notes == nullptr && followMidiPitch.load())
        notes = ctx.midi;
    const bool followMidi = notes != nullptr;
    const bool poly = followMidi && polyMode.load();
    const int limit = getPolyVoices();
    int inUse = maxPolyVoices; // see updatePolyVoices()
    while (inUse > limit && polyVoices[(size_t) inUse - 1].noteNumber < 0)
        --inUse;
    const bool onlyHeld = playOnlyWhileMidiHeld.load();
    const bool retrigger = retriggerOnMidi.load();

    // -- Manual voice: always processed, MIDI-oblivious ("as is") --
    // "Play on load" starts it in the first block with a sample loaded, and
    // only then: ticking it later doesn't start a sample that's already open.
    const bool startNow = ! firstBlockPlayed && playOnLoad.load (std::memory_order_relaxed);
    firstBlockPlayed = true;
    if (doManualPlay || startNow)
    {
        manualVoice.active = true;
        manualVoice.held = true;
        manualVoice.startAt (startPosition);
    }
    if (doManualStop)
        manualVoice.held = false;

    // -- The playhead: a drag on the waveform holds every voice in place
    // and moves them all to where it's dropped (see seekPlayheads()) --
    const bool holding = playheadsHeld.load();
    const float seekTo = seekRequest.exchange (-1.0f);

    // -- MIDI: pitch bend resolved once a block, like every other
    // MIDI-derived value in this engine (see MidiState.h's own comment) --
    float midiPitchBend = 0.0f;
    if (followMidi && notes != nullptr)
        midiPitchBend = notes->getPitchBendSemitones();

    float midiVoiceSpeedRatio = 1.0f;

    if (followMidi && ! poly)
    {
        // getSoundingNote()/isSounding(): a voice's note keeps playing through its release.
        const int currentNote = notes != nullptr ? notes->getSoundingNote() : -1;
        const bool noteHeld = notes != nullptr && notes->isSounding();

        // Edge-detected against the previous block's current note -- see
        // this class's own header comment (retriggerOnMidi) for the
        // honest caveat: this is "the current note changed", not a
        // literal note-on MIDI message, since MidiState's own once-a-
        // block, state-based design doesn't expose the latter.
        const bool noteChanged = currentNote >= 0
                              && (currentNote != previousMidiNote || notes->wasPressed (currentNote)); // or the same key again
        previousMidiNote = currentNote;

        if (noteChanged)
        {
            if (retrigger)
                fadeOutStolen (midiVoice, limit);
            midiVoice.noteNumber = currentNote;
            if (retrigger || ! midiVoice.active)
                midiVoice.startAt (startPosition);
            midiVoice.active = true;
            midiVoice.held = true;
        }

        if (onlyHeld)
            midiVoice.held = noteHeld;

        midiVoiceSpeedRatio = noteNumberToSpeedRatio (midiVoice.noteNumber, midiPitchBend);
    }
    if (doManualStop)
        midiVoice.held = false;

    std::array<float, (size_t) maxPolyVoices> polyVoiceSpeedRatio {};

    if (poly)
    {
        updatePolyVoices (notes, onlyHeld, startPosition, limit, inUse);

        if (doManualStop)
            for (auto& v : polyVoices)
                v.held = false;

        for (int v = 0; v < inUse; ++v)
            polyVoiceSpeedRatio[(size_t) v] = noteNumberToSpeedRatio (polyVoices[(size_t) v].noteNumber, midiPitchBend);
    }

    if (seekTo >= 0.0f)
    {
        const double target = juce::jlimit (0.0, (double) cropLengthFrames - 1.0,
                                            (double) seekTo * sample->numFrames - cropStartFrame);
        for (auto* v : { &manualVoice, &midiVoice })
            if (v->active)
                v->pendingSeek = target;
        for (auto& v : polyVoices)
            if (v.active)
                v.pendingSeek = target;
    }

    // -- Per-sample render: every active voice's own gated, interpolated
    // read summed together, unscaled by how many are sounding at once --
    // the same "a chord is supposed to come out louder" reasoning
    // OscillatorNode's own Poly mode already documents. --
    float* outL = audioOutputLeft.buffer.getWritePointer (0);
    float* outR = audioOutputRight.buffer.getWritePointer (0);

    bool anyStolen = false;
    std::array<float, (size_t) maxPolyVoices> stolenSpeedRatio {};
    for (size_t v = 0; v < stolenVoices.size(); ++v)
        if (stolenVoices[v].active)
        {
            anyStolen = true;
            stolenSpeedRatio[v] = noteNumberToSpeedRatio (stolenVoices[v].noteNumber, midiPitchBend);
        }
    const double stolenIncrement = 1.0 / (stolenFadeSeconds * ctx.sampleRate);

    Playing now { *sample };
    now.lastTake = changingOver > 0 ? before.get() : nullptr;
    now.engineSampleRate = ctx.sampleRate;
    now.loop = loopNow;
    now.holding = holding;
    now.cropStart = cropStartFrame;
    now.cropLength = cropLengthFrames;

    Playing dying = now; // a note cut off fades out whether or not the playhead's held
    dying.holding = false;

    // A recording of a low note, played high up the keyboard, goes faster than a file's Speed allows.
    const float fastest = sample->recording ? 64.0f : maxSpeed, backwards = sample->recording ? -64.0f : minSpeed;

    for (int i = 0; i < ctx.numSamples; ++i)
    {
        float l = 0.0f, r = 0.0f;

        const float baseSpeed = juce::jlimit (minSpeed, maxSpeed, speedValues[i]);
        const float lastTakeGain = (float) juce::jmax (0, changingOver - i) / (float) changeLength;

        advanceVoice (manualVoice, now, baseSpeed, gateIncrement, releaseIncrement, lastTakeGain, l, r);

        if (followMidi && ! poly)
            advanceVoice (midiVoice, now, juce::jlimit (backwards, fastest, baseSpeed * midiVoiceSpeedRatio),
                           gateIncrement, releaseIncrement, lastTakeGain, l, r);

        if (poly)
            for (int v = 0; v < inUse; ++v)
                advanceVoice (polyVoices[(size_t) v], now, juce::jlimit (backwards, fastest, baseSpeed * polyVoiceSpeedRatio[(size_t) v]),
                               gateIncrement, releaseIncrement, lastTakeGain, l, r);

        if (anyStolen)
            for (size_t v = 0; v < stolenVoices.size(); ++v)
                advanceVoice (stolenVoices[v], dying, juce::jlimit (backwards, fastest, baseSpeed * stolenSpeedRatio[v]),
                               stolenIncrement, stolenIncrement, lastTakeGain, l, r);

        outL[i] = l * volumeValues[i];
        outR[i] = r * volumeValues[i];
    }
    if (sample->numChannels > 1 || changingOver > 0)
    {
        juce::FloatVectorOperations::copy (audioOutputStereo.sides.getWritePointer (0), outL, ctx.numSamples);
        juce::FloatVectorOperations::copy (audioOutputStereo.sides.getWritePointer (1), outR, ctx.numSamples);
        audioOutputStereo.mixSides (ctx.numSamples);
    }
    else
    {
        juce::FloatVectorOperations::copy (audioOutputStereo.buffer.getWritePointer (0), outL, ctx.numSamples);
        audioOutputStereo.setMono();
    }
    changingOver = juce::jmax (0, changingOver - ctx.numSamples);

    // Publish where each voice is for the waveform's playheads (-1: not playing).
    static_assert (maxPlayheads == 2 + maxPolyVoices);
    const auto publish = [&] (int index, const Voice& v)
    {
        const bool playing = v.active && (v.held || v.gateEnvelope > 0.0 || holding);
        const double position = v.pendingSeek >= 0.0 ? v.pendingSeek : v.readPosition;
        playheads[(size_t) index].store (playing ? (float) ((cropStartFrame + position) / sample->numFrames) : -1.0f,
                                         std::memory_order_relaxed);
    };
    publish (0, manualVoice);
    publish (1, midiVoice);
    for (int v = 0; v < inUse; ++v)
        publish (2 + v, polyVoices[(size_t) v]);
    playheadsShown = juce::jmax (playheadsShown, (size_t) (2 + inUse));
    hidePlayheadsFrom ((size_t) (2 + inUse));

    // Fully free any Poly voice that finished fading out after release --
    // see updatePolyVoices()'s own comment on why this doesn't happen
    // immediately.
    if (poly)
        for (int v = 0; v < inUse; ++v)
            if (! polyVoices[(size_t) v].active)
                polyVoices[(size_t) v].noteNumber = -1;
}

} // namespace gallium
