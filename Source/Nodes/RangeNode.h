#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    Remaps a bipolar (-1 to +1) Input signal into an arbitrary [Min, Max]
    output range -- the audio-rate equivalent of a UI slider's own "skew
    from midpoint" feel (see juce::Slider::setSkewFactorFromMidPoint,
    used throughout Gallium's own node components for exactly this
    "log-feeling" curve), exposed as a processable node so any modulation
    source, not just a human dragging a slider, can drive where a value
    sits within a chosen range.

    Min and Max are ordinary InputPorts, same as Filter's Cutoff/
    Resonance -- a constant set via the editor's own sliders, or a
    connection/MIDI source, with the connection always taking precedence
    (see InputPort::resolve() and NodeGraph::connect()). With Log
    enabled, a third input, Mid, becomes relevant -- the value Input == 0
    (the input's centre) maps to, with the curve between Min/Mid/Max
    shaped logarithmically rather than linearly, exactly like a frequency
    knob's own feel.

    Mid is always present as a real InputPort on this node -- never added
    or removed at runtime, which would risk a stored InputPort& reference
    outliving the object it points to (see Node.h's own comment on why
    ports live in vector<unique_ptr<Port>> in the first place). It's
    simply unused by process() while Log is off, and hidden from the
    editor's own layout by RangeNodeComponent::getVisibleInputCount()
    instead -- RangeNodeComponent also force-disconnects it the moment
    Log is turned off, so a stale connection into a now-hidden port never
    leaves a cable dangling to a position outside the node's own bounds.

    Handles every edge case a modulated Min/Max/Mid could produce without
    ever producing NaN or Inf: Min == Max (the whole notion of a "range"
    degenerates, so the output is just that single value, regardless of
    Input or Mid), Mid outside [Min, Max] or equal to either endpoint
    (clamped to a safe fraction of the span before computing the log
    curve, rather than taking log(0) or log(a negative number)), an
    inverted range (Min > Max, which still produces a sensibly-reversed
    mapping in both modes), and Input itself exceeding +/-1 (clamped
    before use) -- verified numerically against all of these before being
    ported to C++.

    What's coming in can go from 0 to 1 instead, as an Envelope, a velocity or
    a mod wheel does (setFromZero()): then 0 gives Min, 1 gives Max, and Mid is
    what 0.5 gives.

    Fully implemented.
*/
class RangeNode : public Node
{
public:
    explicit RangeNode (juce::String nodeId);

    void process (const BlockContext& ctx) override;
    void copyDisplayStateFrom (const Node& voice) noexcept override;

    /** Where `input` (-1..+1) lands: the whole mapping process() does, per
        sample, so the editor's graph draws exactly what the node outputs. */
    static float map (float input, float lo, float hi, float mid, bool useLog, bool fromZero = false) noexcept;

    // The values process() last used (its block's last sample), for the
    // editor's graph: the live dot, and handles whose input is wired.
    float getLastInput() const noexcept { return lastInput.load (std::memory_order_relaxed); }
    float getLastMin() const noexcept   { return lastMin.load (std::memory_order_relaxed); }
    float getLastMax() const noexcept   { return lastMax.load (std::memory_order_relaxed); }
    float getLastMid() const noexcept   { return lastMid.load (std::memory_order_relaxed); }
    bool hasRunOnce() const noexcept    { return hasRun.load (std::memory_order_relaxed); }

    void setLogMode (bool shouldUseLog) noexcept { logMode.store (shouldUseLog, std::memory_order_relaxed); }
    bool getLogMode() const noexcept { return logMode.load (std::memory_order_relaxed); }

    void setFromZero (bool shouldGoFromZero) noexcept { fromZero.store (shouldGoFromZero, std::memory_order_relaxed); }
    bool isFromZero() const noexcept { return fromZero.load (std::memory_order_relaxed); }

    InputPort& valueInput;
    InputPort& minInput;
    InputPort& maxInput;
    InputPort& midInput;
    OutputPort& output;

protected:
    InputPort* inputWhenOff() noexcept override { return &valueInput; }

private:
    std::atomic<bool> logMode { false }, fromZero { false };
    std::atomic<float> lastInput { 0.0f }, lastMin { 0.0f }, lastMax { 1.0f }, lastMid { 0.5f };
    std::atomic<bool> hasRun { false };
};

} // namespace gallium
