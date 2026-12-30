#pragma once

#include "../Graph/Node.h"
#include "../Graph/RealtimeShared.h"
#include "../Graph/MidiState.h"

#include <array>
#include <atomic>
#include <memory>

namespace gallium
{

/**
    A sample player: loads an arbitrary audio file (any format JUCE's own
    juce::AudioFormatManager recognises -- WAV/AIFF/FLAC/MP3/OGG cover
    virtually everything in practice) and plays it back at a modulatable
    speed, with loop, MIDI-triggered/-pitched playback (mono or Poly),
    and manual Play/Stop buttons on the node itself.

    **File loading is message-thread only, playback data handed off to
    the audio thread without a lock** -- through a RealtimeShared (see
    Graph/RealtimeShared.h), the same hazard-pointer handoff GraphEngine
    uses for a whole compiled RenderSequence. loadFile() (called from the
    editor's file chooser) decodes on the message thread -- disk I/O and
    format parsing have no business on the audio thread -- builds a fresh,
    immutable LoadedSample and publishes it. process() reads whichever is
    current, never locking, and a replaced sample is freed off the audio
    thread once it's done with it -- so a load in progress can never hold
    audio up, and the audio thread never reads a buffer being decoded into.

    **Speed is an ordinary InputPort** (constant slider, a connection, or
    a macro -- see Graph/Node.h), a plain multiplier on playback rate:
    1.0 is the file's own natural speed, 2.0 is double speed/up an
    octave, -1.0 plays it backwards at the same rate. Clamped to
    [minSpeed, maxSpeed] for the same reason OscillatorNode clamps
    Frequency -- a defensive bound against whatever an audio-rate
    modulation signal happens to be doing, not a creative limitation
    a plain on-node constant would ever bump into.

    **MIDI adds two independent things, both optional and both off by
    default**, mirroring OscillatorNode's own "Freq follows MIDI" +
    Poly pairing as closely as a sampler's own, different needs allow:
    triggering (a note-on starts the sample playing, per
    retriggerOnMidi's/playOnlyWhileMidiHeld's own rules below) and
    pitch (the held note transposes playback speed around rootNote --
    speed *= 2^((note + pitchBend - rootNote) / 12), the same
    equal-tempered-semitone math virtually every sampler uses for
    keyboard tracking). Both apply together whenever followMidiPitch is
    on; there's no way to get triggering without pitch-tracking or vice
    versa. rootNote ("Root note" on the node) is middle C for a file until
    it's changed; for a recording it's the note that was recorded.

    **Manual Play and the MIDI-triggered voice(s) are genuinely
    independent, not the same voice wearing two hats.** "Stop any/all
    samples that are playing" (this class's own manual Stop) implies
    more than one *can* be playing at once -- press Play, then a MIDI
    note, and both sound together, summed, exactly the way holding a
    chord sums multiple Poly voices together. Manual Play always plays
    the file "as is": Speed's own InputPort still applies (it's a
    always-on property of how this node reads the file, not something
    MIDI-following specifically owns), but never MIDI pitch-tracking,
    triggering, or gating -- those are unconditionally MIDI concepts.

    **Start and End crop the file at the lowest level, not a filter
    layered on top of playback.** Every voice's own read position is
    relative to Start (0.0 always means "wherever Start currently is",
    never literal frame 0 of the underlying file -- see advanceVoice()'s
    own comment), though when Start moves, process() shifts every playing
    voice to compensate, so what's playing keeps its place in the file
    rather than jumping along with Start; looping wraps at End back to Start, not at the file's
    own boundaries; "reaching the end" (non-loop) means reaching End.
    This is deliberate and unconditional -- Loop, MIDI-follow, Poly,
    manual Play, all of it reads through the exact same crop, computed
    once in process() before any voice-specific logic runs at all, so
    there's no separate code path for any combination of settings to
    accidentally bypass it. Fractional (0..1 across the whole file), so
    a crop set against one file means the same relative thing against a
    different one loaded later, rather than needing to be re-entered in
    frames or seconds every time.

    **Every transition -- a voice starting, stopping, reaching the end of
    a non-looping file, being stolen -- goes through the same short
    linear click-guard ramp (gateRampSeconds) OscillatorNode's own MIDI
    mute/unmute and Poly voices use, for exactly the same reason: an
    instant jump into or out of wherever renderSample()'s -- here,
    advanceVoice()'s -- own output happens to be sitting is an
    audible discontinuity almost every time, not a rare edge case. See
    OscillatorNode.h's own header comment (the "click-guard" one) for
    the full reasoning; nothing here differs from it except reading a
    file's own samples in place of a waveform formula.

    **Recordings.** Besides a file or a built-in sample, a Sampler plays
    sounds Gallium recorded itself (LoadedSample::recording):
      - Resample: whatever is wired into its Left and Right is recorded,
        by playing that part of the patch by itself for recordBeats, at
        rootNote (Graph/Resample.h). Those two inputs are never read as
        sound (InputPort::recorded). While they're wired the recording is
        *linked*: Graph/LiveRecordings.h makes it again whenever anything
        behind it changes, so a saved patch doesn't hold it at all.
      - Keep that (Editor/KeepPanel.h), or a linked recording whose source
        has gone: *kept*, saved in the patch itself under an id
        (Graph/Recordings.h).
    It's played by key around rootNote, the note it was recorded at, so that
    key gives back exactly what was recorded. Recordings are read more
    carefully than files, whose sound can't change any more: a curve through
    four samples rather than a line through two, loops joined over a few ms,
    and a longer fade when the key is let go.
*/
class SamplerNode : public Node
{
public:
    explicit SamplerNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;
    void reset() override;

    /**
        Message thread only: decodes `file` in full via
        juce::AudioFormatManager into a fresh LoadedSample and publishes
        it for the audio thread -- see this class's own header comment
        on the handoff. Kept at the file's own native sample rate and
        channel count rather than resampled/downmixed at load time;
        process() itself combines the file's rate against the engine's
        own (plus Speed) into a single fractional read-rate, the same
        way a real-time-varying playback speed has to be handled
        regardless, so there's no separate resampling step to duplicate
        that logic in.

        Changes nothing on failure -- an unreadable/missing/corrupt file,
        or one there's no reader for -- rather than replacing a working
        sample with silence. Returns whether it loaded.
    */
    bool loadFile (const juce::File& file);

    /**
        Plays the audio file a patch means by `name` ("my kick.wav", with its
        id after it if it's known: Graph/Sounds.h), or by where it is in a pack
        ("Night Shift/Samples/Tone.wav"). If it can't be found, or this
        computer can't play it, that's silent, and isMissing(): the name is
        kept, so that saving the patch loses nothing. Message thread.
    */
    void setSound (const juce::String& name, bool inPack);

    /** What a patch calls the file it plays, id and all. Empty for a built-in sample, a recording, or nothing. */
    const juce::String& getSoundName() const noexcept { return soundName; }
    bool isSoundInPack() const noexcept { return soundInPack; }

    /** Whether it should play a file, or a recording, that isn't here. */
    bool isMissing() const { return (soundName.isNotEmpty() || recordingId.isNotEmpty()) && ! hasLoadedSample(); }

    /** Whether that's because this computer can't play that type of file: it's here, and saved with the song. */
    bool isUnplayable() const { return sound != nullptr && ! hasLoadedSample(); }

    /**
        Plays one of the samples built into Gallium (Graph/SampleLibrary.h)
        instead of a file: `name` is the sample's name, "Tape Flute". A
        patch stores the name, not the audio, so it works on any computer.
        Leaves the current sample in place if there's no such sample, the
        same as a file that won't load. Message thread.
    */
    bool loadBuiltIn (const juce::String& name);

    /** The built-in sample playing, or empty when it's a file (or nothing). */
    const juce::String& getBuiltInName() const noexcept { return builtInName; }

    /** Uses `other`'s already-decoded sample -- for a voice's copy of this node. Message thread. */
    void shareSampleFrom (const SamplerNode& other);

    struct LoadedSample;

    /** Plays `sound`, a recording, instead of whatever it had. In place of
        the last take of the same thing it carries on where that was, so a
        note that's sounding plays on. `keptId`: what a patch calls it, its id
        (Graph/Recordings.h) or its file ("Bass recording.wav": Graph/Sounds.h),
        or empty for one that's linked. Message thread. */
    void setRecording (std::shared_ptr<const LoadedSample> recording, const juce::String& keptId);

    /** The id of the kept recording it plays, or what its file is called, or empty. */
    const juce::String& getRecordingId() const noexcept { return recordingId; }

    /** Whether it plays a recording at all, linked or kept. */
    bool hasRecording() const;

    /** Whether something is wired in to be recorded. */
    bool isLinked() const noexcept
    {
        return recordLeft.mode.load() == InputSourceMode::connection || recordRight.mode.load() == InputSourceMode::connection;
    }

    /** Whether it has anything to play. */
    bool hasLoadedSample() const noexcept;

    // -- Manual transport, called from the node's own Play/Stop buttons --
    // consumed (read and reset) once each by process(), the same
    // "request flag, audio thread drains it" shape
    // MacroParameterPool/other cross-thread triggers in this codebase
    // already use, rather than a lock for what's a single, rare,
    // message-thread-originated event.
    void triggerManualPlay() noexcept { manualPlayRequested = true; }
    void triggerManualStop() noexcept { manualStopRequested = true; }

    // -- The playhead, shown and dragged on the node's waveform ----------
    // One per voice that's playing (Play, the MIDI voice, each Poly
    // voice): where it is, as a fraction of the whole file (the same
    // scale as Start and End), or -1 when that voice isn't playing.
    // Written by process() once a block.
    static constexpr int maxPlayheads = 2 + 32; // manual + MIDI + maxPolyVoices (checked in SamplerNode.cpp)
    std::array<std::atomic<float>, (size_t) maxPlayheads> playheads;

    /** Moves every playing voice to `fileFraction` (0 - 1 across the
        whole file, kept within Start - End), with a quick fade around
        the jump so it doesn't click. Applied on the next block. */
    void seekPlayheads (float fileFraction) noexcept { seekRequest.store (fileFraction); }

    /** While held, every playing voice fades out and stays where it is
        (so the playhead can be dragged without it running off); when
        released they carry on from wherever they were moved to. */
    void holdPlayheads (bool shouldHold) noexcept { playheadsHeld.store (shouldHold); }

    /** Playing per note (in a voice box), the copies play and this one
        doesn't: show where each playing copy is. VoiceGroup calls it once a
        piece with the copies that are sounding. Audio thread. */
    void showPlayheadsOf (const SamplerNode* const* playingCopies, size_t count) noexcept
    {
        std::array<float, (size_t) maxPlayheads> shown;
        size_t slot = 0;
        for (size_t c = 0; c < count; ++c)
        {
            const auto* copy = playingCopies[c];
            if (copy == nullptr || slot >= shown.size())
                continue;
            for (size_t p = 0; p < 2; ++p) // a copy plays one note, so it has no more
            {
                const float at = copy->playheads[p].load (std::memory_order_relaxed);
                if (at >= 0.0f && slot < shown.size())
                    shown[slot++] = at;
            }
        }
        for (size_t i = 0; i < slot; ++i)
            playheads[i].store (shown[i], std::memory_order_relaxed);
        hidePlayheadsFrom (slot);
    }

    std::atomic<bool> loop { false };

    // Starts playing by itself, as if Play had been pressed, when the patch
    // is opened (and again after the host resets the plugin). Stop still
    // stops it. Not used by a voice's copy: those play notes.
    std::atomic<bool> playOnLoad { false };

    // Patches saved before MIDI sockets turned MIDI on with this switch
    // (the text format's "midi": true). Loading one wires the MIDI socket
    // up instead and clears this (MidiMigration); while it's set the
    // Sampler still follows the whole MIDI stream, as it used to.
    std::atomic<bool> followMidiPitch { false };

    // Only ever does anything while followMidiPitch is also on -- same
    // "silently inert outside the one combination it needs" convention
    // OscillatorNode's own Poly uses. Each currently-held note gets its
    // own independent voice (own read position, own gate) rather than
    // the single, monophonic last-note-priority voice used otherwise.
    std::atomic<bool> polyMode { false };

    // Only shown/meaningful in the editor while followMidiPitch is on,
    // same as polyMode -- but, unlike polyMode, applies whether or not
    // Poly is also on. When true, a voice (the single MIDI voice, or
    // each Poly voice independently) only sounds while its own note is
    // currently held, fading via the click-guard the instant it isn't
    // -- when false, once triggered a voice keeps playing (looping, if
    // Loop is also on) regardless of the note's own hold state, only
    // stopping at the file's own end (non-loop), being stolen for a new
    // note (Poly, once every voice is already in use), or an explicit
    // manual Stop.
    std::atomic<bool> playOnlyWhileMidiHeld { false };

    // Only shown/meaningful while followMidiPitch is on, and only ever
    // affects the single, non-Poly MIDI voice -- a freshly assigned Poly
    // voice always starts from position 0 regardless of this setting,
    // the same unconditional "clean retrigger on every note-on"
    // OscillatorNode's own Poly voices already use, since a *newly
    // assigned* voice starting anywhere but the beginning has no
    // sensible alternative meaning. For the single MIDI voice
    // specifically, which note-to-note keeps the *same* voice rather
    // than getting a fresh one every time, this is what decides between
    // "every new note restarts the sample from the top" (true) and "a
    // new note only changes pitch -- playback position keeps going
    // unless nothing was already playing" (false).
    std::atomic<bool> retriggerOnMidi { false };

    static constexpr float minSpeed = -8.0f;
    static constexpr float maxSpeed = 8.0f;

    // How many notes Poly plays at once: see OscillatorNode's.
    static constexpr int maxPolyVoices = 32, defaultPolyVoices = 8;
    void setPolyVoices (int count) noexcept { polyVoiceCount.store (juce::jlimit (1, maxPolyVoices, count), std::memory_order_relaxed); }
    int getPolyVoices() const noexcept { return polyVoiceCount.load (std::memory_order_relaxed); }

    // The note MIDI pitch-tracking treats as "unmodified speed" unless
    // rootNote says otherwise: middle C, as it always was for a file.
    static constexpr int midiRootNote = 60;

    // The key that plays the sample as it is. For a linked recording, also
    // the note it's made at.
    std::atomic<int> rootNote { midiRootNote };

    // How a linked recording is made (message thread; Graph/Resample.h):
    // how long, in quarter notes, and which take of whatever is random in it.
    double recordBeats = 4.0;
    int recordTake = 0;

    // Which recipe the linked recording it has now was made from (its id()),
    // or empty before there is one; and what's going on with it, for the
    // editor. Message thread; LiveRecordings.h.
    juce::String madeFrom;
    enum class RecordingState { ready, making, goesRound, hearsInput, failed };
    RecordingState recordingState = RecordingState::ready;
    bool recordingIsRandom = false; // another take of it would be different
    bool recordingHearsNotes = true; // it's another sound at another note
    static constexpr double minRecordBeats = 0.25, maxRecordBeats = 64.0;

    // See OscillatorNode.h's own gateRampSeconds for the full reasoning
    // -- identical value, identical purpose, applied to every voice
    // transition here instead.
    static constexpr double gateRampSeconds = 0.001;

    // How long a note takes to fade when a newer one takes its voice, or
    // its own key starts it again (see OscillatorNode's).
    static constexpr double stolenFadeSeconds = 0.004;

    // For recordings: the fade as a key is let go, the join when one loops
    // (and what's kept after its end for that), and the change from one take
    // to the next.
    static constexpr double recordingReleaseSeconds = 0.008;
    static constexpr double loopJoinSeconds = 0.005;
    static constexpr double newTakeSeconds = 0.01;

    // Plays, transposes and (with Poly) layers the notes of whatever MIDI
    // In it's wired to -- what "MIDI" means everywhere in this class's
    // comment. Unwired, the Sampler ignores MIDI and plays only from its
    // Play button.
    InputPort& midiInput;
    InputPort& speedInput;

    // Together, define the region of the file this node treats as "the
    // sample" for every purpose -- looping wraps within [Start, End),
    // not the file's own boundaries; "reaching the end" (non-loop) means
    // reaching End; retriggering (any voice, any trigger source) means
    // jumping to Start, not literal frame 0 of the underlying file. This
    // applies identically regardless of Loop/MIDI/Poly/manual Play --
    // see advanceVoice()'s own comment for exactly how. Fractional
    // (0..1 across the whole file, not frames or seconds) specifically
    // so a crop set before a file is loaded, or against one file, still
    // means the same *relative* thing against a different one loaded
    // later -- see the editor's own SampleWaveformDisplay for where a
    // user actually sets these. Start defaults to 0.0, End to 1.0 -- the
    // entire file, unmodified, until a user explicitly crops it.
    InputPort& startInput;
    InputPort& endInput;

    // The output level: 1 plays the file as recorded. Scales every voice.
    InputPort& volumeInput;

    // What to record, rather than play: see "Recordings" in the class
    // comment. With only one wired, it's recorded for both sides. Last, and
    // drawn on the waveform instead of among the sockets.
    InputPort& recordLeft;
    InputPort& recordRight;

    OutputPort& audioOutputLeft;
    OutputPort& audioOutputRight;
    OutputPort& audioOutputStereo; // the two of them in one cable

    // An immutable snapshot of one fully-decoded file -- see this
    // class's own header comment on the handoff. Never mutated once
    // published; loadFile() always builds a brand new instance rather
    // than modifying one that might already be in the audio thread's
    // own hands. Public (unlike the rest of this node's playback
    // internals) specifically so the editor can read it too --
    // SampleWaveformDisplay draws from the same buffer this struct
    // holds, via getCurrentSample()'s own thread-safe handoff below,
    // rather than a second, separately-maintained copy of the decoded
    // audio.
    struct LoadedSample
    {
        juce::AudioBuffer<float> buffer;
        double sampleRate = 44100.0;
        int numFrames = 0;
        int numChannels = 0;

        // One of Gallium's own recordings, not a file: see "Recordings" in
        // the class comment. The buffer then goes on for afterEnd frames past
        // numFrames, with what came next, so it can loop without a click.
        bool recording = false;
        int afterEnd = 0;
    };

    /**
        Thread-safe (message thread or audio thread): returns whatever
        sample is currently published, via the same brief-lock handoff
        process() itself uses -- see this class's own header comment.
        nullptr if nothing has been successfully loaded yet. The editor
        calls this from the message thread to draw the waveform; nothing
        audio-thread-only about the method itself.
    */
    std::shared_ptr<const LoadedSample> getCurrentSample() const;

private:
    // Audio-thread-only state for one playing (or fading out) instance
    // of the sample -- shared shape for the manual voice, the single
    // MIDI voice, and every Poly voice, even though noteNumber/
    // assignedAtCounter only mean anything for the last of those (see
    // OscillatorNode.h's own Voice struct for the identical pattern and
    // the identical reasoning: one shared shape rather than three
    // near-duplicate ones).
    struct Voice
    {
        double readPosition = 0.0;
        bool active = false; // still sounding OR still fading out after release -- see OscillatorNode.h's own Voice::gateEnvelope comment for why this isn't simply "== held"
        bool held = false;   // should this voice be audible right now (target gateEnvelope ramps toward)
        double gateEnvelope = 0.0;
        int noteNumber = -1; // Poly voices only
        uint64_t assignedAtCounter = 0; // Poly voices only -- stealing order, see updatePolyVoices()
        bool keyDown = false, keyWasDown = false; // Poly voices only -- this block's and the last's, see updatePolyVoices()
        double pendingSeek = -1.0; // crop-relative position to jump to once faded out (seekPlayheads()); -1 = none
        int looped = 0; // which way it last went round: 1 past End, -1 past Start, 0 not since it started

        void startAt (double position) noexcept { readPosition = position; looped = 0; }
    };

    /** Everything about this block a voice plays by. */
    struct Playing
    {
        const LoadedSample& sample;
        const LoadedSample* lastTake = nullptr; // the recording before this one, while changing over
        double engineSampleRate = 44100.0;
        bool loop = false, holding = false;
        int cropStart = 0, cropLength = 1;
    };

    // Advances `voice` by exactly one sample against `now.sample`, at
    // `speedMultiplier` (already including Speed's own resolved value,
    // any MIDI pitch ratio, and this class's own [minSpeed, maxSpeed]
    // clamp -- callers compute that once per relevant voice per block,
    // not fresh in here, since MIDI pitch in particular is resolved
    // once a block like every other MIDI-derived value in this engine,
    // not sample-accurately), and accumulates its own gated L/R
    // contribution into outL/outR. No-op if the voice isn't active.
    // Handles the gate ramp, the interpolated read, advancing/wrapping
    // (or, non-loop, detecting the file's end and starting the same
    // gate ramp back down) and, once a fully faded-out voice is no
    // longer held, retiring it (active = false) -- all the same
    // per-voice bookkeeping regardless of which of the three voice
    // roles above is passed in.
    //
    // `voice.readPosition` is always relative to `cropStartFrame` --
    // 0.0 always means "the start of the (possibly cropped) sample",
    // never literal frame 0 of the underlying file, so every existing
    // "reset to 0" (a retrigger, a fresh Poly assignment, manual Play)
    // stays correct unchanged regardless of where Start/End currently
    // are -- only this method, and framesAround() below it, need
    // to know the actual file offset at all. Looping and non-loop
    // end-detection both operate against `cropLengthFrames`, not
    // `sample.numFrames` -- see process()'s own comment for how those
    // two are computed from the Start/End InputPorts each block.
    void advanceVoice (Voice& voice, const Playing& now, float speedMultiplier,
                        double attack, double release, float lastTakeGain,
                        float& outL, float& outR) const noexcept;

    // The two frames either side of a fractional position, to read a file
    // between in a straight line -- the same simple, unapologetically
    // non-band-limited approach OscillatorNode's own renderSample() already
    // takes for waveform generation (see its own header comment on why
    // that's a fine starting point), applied here to file playback instead.
    // `position` is crop-relative (0 == cropStartFrame) -- wrapping
    // (`looping`, via std::fmod, so it's correct for a speedMultiplier
    // of either sign) or clamping both happen entirely within
    // [0, lengthFrames) in that crop-relative space, including which
    // neighbouring frame gets interpolated against at either edge (so a
    // loop wraps against the *other end of the crop*, not the next
    // frame in the underlying file past End) -- only the final buffer
    // index, once both neighbours are already resolved, has
    // `startFrame` added to translate into the file's own frame space.
    struct Between { int first, second; double fraction; };
    static Between framesAround (double position, bool looping, int startFrame, int lengthFrames) noexcept;

    /** The same for a recording: a smooth curve through the four nearest
        samples, and across the join when it loops. */
    static float readRecording (const LoadedSample& sample, int channel, double position, int looped,
                                int startFrame, int lengthFrames) noexcept;

    // Reconciles polyVoices against `heldNotes` for the current block --
    // structurally identical to OscillatorNode::updatePolyVoices() (see
    // its own comment for the full reasoning on sticky assignment,
    // oldest-voice stealing, and why a released voice isn't immediately
    // freed): marks each already-assigned voice's own `held` flag, then
    // assigns any held note without a voice yet to the lowest genuinely
    // free one (or steals the oldest already-assigned voice if none is
    // free), always starting a freshly (re)assigned voice at position 0
    // -- see retriggerOnMidi's own comment for why that's unconditional
    // here even though the single MIDI voice's own retrigger is not.
    // `limit` and `inUse` are OscillatorNode's too.
    void updatePolyVoices (const MidiState* midi, bool onlyWhileHeld, double startPosition, int limit, int inUse) noexcept;

    float noteNumberToSpeedRatio (int noteNumber, float pitchBendSemitones) const noexcept;

    juce::String soundName;                 // message-thread bookkeeping -- see getSoundName()
    bool soundInPack = false;
    std::shared_ptr<const void> sound;      // held on to, also when it can't be played (Graph/Sounds.h)
    juce::String builtInName;               // message-thread bookkeeping -- see getBuiltInName()
    juce::String recordingId;               // message-thread bookkeeping -- see getRecordingId()

    // The decoded sample, handed to the audio thread without a lock -- see
    // this class's own header comment.
    RealtimeShared<LoadedSample> currentSample;

    // The recording before the current one, still there to change over from.
    RealtimeShared<LoadedSample> lastTake;
    const LoadedSample* playedLast = nullptr; // audio thread: which one last block played
    int changingOver = 0;                     // audio thread: samples of the change still to go

    Voice manualVoice;
    Voice midiVoice; // the single, non-Poly MIDI-tracked voice
    std::array<Voice, (size_t) maxPolyVoices> polyVoices;
    uint64_t voiceAssignCounter = 0;

    // Notes cut off by a newer one, or by their own key starting them
    // again: copies that play on while they fade out, so it doesn't click.
    std::array<Voice, (size_t) maxPolyVoices> stolenVoices;
    void fadeOutStolen (const Voice& voice, int limit) noexcept;
    std::atomic<int> polyVoiceCount { defaultPolyVoices };

    // Audio thread: no playhead is showing from this one on.
    size_t playheadsShown = 0;
    void hidePlayheadsFrom (size_t first) noexcept
    {
        for (size_t i = first; i < playheadsShown; ++i)
            playheads[i].store (-1.0f, std::memory_order_relaxed);
        playheadsShown = first;
    }

    int previousMidiNote = -1; // edge detection for the single MIDI voice's own retrigger -- see process()

    // Where Start was last block, and in which file, so playing voices keep
    // their place in the file when Start moves -- see process().
    const LoadedSample* lastCropSample = nullptr;
    int lastCropStartFrame = -1;

    bool firstBlockPlayed = false; // audio thread: playOnLoad has had its one chance to start it -- see process()
    std::atomic<bool> manualPlayRequested { false };
    std::atomic<bool> manualStopRequested { false };

    std::atomic<float> seekRequest { -1.0f }; // see seekPlayheads()
    std::atomic<bool> playheadsHeld { false }; // see holdPlayheads()
};

} // namespace gallium
