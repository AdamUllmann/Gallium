#pragma once

#include "../Nodes/SamplerNode.h"

#include <memory>
#include <vector>

/**
    Sounds kept inside a patch: what Keep that caught, and a resampled sound
    whose source has since been deleted.

    A Sampler refers to one by its id ("recording" in a patch), made from the
    sound itself, so the same sound always has the same id and a patch holds
    it once however many Samplers play it. The audio is written once per file
    (Project), under "recordings":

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

/** The ids a graph's JSON (or text with one in it) refers to. */
juce::StringArray idsIn (const juce::var& graph);
juce::StringArray idsIn (const juce::String& text);

/** Holds on to each of those that's kept. */
std::vector<Kept> holdOn (const juce::StringArray& ids);

/** What a file saves for them, or void if none is kept. */
juce::var toVar (const juce::StringArray& ids);

/** Reads what toVar() made (anything else is ignored). Hold on to the result
    until the Samplers that use them exist. */
std::vector<Kept> fromVar (const juce::var& saved);

/** `file` (an object in the patch format) with what it refers to under
    "recordings", unless there's nothing to add. */
void addTo (juce::var& file, const juce::StringArray& ids);

/** 16 hex digits standing for some data: the same for the same data. */
juce::String idFor (const void* data, size_t size);

/** A new WAV file to write to, or nullptr if there can't be one: 32-bit float for something that goes over full scale, else 24-bit. */
std::unique_ptr<juce::AudioFormatWriter> newWav (const juce::File& file, double sampleRate, int numChannels, bool overFullScale);

/** Part of `sound` in a new WAV file. */
bool writeWav (const Audio& sound, double startFraction, double endFraction, const juce::File& file);

} // namespace gallium::recordings
