#pragma once

#include "../Graph/Node.h"

namespace gallium
{

/**
    Captures its stereo input into a ring buffer so its editor component can
    draw it -- one of three ways, chosen via tabs on the node itself (see
    Editor/VisualizerNodeComponent): an oscilloscope (amplitude over time),
    a live spectrum analyzer (magnitude over frequency, right now -- not a
    scrolling time/frequency waterfall), or a vectorscope (a Left/Right
    Lissajous plot, rotated into the conventional mid/side orientation so
    mono content reads as a vertical line). Only one is shown at a time --
    displayMode selects which.

    Each mode has its own three user-facing parameters, all persisted here
    (not just in the editor) so they round-trip through the text format the
    same as any other node property:
      - Oscilloscope: update rate, time window shown, and a visual gain
        (in dB) applied before drawing -- see oscDbRangeGain's own comment
        for the exact convention.
      - Spectrum: resolution (the DFT window size), update rate, and the
        dB span of the vertical axis.
      - Vectorscope: update rate, a linear scale factor for the plotted
        points, and how many of the latest samples to plot.

    No output port: per the spec, a visualizer only displays its input.

    Two inputs (Left/Right, not a single mono "In") specifically because the
    vectorscope needs both channels to mean anything at all; the other two
    modes just use whichever channel(s) are relevant to them, so a mono
    signal fed into only Left works fine for those.

    All the actual analysis/rendering work happens in the editor component,
    on the message thread, on a Timer -- process() below never does more
    than write two channels of samples into a ring buffer. That split is
    deliberate: none of that work belongs in a real-time audio callback,
    and there is no need for it to, since this is a display, not something
    anything downstream depends on.

    readLatest() is called from the message/UI thread while process() runs
    on the audio thread, with no locking between them. That's a deliberate,
    contained exception to the "atomics for cross-thread state" rule used
    elsewhere: this is display data, so an occasional torn read producing one
    glitched frame of a waveform is harmless and not worth a lock on the
    audio thread for.
*/
class VisualizerNode : public Node
{
public:
    enum class DisplayMode : int
    {
        oscilloscope = 0,
        spectrum = 1,
        vectorscope = 2
    };

    explicit VisualizerNode (juce::String nodeId);

    void prepare (double newSampleRate, int newMaxBlockSize) override;
    void process (const BlockContext& ctx) override;
    bool canBeOff() const noexcept override { return false; }

    void setDisplayMode (DisplayMode m) noexcept { displayMode.store ((int) m, std::memory_order_relaxed); }
    DisplayMode getDisplayMode() const noexcept { return (DisplayMode) displayMode.load (std::memory_order_relaxed); }

    /** The sample rate this node was last prepared with -- read by the editor to convert its ms/Hz-based knobs into sample counts and to label/scale the spectrum's frequency axis. Not atomic: both the write (prepare()) and every read happen on the message thread, same as Node::sampleRate itself. */
    double getSampleRate() const noexcept { return sampleRate; }

    /**
        Copies up to numSamplesRequested of the most recent audio into
        destinationLeft/destinationRight (each must have room for that
        many samples). Returns how many were actually written -- always
        min(numSamplesRequested, ringSize).
    */
    int readLatest (float* destinationLeft, float* destinationRight, int numSamplesRequested) const;

    // -- Oscilloscope --
    void setOscUpdateHz (float hz) noexcept { oscUpdateHz.store (hz, std::memory_order_relaxed); }
    float getOscUpdateHz() const noexcept { return oscUpdateHz.load (std::memory_order_relaxed); }
    void setOscWindowMs (float ms) noexcept { oscWindowMs.store (ms, std::memory_order_relaxed); }
    float getOscWindowMs() const noexcept { return oscWindowMs.load (std::memory_order_relaxed); }
    /** A visual gain in dB applied to the waveform before it's drawn -- 0dB is unity (a full-scale +/-1.0 signal fills the usual ~45% of the panel height); positive values zoom in on quiet signals, negative values show more headroom before a loud signal reaches the edges. Not a measurement -- purely a "make this easier to see" control. */
    void setOscDbRangeGain (float db) noexcept { oscDbRangeGain.store (db, std::memory_order_relaxed); }
    float getOscDbRangeGain() const noexcept { return oscDbRangeGain.load (std::memory_order_relaxed); }

    // -- Spectrum --
    /** The DFT window size in samples -- one of 512/1024/2048/4096. Larger gives finer frequency resolution at the cost of time resolution/smoothing. */
    void setSpecResolution (int windowSize) noexcept { specResolution.store (windowSize, std::memory_order_relaxed); }
    int getSpecResolution() const noexcept { return specResolution.load (std::memory_order_relaxed); }
    void setSpecUpdateHz (float hz) noexcept { specUpdateHz.store (hz, std::memory_order_relaxed); }
    float getSpecUpdateHz() const noexcept { return specUpdateHz.load (std::memory_order_relaxed); }
    /** The vertical axis span in dB -- 0dB always at the top, this many dB below that at the bottom. */
    void setSpecDbRange (float db) noexcept { specDbRange.store (db, std::memory_order_relaxed); }
    float getSpecDbRange() const noexcept { return specDbRange.load (std::memory_order_relaxed); }

    // -- Vectorscope --
    void setVecUpdateHz (float hz) noexcept { vecUpdateHz.store (hz, std::memory_order_relaxed); }
    float getVecUpdateHz() const noexcept { return vecUpdateHz.load (std::memory_order_relaxed); }
    /** A plain linear scale factor (not dB) applied to both channels before plotting -- 1.0 is the original default spread, larger zooms in. */
    void setVecRange (float scale) noexcept { vecRange.store (scale, std::memory_order_relaxed); }
    float getVecRange() const noexcept { return vecRange.load (std::memory_order_relaxed); }
    void setVecSampleCount (int count) noexcept { vecSampleCount.store (count, std::memory_order_relaxed); }
    int getVecSampleCount() const noexcept { return vecSampleCount.load (std::memory_order_relaxed); }

    InputPort& leftInput;
    InputPort& rightInput;

private:
    // Comfortably covers the largest oscilloscope window (100ms, even at a
    // high 192kHz sample rate) and the largest spectrum resolution (4096)
    // with margin, while still being a trivial amount of memory.
    static constexpr int ringSize = 1 << 15;

    juce::AudioBuffer<float> ring { 2, ringSize }; // channel 0 = Left, channel 1 = Right
    std::atomic<int> writePos { 0 };

    std::atomic<int> displayMode { (int) DisplayMode::oscilloscope };

    std::atomic<float> oscUpdateHz { 60.0f };
    std::atomic<float> oscWindowMs { 40.0f };
    std::atomic<float> oscDbRangeGain { 0.0f };

    std::atomic<int> specResolution { 2048 };
    std::atomic<float> specUpdateHz { 60.0f };
    std::atomic<float> specDbRange { 60.0f };

    std::atomic<float> vecUpdateHz { 60.0f };
    std::atomic<float> vecRange { 1.0f };
    std::atomic<int> vecSampleCount { 2048 };
};

} // namespace gallium
