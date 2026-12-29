#pragma once

#include "../Nodes/SamplerNode.h"

#include <memory>
#include <vector>

/**
    Sounds recorded in Gallium: what Keep that caught, and a resampled sound
    whose source has since been deleted.

    A Sampler refers to one by its id ("recording" in a patch), made from the
    sound itself, so the same sound always has the same id. It has no file of
    its own until the patch is saved: then it becomes a WAV file in the Sounds
    folder, "Bass recording.wav", and one of the files patches name (Sounds.h).

    Until then, a host's project holds it (and in 0.1.4, patches did too), once
    however many Samplers play it, under "recordings":

        "recordings": { "1f0c...": { "rate": 48000, "peak": 0.71, "after": 240, "flac": "..." } }

    as FLAC in base64: 24 bits per sample below its own peak, so nothing is
    lost that could be heard. "after" is how many samples at the end come
    after it (SamplerNode::LoadedSample::afterEnd).

    A recording made by Resample isn't here while it's linked: it's made again
    from the patch itself (Graph/LiveRecordings.h).

    One list for the whole process, holding on to nothing: a recording lasts
    as long as something still uses it (a Sampler, a step of undo, a file being
    read). So a Sampler can be copied from one Gallium to another. Any thread
    but the audio thread.
*/
namespace gallium::recordings
{

using Audio = SamplerNode::LoadedSample;

/** Holds on to a recording, saved form and all. */
using Kept = std::shared_ptr<const void>;

/** Makes `sound` (a LoadedSample with recording set) one that can be saved,
    and returns its id. The sound itself is then find()'s, which is exactly
    what it will be when the patch is opened again. Hold on to `kept`, or give
    it to a Sampler, or it's gone. */
juce::String keep (const Audio& sound, Kept& kept);

/** The recording with that id, or nullptr if nothing holds on to it. */
std::shared_ptr<const Audio> find (const juce::String& id);

/** Lets find() give a recording that isn't kept: one a recording being made
    now works from. The caller holds on to it. */
void lend (const juce::String& id, const std::shared_ptr<const Audio>& sound);

/** Whether it's a recording's id, and not the name of its file. */
bool isId (const juce::String& text);

/** The ids a graph's JSON (or text with one in it) refers to. */
juce::StringArray idsIn (const juce::var& graph);
juce::StringArray idsIn (const juce::String& text);

/** Holds on to each of those that's kept. */
std::vector<Kept> holdOn (const juce::StringArray& ids);

/** The text of a file in the patch format (one JSON object), with those of
    them that are kept under "recordings". They go in as text: JUCE's JSON
    takes a while over them, and some hosts save at every step of their undo. */
juce::String addTo (const juce::String& file, const juce::StringArray& ids);

/** The same, from the object itself, with everything it refers to. */
juce::String toText (const juce::var& file, bool onOneLine = false);

/** Reads what addTo() put under "recordings" (anything else is ignored). Hold
    on to the result until the Samplers that use them exist. */
std::vector<Kept> fromVar (const juce::var& saved);

/** 16 hex digits standing for some data: the same for the same data. */
juce::String idFor (const void* data, size_t size);

/** The same for data that comes in pieces. */
class IdMaker
{
public:
    void add (const void* data, size_t size) noexcept;
    juce::String getId() const;

private:
    juce::uint64 hash = 14695981039346656037ull;
};

/** A recording as a WAV file, exactly as it is: 32-bit float, with what comes
    after it past the end of the file's loop, where sounds::recordingOf() looks
    for it. Always the same for the same recording. Empty if it isn't kept. */
juce::MemoryBlock toWav (const juce::String& id);

/** A new WAV file to write to, or nullptr if there can't be one: 32-bit float for something that goes over full scale, else 24-bit. */
std::unique_ptr<juce::AudioFormatWriter> newWav (const juce::File& file, double sampleRate, int numChannels, bool overFullScale);

/** Part of `sound` in a new WAV file. */
bool writeWav (const Audio& sound, double startFraction, double endFraction, const juce::File& file);

} // namespace gallium::recordings
