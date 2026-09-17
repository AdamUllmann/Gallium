#pragma once

namespace gallium
{

/**
    A plain snapshot of the host's transport for the current block. Filled in
    by GalliumAudioProcessor from juce::AudioPlayHead once per processBlock()
    call, on the audio thread, and handed to nodes read-only via
    BlockContext::transport.

    Nothing here is required by the Oscillator or Audio Out nodes yet, but
    it's threaded through the whole graph now so tempo-synced nodes (LFOs,
    delay times, etc.) are a self-contained addition later rather than a
    plumbing change.
*/
struct TransportState
{
    double bpm = 120.0;
    double ppqPosition = 0.0;
    bool isPlaying = false;
    bool isRecording = false;
    bool isLooping = false;
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
};

} // namespace gallium
