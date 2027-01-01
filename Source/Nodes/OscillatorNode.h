#pragma once

#include "../Graph/Node.h"
#include "../Graph/RealtimeShared.h"
#include "BandLimitedWaves.h"
#include "EnvelopeNode.h"
#include "CustomWave.h"
#include "HalfBand.h"
#include "Unison.h"
#include "Warps.h"
#include "Wavetable.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace gallium
{

/**
    A generator node: one frequency input (constant, signal, or MIDI-driven),
    a Detune offset on top of it (see detuneInput's own comment for what
    that does and doesn't cover), one audio output. Fully implemented.

    Frequency has two modes, chosen on the node itself (see
    Editor/OscillatorNodeComponent):
      - Hz (default): the frequency input's resolved value is used
        directly, clamped to [minHz, maxHz].
      - BPM: which frequencies are reachable is controlled by three
        independent toggles (any combination, including none, in which
        case BPM mode falls back to passing the raw value through
        unclamped): straight note values (1/128 note through 4 whole
        notes), their triplet equivalents, and their dotted equivalents.
        See Graph/TempoSync.h for the shared math, used identically by
        DelayNode's own BPM mode.

    BPM mode has two different ways of turning "which note length" into
    "what frequency right now", controlled by followLiveTempo (default
    off) -- and only while the input is a plain on-node constant, not an
    external connection or MIDI (see below for that case):
      - off (default): the frequency is computed directly from a *fixed*
        musical length (anchoredLengthInQuarterNotes, e.g. "exactly one
        quarter note") and the host's *live* tempo, fresh every block --
        freq = liveBpm / (60 * length). This is a plain proportional
        relationship with no search involved, so it updates smoothly and
        automatically the instant tempo changes, with no possibility of
        landing on a different note length than the one chosen -- that
        only changes when the editor calls setAnchoredLength() (a new
        step picked on the slider) or the mode is re-entered.
      - on: the *frequency* itself is what's searched for on every block,
        snapped to the nearest of a full candidate set rebuilt from live
        tempo every time -- this is closer to a classic "sync" knob that
        can occasionally jump to a different note length altogether if
        tempo swings far enough, rather than smoothly tracking one fixed
        length. Also always used when the input is a connection or MIDI,
        regardless of this flag: a continuously modulated raw value has no
        single "chosen length" to anchor to in the first place.

    lastKnownBpm always reflects the live host tempo unconditionally,
    regardless of any of the above -- it's what the UI reads to build its
    own display and what a fresh anchoredLengthInQuarterNotes gets derived
    from.

    **Poly**, off by default, only ever does anything while Frequency is
    both in Hz mode *and* following MIDI note pitch (frequencyInput's mode
    is `midi` with `midiType == noteFrequencyHz`) -- the one combination
    where "more than one frequency at once" is actually a coherent musical
    idea; it's silently inert in BPM mode or with any other Frequency
    source, rather than an error, the same way e.g. Live Tempo already
    only does anything in one specific combination of settings elsewhere
    in this class. With it on, this single node becomes genuinely
    polyphonic -- hold a chord, hear a chord -- entirely on its own,
    without the rest of the graph needing to know or care: every currently
    held MIDI note (MidiState::getHeldNotes(), not just the single "last
    note" every other MIDI-driven InputPort still follows) gets its own
    independent voice (its own phase, at its own pitch), and every active
    voice's waveform is summed together into this node's one audio
    output, unscaled by how many notes happen to be held -- a chord is
    supposed to come out louder than a single note, the same as a real
    instrument, and `AudioOutputNode` no longer hard-limits its own output
    at all, so a full chord genuinely does come out louder rather than
    being squashed back down to what one note alone would measure.

    Up to getPolyVoices() notes at once; holding more than that steals the
    voice that was assigned longest ago (a standard, simple stealing rule
    -- see updatePolyVoices()). Voice assignment is "sticky": once a voice
    is bound to a note, it keeps sounding at exactly that note's own pitch
    for as long as that note stays held, regardless of what happens to any
    *other* note -- releasing one note of a chord never bends or reassigns
    any of the others, only silences the one voice that note itself was
    using. A newly assigned voice always starts from phase 0 (a clean
    retrigger on every note-on, the same convention most subtractive
    synths -- including the one this was modelled on -- use by default),
    not from wherever some *other* note's voice currently happens to be.

    **The MIDI-follow mute/unmute (and every Poly voice's own note-on/
    note-off) ramps through a short click-guard envelope, gateRampSeconds
    long, rather than switching instantly.** Going instantly from silence
    to renderSample()'s own output (or back) is a real, audible
    discontinuity almost always, not a rare edge case -- renderSample()
    at an arbitrary phase is essentially never sitting at exactly 0 the
    moment a note starts or stops, so an instant jump reaches straight
    into a click every time rather than occasionally. A linear ramp this
    short (a millisecond or less, tens of samples at any real sample
    rate) removes the discontinuity itself without being long enough to
    read as an actual fade -- see process()/processPoly() for where this
    is applied, and gateEnvelope's/Voice::gateEnvelope's own comments for
    the per-voice bookkeeping this needs in Poly mode specifically (a
    released voice keeps sounding, fading, until its own ramp finishes,
    rather than being freed for reassignment the instant its note lets go).

    Saw, square and triangle are band-limited, so high notes don't alias --
    see BandLimitedWaves.h. Custom waves use band-limited tables instead
    (CustomWave.h), so do wavetables (Wavetable.h), and a sine needs neither.

    **A wavetable** is a row of waves, which WT Position moves through: see
    tablePositionInput. Like a Sampler's file, it's a file a patch names, or one
    that's built in (Graph/WavetableLibrary.h).

    **Phase**, also known as FM, pushes the wave back and forth by whatever
    sound is wired into it (see phaseInput), which gives it new harmonics
    without moving its pitch.

    renderSample()'s raw waveform math is full-scale (a +-1.0 peak for
    every shape), then scaled down by outputGain before ever leaving this
    node -- see outputGain's own comment below for exactly why and how
    that figure was chosen.
*/
class OscillatorNode : public Node
{
public:
    enum class Waveform : int
    {
        sine = 0,
        saw,
        square,
        triangle,
        custom, // its own drawn or additive shape -- see setCustomWave()
        wavetable // a row of them -- see setTable()
    };

    // -- Its wavetable. Message thread, but for what getTable() gives. --

    /** Plays the wavetable in an audio file. Changes nothing if there isn't one in it. */
    bool loadTable (const juce::File& file);

    /** Plays the wavetable a patch means by `name`: a built-in one ("Growl"),
        or a file ("Mine.wav", with its id after it if it's known: Graph/Sounds.h),
        or by where that is in a pack. If it can't be found that's silent, and
        isTableMissing(): the name is kept, so that saving the patch loses nothing. */
    void setTable (const juce::String& name, bool inPack);

    /** Plays waves written out in a patch: lists of numbers from -1 to 1, each
        one cycle of any length. False if that isn't what this is. */
    bool setTableWaves (const juce::var& lists);

    /** Plays waves that were just made, in the editor or from a sound: a file
        called `name`, though there's none of it until the patch is saved. */
    void setOwnTable (const float* waves, int numWaves, const juce::String& name);

    /** Plays a table for now, whatever a patch would say it plays: while one's being drawn. */
    void tryTable (std::shared_ptr<const Wavetable> tableToPlay) { table.publish (std::move (tableToPlay)); }

    /** Plays the same table as another. */
    void shareTableFrom (const OscillatorNode& other);

    /** What a patch calls it, id and all; empty for none, or for one that's written out. */
    const juce::String& getTableName() const noexcept { return tableName; }
    bool isTableInPack() const noexcept { return tableInPack; }
    const juce::var& getTableWaves() const noexcept { return tableWaves; }

    std::shared_ptr<const Wavetable> getTable() const { return table.get(); }
    /** Whether it has one, whatever it's playing now. */
    bool hasTable() const { return tableName.isNotEmpty() || tableWaves.isArray(); }
    bool isTableMissing() const { return tableName.isNotEmpty() && table.get() == nullptr; }

    /** Where it is in the table: 3.25 is a quarter of the way from the fourth
        wave to the fifth. As it plays, or as it's set before it has. */
    float getShownTablePosition() const;

    /** Gives it a custom shape (and makes it playable as Waveform::custom).
        Builds the band-limited tables here, so: message thread. */
    void setCustomWave (const CustomWave::Shape& shape);

    /** Its custom shape, and whether it has one. Message thread. */
    const CustomWave::Shape& getCustomWave() const noexcept { return customShape; }
    bool hasCustomWave() const noexcept { return customSet; }
    int getCustomWaveVersion() const noexcept { return customVersion; } // changes with every setCustomWave()

    enum class FrequencyMode : int
    {
        hz = 0,
        bpm = 1
    };

    explicit OscillatorNode (juce::String nodeId);

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (const BlockContext& ctx) override;
    void reset() override;

    void setWaveform (Waveform w) noexcept { waveform.store ((int) w, std::memory_order_relaxed); }
    Waveform getWaveform() const noexcept { return (Waveform) waveform.load (std::memory_order_relaxed); }

    // Changing mode invalidates any previously anchored length -- see
    // hasAnchoredLength below -- so BPM mode always starts from a fresh
    // anchor derived from whatever the input's constant value currently
    // is, not a stale one from the last time BPM mode was active.
    void setFrequencyMode (FrequencyMode m) noexcept
    {
        frequencyMode.store ((int) m, std::memory_order_relaxed);
        hasAnchoredLength.store (false, std::memory_order_relaxed);
        noteLengthChosen.store (false, std::memory_order_relaxed);
    }
    FrequencyMode getFrequencyMode() const noexcept { return (FrequencyMode) frequencyMode.load (std::memory_order_relaxed); }

    // "4/4" / "Trip" / "Dot" in the editor -- independent, any combination.
    // Only consulted when getFrequencyMode() == bpm.
    void setSyncStraight (bool enabled) noexcept { syncStraight.store (enabled, std::memory_order_relaxed); }
    bool getSyncStraight() const noexcept { return syncStraight.load (std::memory_order_relaxed); }
    void setSyncTriplet (bool enabled) noexcept { syncTriplet.store (enabled, std::memory_order_relaxed); }
    bool getSyncTriplet() const noexcept { return syncTriplet.load (std::memory_order_relaxed); }
    void setSyncDotted (bool enabled) noexcept { syncDotted.store (enabled, std::memory_order_relaxed); }
    bool getSyncDotted() const noexcept { return syncDotted.load (std::memory_order_relaxed); }

    // Published once per block from process() (audio thread), read by
    // OscillatorNodeComponent's timer (UI thread) so the BPM-mode step
    // slider can track a modulated/connected input live, snapped to
    // whichever step it's currently nearest -- not just the on-node
    // constant the user last dragged it to.
    double getLastKnownBpm() const noexcept { return lastKnownBpm.load (std::memory_order_relaxed); }
    float getLastEffectiveFrequencyHz() const noexcept { return lastEffectiveFrequencyHz.load (std::memory_order_relaxed); }

    /** It (or, in a voice box, a copy of it) has played at least one block, so the values above are real. */
    bool hasRunOnce() const noexcept { return hasRun.load (std::memory_order_relaxed); }

    void setFollowLiveTempo (bool enabled) noexcept { followLiveTempo.store (enabled, std::memory_order_relaxed); }
    bool getFollowLiveTempo() const noexcept { return followLiveTempo.load (std::memory_order_relaxed); }

    /** An LFO that goes all the way from -1 to 1 instead of being as loud as a
        sound (see outputGain), so that a Range it goes through gets from its
        Min to its Max. Only in BPM mode: at a pitch it would be a very loud one. */
    void setFullRange (bool enabled) noexcept { fullRange.store (enabled, std::memory_order_relaxed); }
    bool isFullRange() const noexcept { return fullRange.load (std::memory_order_relaxed); }

    // See this class's own header comment for what this actually does and
    // the one specific combination of other settings it requires to do
    // anything at all. Not an InputPort -- a plain on/off setting, the
    // same reasoning FilterNode's Slope already documents for why a
    // handful of node-level settings in this codebase are deliberately
    // not modulatable InputPorts: there's no meaningful value "between"
    // off and on the way there is between two Hz values.
    void setPolyMode (bool enabled) noexcept { polyMode.store (enabled, std::memory_order_relaxed); }
    bool getPolyMode() const noexcept { return polyMode.load (std::memory_order_relaxed); }

    // The musical length (in quarter notes) the direct, no-search
    // computation above uses -- e.g. 1.0 for exactly a quarter note. Set
    // by the editor when the user picks a new step on the slider; falls
    // back to a lazy one-time self-initialization inside process() if
    // nothing has set one yet (e.g. right after loading a saved patch,
    // before the editor has been opened -- audio can run before the UI
    // ever exists at all).
    void setAnchoredLength (double lengthInQuarterNotes) noexcept
    {
        anchoredLengthInQuarterNotes.store (lengthInQuarterNotes, std::memory_order_relaxed);
        hasAnchoredLength.store (true, std::memory_order_relaxed);
    }
    double getAnchoredLength() const noexcept { return anchoredLengthInQuarterNotes.load (std::memory_order_relaxed); }

    // The same, chosen by the user or read from a saved patch rather than
    // worked out from the constant: it's saved ("notelength"), so the patch
    // opens with the same note length at any tempo.
    void chooseNoteLength (double lengthInQuarterNotes) noexcept
    {
        setAnchoredLength (lengthInQuarterNotes);
        noteLengthChosen.store (true, std::memory_order_relaxed);
    }
    bool isNoteLengthChosen() const noexcept { return noteLengthChosen.load (std::memory_order_relaxed); }

    static constexpr float minHz = 0.001f;
    static constexpr float maxHz = 20000.0f;

    // How many notes Poly plays at once. 8 unless the patch says ("voices"),
    // which is what it always was before 0.1.5: a patch without it has to go on
    // playing 8, taking the oldest one's voice for a ninth.
    static constexpr int maxPolyVoices = 32, defaultPolyVoices = 8;
    void setPolyVoices (int count) noexcept { polyVoices.store (juce::jlimit (1, maxPolyVoices, count), std::memory_order_relaxed); }
    int getPolyVoices() const noexcept { return polyVoices.load (std::memory_order_relaxed); }

    // See this class's own header comment on the click-guard ramp. 1ms --
    // short enough that it's never audible as an actual fade (at 44.1kHz
    // that's under 45 samples), long enough that a linear ramp across it
    // has no meaningful discontinuity of its own left for anything
    // downstream to pick up on.
    static constexpr double gateRampSeconds = 0.001;

    // How long a note takes to fade when a newer one takes its voice.
    // Longer than gateRampSeconds because it can be at full level, with
    // several cut at once by a chord.
    static constexpr double stolenFadeSeconds = 0.004;

    // A fixed, uniform gain applied to every waveform's raw output,
    // regardless of shape -- this node's own renderSample() otherwise
    // produces a full-scale +-1.0 waveform (0dBFS peak; -3dBFS RMS for a
    // sine specifically, since a sine's RMS is always peak/sqrt(2)),
    // which reads as dramatically louder than most synth oscillators are
    // actually calibrated to by default. -13dB, chosen to match a single
    // held sine against a widely-used reference synth's own measured
    // output level for the same (a held sine there reads ~-16dBFS RMS;
    // this node's unscaled sine reads -3dBFS RMS, so -13dB closes exactly
    // that gap). Deliberately one linear multiplier shared by every
    // waveform rather than a separate, per-shape scalar chosen to match
    // *each* shape's own RMS to the same target -- a square wave, say,
    // has no crest factor at all (its RMS already equals its peak) and
    // is expected to still read louder than a sine at the same peak
    // amplitude, the same way it would out of any other oscillator; this
    // corrects the overall level this node starts from, not the
    // relationship between waveforms.
    static constexpr float outputGain = 0.223872f; // -13dB

    // A plain multiplicative offset on top of whatever Frequency already
    // resolves to -- in cents (100 cents = 1 semitone), applied
    // unconditionally whenever FrequencyMode is hz (constant, connection,
    // midi, or macro -- doesn't matter which), never in bpm mode, since
    // cents is a pitch concept a tempo-synced rate doesn't have one of.
    // A plain value or a macro is turned into a ratio once per call; a
    // cable (a vibrato LFO, say) is followed sample by sample, at the cost
    // of a std::pow() per sample, so the pitch moves smoothly and the same
    // way whatever block size the host uses.
    //
    // The whole note moves by it. For copies of a note that are out of tune
    // with each other, see Unison below.
    //
    // Wide range (+-2 octaves) rather than a narrow "unison" span
    // specifically, so the same mechanism also covers deliberate
    // intervallic layering (e.g. +1200 cents for an octave-up doubler),
    // not just subtle detuning -- clamped defensively regardless, same
    // as every other modulatable range in this codebase.
    static constexpr float minDetuneCents = -2400.0f;
    static constexpr float maxDetuneCents = 2400.0f;

    // Plays the notes of whatever MIDI In it's wired to: the frequency
    // follows the note (with pitch bend), it mutes when nothing is held,
    // and Poly plays chords. Unwired, it ignores MIDI. (A patch saved
    // before MIDI sockets, with Frequency set to follow MIDI, keeps
    // working: it reads the whole MIDI stream, as it always did, until
    // it's loaded again and wired up -- see MidiMigration.)
    InputPort& midiInput;
    InputPort& frequencyInput;
    InputPort& detuneInput;

    // A sound that pushes the wave's phase while it plays: FM as the DX7 and
    // everything after it does it (strictly, phase modulation). The louder
    // the sound, the further it pushes and the harsher the result: with fmDepth
    // an Oscillator at Volume 1 pushes a whole cycle each way. The pitch stays
    // put however deep it goes, which FM through Frequency can't do: the pitch
    // stops at 0 Hz on the way down, and any offset in the cable detunes it.
    //
    // One signal for the whole node: Poly voices all share it, so for chords
    // both Oscillators belong in a voice box, like anything else per note.
    // Unwired, none of this runs and the wave is exactly what it always was.
    //
    // While something is wired here the wave runs at twice the sample rate, to
    // keep the new harmonics clean (see HalfBand.h). Except in BPM mode, where
    // it's an LFO or a clock and its edges must stay exact (see
    // BandLimitedWaves.h).
    InputPort& phaseInput;
    static constexpr float fmDepth = 1.0f / outputGain;

    // The output level, 1 by default. Wired
    // straight from an Envelope while this plays MIDI notes, every note
    // runs its own copy of that Envelope's shape instead -- its own attack
    // when it starts, and it keeps sounding through its own release after
    // the key is let go. Anything else wired here just scales the output.
    InputPort& volumeInput;

    // **Start Phase** (called Phase before 0.1.4, see useNewSocketNames() in
    // Graph/GraphText.h). Last in the list, so the editor can leave its socket
    // out while there's no use for it: it's drawn above Volume when there is.
    //
    // A starting-phase override for Poly voices ONLY -- 0..1, wrapped
    // defensively into that range before use regardless of what's
    // actually connected (see process.cpp's own comment on why: a
    // waveform's own renderSample() assumes phase01 is already in
    // [0, 1), and saw/triangle specifically produce genuinely
    // out-of-range output otherwise, not just a harmlessly-wrapped one).
    // Resolved once per call, and consulted at exactly
    // one moment: when updatePolyVoices() freshly assigns a voice to a
    // newly-held note, this input's current resolved value becomes that
    // voice's starting phase instead of the fixed 0 it would otherwise
    // get -- the voice then runs on from there exactly as it always did,
    // via ordinary frequency-driven accumulation. It has no effect
    // anywhere else: not on an already-running voice, and not at all
    // outside Poly mode, since the plain mono path has no equivalent
    // "a voice just started" moment to hook into in the first place (it
    // never has -- see the "Chords / polyphony" section of
    // docs/dev/NOTES_BY_CLAUDE.md).
    //
    // Left as an ordinary, unopinionated InputPort rather than baking
    // any particular behavior into this node directly -- deliberately
    // reversed from an earlier version of this feature that instead
    // seeded a private juce::Random per node and randomized every voice
    // unconditionally. That worked, but it made a call this node has no
    // business making unilaterally: whether phase should be random at
    // all is a decision for whoever's patching the graph, not something
    // this node should decide FOR them. Left unpatched (the default),
    // this resolves to InputPort's own base constant of 0.0 -- identical
    // to the original, fixed-phase-0 behavior this whole feature started
    // from. To reproduce what the earlier built-in version did --
    // decorrelating several detuned unison layers' starting phase so
    // they don't all begin each note perfectly aligned (see detuneInput's
    // own comment on why that alignment is audible as a comb/phasing
    // sweep) -- patch a RandomNode's own raw output through a Range node
    // (to rescale RandomNode's -1..1 into this input's expected 0..1)
    // and into this input, once per unison layer, each with its own
    // RandomNode instance.
    InputPort& startPhaseInput;

    // **WT Position**: how far through its wavetable it is, from 0 (the first
    // wave) to 1 (the last). Followed sample by sample from a cable, so it can
    // be moved as fast as sound. One for the whole node: Poly voices share it,
    // and one per note takes a voice box.
    //
    // **WT Blend**: how it goes from one wave to the next (see WavetableScan).
    // 1 plays everything in between, 0 steps from wave to wave. The editor has a
    // slider for it but shows its socket only while something's wired to it.
    //
    // Only a wavetable uses either.
    InputPort& tablePositionInput;
    InputPort& tableBlendInput;

    // **Unison**: every note as several copies of itself, a little apart in
    // pitch and spread across the stereo cable it then puts out (see Unison.h
    // for how, and why it sounds as it does). 1 is none, and none of it runs.
    // Not an LFO's: it does nothing in BPM mode.
    //
    // All of these are for that, and the editor shows them only with it.
    // Spread: how far the outermost copies are from the note, in cents.
    // Width: how far apart they are from left to right, 0 to 1.
    // Blend: how loud the copies are next to the middle one, 0 to 1.
    // WT Spread: how far apart they are in the wavetable, 0 to 1.
    // Phase Spread: how far apart they start in their cycles, 0 to 1: read as a
    // note starts, like Start Phase, which they're all pushed on by.
    InputPort& spreadInput;
    InputPort& widthInput;
    InputPort& blendInput;
    InputPort& tableSpreadInput;
    InputPort& phaseSpreadInput;
    static constexpr float defaultSpread = 18.0f, defaultWidth = 1.0f, defaultBlend = 0.8f, defaultPhaseSpread = 1.0f;

    // **Warps**: up to four ways of bending the wave out of shape while it plays, one
    // after another (see Warps.h for what each does, and how it stays clean). Any
    // waveform can be warped. Without any, none of this runs.
    //
    // Each has a socket, for how much of it there is, from 0 to 1. They're followed
    // sample by sample, and shared by all the notes, like WT Position. The editor shows
    // those that are in use.
    std::array<InputPort*, (size_t) Warps::most> warpInputs;

    /** What they are, first to last, up to the first none. Any thread. */
    using WarpModes = std::array<Warps::Mode, (size_t) Warps::most>;
    void setWarps (const WarpModes& modes) noexcept;
    WarpModes getWarps() const noexcept { return unpackWarps (warpModes.load (std::memory_order_relaxed)); }
    int getNumWarps() const noexcept;

    /** Them as they are just now, for the editor to draw: how many, and what each comes to. */
    int getShownWarps (Warps::Chain& chain) const noexcept;

    // Unison's knobs only show a socket once something's plugged into it. One can be asked for
    // first: a bit for each of spreadInput, widthInput, blendInput, tableSpreadInput and
    // phaseSpreadInput. Saved with the patch.
    std::atomic<juce::uint32> shownSockets { 0 };

    /** Message thread, since the first time there's more than one it makes room for them. */
    void setUnison (int copies);
    int getUnison() const noexcept { return unisonCopies.load (std::memory_order_relaxed); }

    void setSpacing (Unison::Spacing s) noexcept { spacing.store ((int) s, std::memory_order_relaxed); }
    Unison::Spacing getSpacing() const noexcept { return (Unison::Spacing) spacing.load (std::memory_order_relaxed); }
    void setStack (Unison::Stack s) noexcept { stack.store ((int) s, std::memory_order_relaxed); }
    Unison::Stack getStack() const noexcept { return (Unison::Stack) stack.load (std::memory_order_relaxed); }

    /** For a voice's copy of this: Unison starts its notes in other places than the next voice's. */
    void varyFrom (const OscillatorNode& master) noexcept { variation = ++master.variationsMade; }

    /** Its own copy of a Volume envelope is still releasing. */
    bool isStillSounding() const noexcept override { return monoEnv.stage != EnvelopeNode::Stage::idle; }

    /** The rate and tempo a voice's copy of it is running at (its BPM slider shows these). */
    void copyDisplayStateFrom (const Node& voice) noexcept override
    {
        if (auto* other = dynamic_cast<const OscillatorNode*> (&voice))
        {
            lastEffectiveFrequencyHz.store (other->getLastEffectiveFrequencyHz(), std::memory_order_relaxed);
            lastKnownBpm.store (other->getLastKnownBpm(), std::memory_order_relaxed);
            hasRun.store (other->hasRunOnce(), std::memory_order_relaxed);
            shownPosition.store (other->shownPosition.load (std::memory_order_relaxed), std::memory_order_relaxed);
        }
    }

    OutputPort& audioOutput;

private:
    /** `amount`: how much band-limiting it gets (see bandlimited::amountFor()). */
    static float renderSample (Waveform w, double phase01, double increment, float amount) noexcept;

    // cents -> a plain multiplicative frequency ratio (2^(cents/1200)) --
    // the same equal-tempered-cents math noteNumberToSpeedRatio() uses
    // in Sampler.h for its own note-to-speed conversion, just expressed
    // directly in cents here rather than starting from a note number.
    static float centsToRatio (float cents) noexcept;

    // The actual Poly-mode rendering path -- a completely separate loop
    // from process()'s own default one below, rather than threading extra
    // branches through it, since the two have almost nothing in common:
    // Poly never touches frequencyInput.resolve() (which only ever has
    // one value to give, not a chord's worth) or the single, shared
    // `phase` member below, only its own per-voice state. Detune is
    // resolved by process() itself (see detuneInput's own comment) and
    // passed through: detuneRatio for a plain value, or detunePerSample
    // (cents per sample) when a cable drives it.
    struct Playing;
    struct Crowd;
    void processPoly (const BlockContext& ctx, const Playing& playing, float detuneRatio, const float* detunePerSample,
                      const EnvelopeNode* volumeEnvelope, const EnvelopeNode::Shape* voiceEnvelope, const float* volume, const float* fm, Crowd* crowd) noexcept;

    /** process(), with ctx.midi being the wired MIDI In's notes when notesFromSocket. */
    void render (const BlockContext& ctx, bool notesFromSocket);
    juce::AudioBuffer<float> midiFrequency; // the note's frequency, for render() when notesFromSocket

    // Reconciles `voices` against `heldNotes` for the current block:
    // marks each already-assigned voice's own `held` flag (true iff its
    // note is still in heldNotes -- see the Voice struct's own comment
    // for why this doesn't immediately free a voice on release), then
    // assigns a voice to any held note that doesn't already have one,
    // stealing whichever voice was assigned longest ago (lowest
    // assignedAtCounter) if none is genuinely free. Voice assignment is
    // otherwise "sticky" -- see this class's own header comment -- so a
    // note that already has a voice is never reassigned just because
    // some *other* note was released or newly pressed.
    //
    // initialPhase: startPhaseInput's own resolved value for this block,
    // already wrapped into [0, 1) -- see startPhaseInput's own comment.
    // Resolved once by processPoly() itself (the same block-rate
    // resolution point detuneRatio already uses) and passed in rather
    // than resolved again in here, since it only actually needs
    // resolving once per block regardless of how many voices this call
    // happens to freshly assign.
    //
    // Notes get one of the first `limit` voices (getPolyVoices()). The first
    // `inUse` are the ones to look at, which can be more: notes that were
    // playing when that was turned down play to their ends.
    void updatePolyVoices (const MidiState& midi, float initialPhase, int limit, int inUse) noexcept;

    std::atomic<int> waveform { (int) Waveform::sine };

    // The custom shape (message thread) and its tables (published to the
    // audio thread without a lock -- see Graph/RealtimeShared.h).
    CustomWave::Shape customShape = CustomWave::basicShape (0);
    bool customSet = false;
    int customVersion = 0;
    RealtimeShared<CustomWave::Tables> customTables;

    // The wavetable, by name (message thread) and as it's played.
    juce::String tableName;
    bool tableInPack = false;
    juce::var tableWaves;
    std::shared_ptr<const void> tableFile; // held on to, also when there's no table in it (Graph/Sounds.h)
    RealtimeShared<Wavetable> table;
    WavetableScan scan; // audio thread's own
    std::atomic<float> shownPosition { -1.0f }; // -1: it hasn't played one yet

    /** What this block plays: the shape, and for one that's played from tables, those. */
    struct Playing
    {
        Waveform w = Waveform::sine;
        const CustomWave::Tables* custom = nullptr;
        const Wavetable* table = nullptr;
        const WavetableScan* scan = nullptr;
        float further = 0.0f; // along the table than WT Position says: one of Unison's copies
        bool warped = false;  // through `warping`, at twice the sample rate, if it's a sound
        bool pushed = false;  // there's something in FM
        bool uneven = false;  // warped or pushed so that its speed changes all the way through its cycle
    };

    /** Sample i of the block, at phase01, `increment` cycles per sample -- every shape but sine needs it to stay band-limited. */
    static float sampleWave (const Playing& p, int i, double phase01, double increment, double sampleRate) noexcept
    {
        if (p.w == Waveform::custom)
            return p.custom != nullptr ? p.custom->sample (phase01, increment) * outputGain : 0.0f;
        if (p.w == Waveform::wavetable && ! juce::exactlyEqual (p.further, 0.0f))
            return p.table != nullptr ? p.scan->playFurther (*p.table, i, phase01, Wavetable::harmonicsFor (increment, sampleRate), p.further) * outputGain : 0.0f;
        if (p.w == Waveform::wavetable)
            return p.table != nullptr ? p.scan->play (*p.table, i, phase01, Wavetable::harmonicsFor (increment, sampleRate)) * outputGain : 0.0f;
        return renderSample (p.w, phase01, increment, p.w == Waveform::sine ? 0.0f : bandlimited::amountFor (increment * sampleRate));
    }

    /** What's wired into FM, going into the wave one sample at a time. */
    struct Push
    {
        HalfBand halfBand;
        double last = 0.0; // cycles

        /** How far to push the wave (`by`), and how far that is from the sample before (`moved`). */
        struct Step { double by = 0.0, moved = 0.0; };
        Step step (double by) noexcept { return { by, by - std::exchange (last, by) }; }

        /** The two half-samples of FM's next value. */
        void next (float fm, Step (&halves)[2]) noexcept
        {
            double x[2];
            halfBand.up (cycles (fm), x);
            for (int k = 0; k < 2; ++k)
                halves[k] = step (x[k]);
        }

        static double cycles (float fm) noexcept
        {
            return std::isfinite (fm) ? (double) (juce::jlimit (-100.0f, 100.0f, fm) * fmDepth) : 0.0;
        }
    };
    Push push; // audio thread's own

    /** sampleWave(), pushed. `increment` is what the phase moves per sample on its own. */
    static float pushedWave (const Playing& p, int i, double phase01, double increment, Push::Step step, double sampleRate) noexcept;

    /** The same at twice the sample rate: the first (0) or second (1) half of
        a sample, as late as the push it gets, so the two stay lined up and a
        patch has the same tone all along the keyboard. */
    static float pushedHalf (const Playing& p, int i, double phase01, double increment, int half, Push::Step step, double sampleRate) noexcept
    {
        return pushedWave (p, i, phase01 + (0.5 * half - HalfBand::upDelay) * increment, 0.5 * increment, step, 2.0 * sampleRate);
    }

    std::atomic<juce::uint32> warpModes { 0 }; // four bits each, the first lowest
    static WarpModes unpackWarps (juce::uint32 packed) noexcept;

    /** Its warps in this piece, and what's been played through them. Audio thread. */
    struct Warping
    {
        static constexpr int longest = BlockContext::longestPiece;
        std::array<Warps::Chain, (size_t) longest> chains; // one for each sample, or if they're still, only the first
        int count = 0;
        bool still = true;

        // How far off centre they leave the wave as the piece starts and ends, which is taken out again,
        // and what that was worked out from.
        float dcBefore = 0.0f, dcAfter = 0.0f, perSample = 0.0f;
        bool wasStill = false;
        Waveform centred = Waveform::sine;
        const void* centredOn = nullptr;
        float centredAt = 0.0f;

        Warps::Line left, right;

        /** An amount on its way to where it's been put. */
        struct Amount { float now = 0.0f, target = 0.0f, step = 0.0f; int left = 0; };
        std::array<Amount, (size_t) Warps::most> amounts;
        juce::uint32 modes = 0; // as of the last piece
        bool fresh = true;      // it hasn't played anything yet

        // When they change, the wave does, all at once. What that makes the output jump by is faded out.
        bool restarts = false;
        std::array<float, 2> last {}, seam {};
        int seamLeft = 0;

        const Warps::Chain& at (int i) const noexcept { return chains[still ? 0 : (size_t) i]; }
    };
    Warping warping;

    /** Sets `warping` up for this piece. False if there are no warps. */
    bool startWarping (const BlockContext& ctx, const Playing& playing) noexcept;
    void finishWarped (float* out, int numSamples) noexcept; // without Unison: see finishCrowd()
    void mendSeam (int numSamples, double sampleRate) noexcept;

    /** The middle of a whole cycle of it. */
    static double centreOf (const Playing& p, int i, const Warps::Chain& chain, int count, double sampleRate) noexcept;

    /** The wave at a point of its cycle, warped, from -1 to 1. `per`: how many of the steps that `at` takes make a
        sample of the block. */
    static double warpedWave (const Playing& p, int i, const Warps::Chain& chain, int count, Warps::Place at, double per, double sampleRate) noexcept
    {
        return waveAt (p, i, Warps::through (chain, count, at), per, sampleRate);
    }
    static double waveAt (const Playing& p, int i, const Warps::Place& at, double per, double sampleRate) noexcept; // once it is

    /** Half a sample of it (see pushedHalf()), and the corrections to any jump in it, at `left` and `right`. */
    void addWarped (const Playing& p, int i, int half, double phase01, double increment, Push::Step step, double sampleRate,
                    double left, double right, Warping& to) const noexcept;

    std::atomic<int> frequencyMode { (int) FrequencyMode::hz };
    std::atomic<bool> syncStraight { true };
    std::atomic<bool> syncTriplet { false };
    std::atomic<bool> syncDotted { false };

    std::atomic<double> lastKnownBpm { 120.0 };
    std::atomic<float> lastEffectiveFrequencyHz { 440.0f };
    std::atomic<bool> hasRun { false };

    std::atomic<bool> followLiveTempo { false };
    std::atomic<double> anchoredLengthInQuarterNotes { 1.0 };
    std::atomic<bool> hasAnchoredLength { false };
    std::atomic<bool> noteLengthChosen { false }; // see chooseNoteLength()
    std::atomic<bool> fullRange { false };

    std::atomic<bool> polyMode { false };
    std::atomic<int> polyVoices { defaultPolyVoices };

    std::atomic<int> unisonCopies { 1 }, spacing { 0 }, stack { 0 };

    /** Everything Unison needs, for as many notes as there can be. Made the
        first time it's turned up, and kept: the audio thread may be using it. */
    struct Crowd
    {
        explicit Crowd (juce::int64 seed) : unison (seed) {}
        Unison unison;
        Unison::Note mono;
        std::array<Unison::Note, 32> voices, stolen; // one for each of `voices` and `stolen` below
        bool playing = false;                         // in the last piece as well
        bool startsAfresh = true, wasWide = false;
        float phaseSpread = 1.0f;

        // One piece, being added up: each side, or at twice the sample rate with something in FM.
        static constexpr int longest = BlockContext::longestPiece;
        std::array<float, (size_t) longest> left, right, hz, level;
        std::array<double[2], (size_t) longest> leftHalves, rightHalves;
        std::array<Push::Step[2], (size_t) longest> steps;
    };
    std::unique_ptr<Crowd> ownedCrowd;     // message thread
    std::atomic<Crowd*> crowdMade { nullptr };
    int variation = 0;                      // see varyFrom()
    mutable int variationsMade = 0;

    /** What plays this piece's copies, set up for it, or nullptr when there's only one of everything. */
    Crowd* crowdFor (const BlockContext& ctx, bool sounding) noexcept;
    void leave (const Crowd& crowd) noexcept; // back to one of each note, from where the copies were

    /** One note, added up: `hz` and `level` in the crowd are its own, sample by sample. */
    void addNote (Crowd& crowd, Unison::Note& note, const Playing& playing, double sampleRate, bool silent) noexcept;

    /** All of them, onto the cable. */
    void finishCrowd (Crowd& crowd, int numSamples, const float* volume, const Playing& playing) noexcept;

    double phase = 0.0; // 0..1, audio-thread-only state -- the single, non-Poly voice only

    // 0..1, ramps toward 1 while this (non-Poly) voice should be sounding
    // and toward 0 while it shouldn't -- see this class's own header
    // comment on the click-guard ramp. Stays pinned at 1 the entire time
    // for anything that was never muted to begin with (not tracking MIDI
    // at all): the only transition it ever makes there is the one, brief
    // ramp up from its own initial 0 the first time this node ever
    // processes a block, which is a harmless, arguably desirable safety
    // margin against whatever this node's very first sample happens to be.
    double gateEnvelope = 0.0;

    // The single (non-Poly) voice's copy of the Volume envelope.
    EnvelopeNode::State monoEnv;
    float monoEnvFrequency = 440.0f; // the note's, kept through its release
    bool monoWasHeld = false;
    int monoLastNote = -1;

    // Poly-mode voice pool -- audio-thread-only, like `phase` above.
    // noteNumber < 0 means genuinely free (available for a new
    // assignment, including via stealing); a voice whose own note has
    // just been released is NOT immediately freed -- `held` goes false,
    // but noteNumber stays as it was and gateEnvelope keeps being
    // advanced (now toward 0) until it actually reaches silence, at
    // which point process() itself sets noteNumber back to -1. This is
    // what lets a release fade all the way out instead of being cut off
    // wherever the ramp happened to be the instant the note let go.
    struct Voice
    {
        int noteNumber = -1;
        bool held = false;
        bool wasHeld = false; // held as of the last block -- see updatePolyVoices()
        double phase = 0.0;
        uint64_t assignedAtCounter = 0;
        double gateEnvelope = 0.0;
        EnvelopeNode::State env; // its copy of the Volume envelope
        float level = 1.0f;      // what that came to last
        bool envRetrigger = false;
    };
    std::array<Voice, (size_t) maxPolyVoices> voices;
    uint64_t voiceAssignCounter = 0; // monotonically increasing; see updatePolyVoices()

    // Notes whose voice went to a newer one: copies that play on while
    // they fade out (stolenFadeSeconds), so losing a voice doesn't click.
    struct StolenVoice
    {
        Voice voice;
        float fade = 0.0f; // 1 as it's taken, 0 when it's done
    };
    std::array<StolenVoice, (size_t) maxPolyVoices> stolen;
    void fadeOutStolen (const Voice& voice, int limit) noexcept;
};

} // namespace gallium
