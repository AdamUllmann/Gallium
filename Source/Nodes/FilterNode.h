#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    A resonant lowpass/highpass/bandpass filter, selectable via Type, with
    an adjustable slope (6/12/18/24 dB/octave, selectable via Slope).

    Cutoff and Resonance are ordinary InputPorts -- a constant set via the
    editor's own sliders/text entry, or a connection/MIDI source, exactly
    like every other modulatable input in Gallium. That's what makes "the
    signal input takes precedence" true without this node doing anything
    special for it: InputPort::resolve() always reads from whichever
    source `mode` currently points at, and connecting a wire on the canvas
    is what flips `mode` away from `constant` in the first place (see
    NodeGraph::connect()) -- the constant/slider only ever supplies a
    value when nothing else is wired in. FilterNodeComponent additionally
    disables each slider while its input is connected, purely so the UI
    doesn't show a control that would otherwise look live but silently do
    nothing.

    Slope is deliberately *not* an InputPort, unlike Cutoff/Resonance --
    it's a plain on-node setting (a knob in the editor, `std::atomic<int>`
    here), the same kind of thing Type already is. It only ever takes one
    of four fixed values, the same reasoning `OscillatorNode`'s waveform
    or `VisualizerNode`'s per-mode discrete settings already follow in
    this codebase: audio-rate modulation only makes sense for a
    continuously-variable quantity, and "how many poles" isn't one --
    there's no meaningful value *between* 12dB and 18dB/octave the way
    there's a meaningful value between 500Hz and 1000Hz Cutoff.

    Implemented as a state-variable ("TPT" / zero-delay-feedback) filter
    -- Vadim Zavalishin's topology-preserving transform structure, chosen
    specifically because it stays clean and stable under continuous,
    audio-rate coefficient changes, which matters here since Cutoff and
    Resonance can genuinely be modulated every sample, not just set once.
    Coefficients are recomputed every sample for exactly that reason
    (both inputs are resolved as full per-sample arrays, the same as any
    other node's audio-rate InputPort) -- verified numerically (frequency
    response at each of the three modes, stability across the full
    Resonance range and under audio-rate cutoff sweeps) before being
    ported to C++.

    **Slope is built by cascading more of the same building blocks, not a
    from-scratch redesign per setting.** A single two-pole TPT stage
    (processTwoPoleStage()) is exactly the pre-existing 12dB/octave
    filter, completely unchanged -- the default Slope (db12) reproduces
    the old behaviour bit for bit, since it *is* the old behaviour: one
    stage, the user's own Resonance. 18dB and 24dB add one or two further
    stages *in series* after that first one: any additional two-pole
    stage runs at a fixed Q of 0.7071 (Butterworth -- maximally flat, no
    resonant peak of its own), and 6dB/18dB (odd pole counts) add a single
    one-pole stage (processOnePoleStage(), which has no Resonance concept
    at all -- a one-pole filter has no peak to speak of, the same as a
    real analog RC filter doesn't). The result -- verified numerically,
    not assumed, see FilterNode.cpp's own comments -- is exactly one
    resonant peak, at Cutoff, however Slope is set, with the extra stages
    only ever contributing additional clean rolloff on top rather than a
    second peak of their own; measured rolloff slope (well away from
    Nyquist, where TPT's frequency warping is negligible) matches
    6/12/18/24 dB/octave to within a few hundredths of a dB.

    The bandpass output uses the *normalised* SVF bandpass tap (an extra
    factor of 1/Q), not the raw one, specifically so its peak gain at the
    cutoff/centre frequency is always unity (0dB) regardless of Resonance
    -- the raw tap's peak gain is Q itself, which would make a low-Q
    bandpass surprisingly quiet even right at its own centre frequency.
    Bandpass has no one-pole equivalent (a single pole can't produce a
    band shape at all -- there's nothing for it to be a "band" between),
    so Slope's odd settings (6dB, 18dB) round up to the next even one
    (12dB, 24dB) specifically in Bandpass mode -- see getEffectivePoles().

    Fully implemented.
*/
class FilterNode : public Node
{
public:
    enum class Type : int
    {
        lowPass = 0,
        highPass,
        bandPass
    };

    enum class Slope : int
    {
        db6 = 0,
        db12 = 1,
        db18 = 2,
        db24 = 3
    };

    explicit FilterNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;
    void reset() override;

    void setType (Type t) noexcept { type.store ((int) t, std::memory_order_relaxed); }
    Type getType() const noexcept { return (Type) type.load (std::memory_order_relaxed); }

    // Resets every stage's own state whenever Slope actually changes --
    // see FilterNode.cpp for why: some stages only run some of the time
    // (e.g. the second two-pole stage is idle below db24), and starting a
    // just-activated stage from a known, silent state is simpler and more
    // predictable than continuing from however-old, possibly very stale
    // history it happened to be left with the last time it ran.
    void setSlope (Slope s) noexcept;
    Slope getSlope() const noexcept { return (Slope) slope.load (std::memory_order_relaxed); }

    /** How many poles a given Slope actually resolves to for `forType` -- 1/2/3/4 for Lowpass/Highpass, always rounded up to an even number (2 or 4) for Bandpass. See this class's own comment for why Bandpass has no odd-pole equivalent. */
    static int getEffectivePoles (Slope s, Type forType) noexcept;

    /**
        How loud a steady tone at `frequencyHz` comes out, in dB, with these
        settings: exact, worked out from the same stages process() runs (a
        TPT stage's response is the analogue filter's with tan(pi f / fs) in
        place of f, so this bends down towards Nyquist just as the sound
        does). `gallium-render --filter-check` measures the running node
        against it. The settings are limited as process() limits them.
    */
    static float getResponseDb (Type type, Slope slope, float cutoffHz, float resonance,
                                double sampleRate, float frequencyHz) noexcept;

    // Fixed bounds for the editor's own sliders. Comfortably within the
    // *dynamic*, sample-rate-dependent safety clamp process() applies to
    // every sample regardless of source (see its own comment) -- these
    // exist purely to give the sliders a sensible, fixed range to work
    // with, not to be the only thing keeping the filter stable.
    static constexpr float minCutoffHz = 20.0f;
    static constexpr float defaultCutoffHz = 1000.0f;
    static constexpr float maxCutoffHz = 20000.0f;
    static constexpr float minResonance = 0.1f;
    static constexpr float maxResonance = 20.0f;

    // Butterworth Q -- maximally flat, no resonant peak of its own. Used
    // for every stage beyond the first one when Slope calls for more than
    // one two-pole stage (see this class's own comment).
    static constexpr float flatStageQ = 0.7071067811865476f;

    InputPort& audioInput;
    InputPort& cutoffInput;
    InputPort& resonanceInput;
    OutputPort& audioOutput;

protected:
    InputPort* inputWhenOff() noexcept override { return &audioInput; }

private:
    // A single two-pole TPT/ZDF stage's own per-sample update -- exactly
    // Zavalishin's state-variable filter, factored out so it can be
    // called once (Slope::db12, the original design, completely
    // unchanged) or cascaded (db18/db24) without duplicating this math.
    // ic1eq/ic2eq are *this stage's own* state, passed by reference
    // rather than being fixed members, specifically so the second cascaded
    // stage (when active) can own an entirely independent pair rather
    // than the two stages fighting over shared state.
    static double processTwoPoleStage (double x, double g, double q, Type type, double& ic1eq, double& ic2eq) noexcept;

    // A single one-pole TPT stage -- used for the odd-pole Slope settings
    // (db6, db18) on Lowpass/Highpass only; see this class's own comment
    // for why Bandpass never uses this. No Resonance/Q concept at all: a
    // one-pole filter has no peak to control, the same as a real analog
    // RC filter doesn't.
    static double processOnePoleStage (double x, double g, Type type, double& state) noexcept;

    std::atomic<int> type { (int) Type::lowPass };
    std::atomic<int> slope { (int) Slope::db12 };

    /** `sides` 1, or 2 for a stereo cable: the same filter on each. */
    template <int sides>
    void run (const BlockContext& ctx, const float* const (&in)[sides], float* const (&out)[sides]) noexcept;

    // TPT/ZDF integrator state -- audio-thread-only; reset() zeroes all
    // of it. stageA is always the first, user-Resonance stage (the same
    // ic1eq/ic2eq this node has always had); stageB is the second,
    // flat-Q two-pole stage, only ever driven when Slope is db24;
    // onePoleState is the single extra pole for db6/db18, Lowpass/
    // Highpass only.
    struct State
    {
        double stageA_ic1eq = 0.0;
        double stageA_ic2eq = 0.0;
        double stageB_ic1eq = 0.0;
        double stageB_ic2eq = 0.0;
        double onePoleState = 0.0;
    };
    State state[2];          // the second is the right side's, while there is one
    bool wasStereo = false;
};

} // namespace gallium
