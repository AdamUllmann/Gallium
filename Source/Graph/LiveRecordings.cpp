#include "LiveRecordings.h"
#include "RecentEdits.h"
#include "Recordings.h"

#include <algorithm>
#include <mutex>

namespace gallium
{

struct LiveRecordings::Job
{
    resample::Recipe recipe;
    juce::String id;
    GraphPath path;
    juce::String samplerId;
    juce::uint32 startedAt = 0;

    std::atomic<bool> stop { false }, done { false };
    std::shared_ptr<const resample::Audio> sound; // once done
};

LiveRecordings::LiveRecordings (const NodeGraph& rootGraph, const Project& projectToWatch, GraphEngine& engineToTell)
    : root (rootGraph), project (projectToWatch), engine (engineToTell)
{
    startTimerHz (10);
}

LiveRecordings::~LiveRecordings()
{
    stopTimer();
    if (job != nullptr)
        job->stop = true; // it finishes by itself: it uses nothing of this
}

void LiveRecordings::makeNow()
{
    if (sampleRate <= 0.0)
        return; // the host hasn't said yet: it does before anything plays
    const std::lock_guard<std::recursive_mutex> guard (project.beingReplaced());
    if (job != nullptr)
        std::exchange (job, nullptr)->stop = true;
    look (true);
    engine.shareRecordings();
}

void LiveRecordings::lookSoon()
{
    lastLook = 0;
}

bool LiveRecordings::isUpToDate()
{
    const std::lock_guard<std::recursive_mutex> guard (project.beingReplaced());
    return job == nullptr && look (false);
}

double LiveRecordings::tempoToUse (bool now)
{
    // One that's moving is waited out, up to the point where it has to be right.
    const double tempo = getTempo();
    const auto ms = juce::Time::getMillisecondCounter();
    if (std::abs (tempo - seenTempo) > 1.0e-3)
    {
        seenTempo = tempo;
        tempoSince = ms;
    }
    if (now || ms - tempoSince > 400)
        usedTempo = seenTempo;
    return usedTempo;
}

void LiveRecordings::timerCallback()
{
    const std::unique_lock<std::recursive_mutex> guard (project.beingReplaced(), std::try_to_lock);
    if (! guard.owns_lock())
        return; // next time

    if (job != nullptr)
    {
        if (job->done)
            takeResult();
        else if (lastLook != 0)
            return;
    }

    const auto now = juce::Time::getMillisecondCounter();
    if (lastLook != 0 && now - lastLook < (RecentEdits::any() ? 80u : 1000u))
        return;
    lastLook = juce::jmax (1u, now);

    if (sampleRate <= 0.0)
        sampleRate = 48000.0; // a host that shows the window before it plays anything
    look (false);
    startTimerHz (job != nullptr ? 60 : 10);
}

void LiveRecordings::takeResult()
{
    const auto finished = std::exchange (job, nullptr);
    const auto* graph = project.resolve (finished->path);
    auto* sampler = graph != nullptr ? dynamic_cast<SamplerNode*> (graph->findNode (finished->samplerId)) : nullptr;
    if (sampler == nullptr || ! sampler->isLinked())
        return;

    if (finished->sound != nullptr)
        give (*sampler, finished->id, finished->sound);
    else if (! finished->stop)
    {
        sampler->recordingState = SamplerNode::RecordingState::failed;
        sampler->madeFrom = finished->id; // until something changes
    }
    engine.shareRecordings();
    lastLook = 0; // the next one, or what changed meanwhile
}

std::shared_ptr<const resample::Audio> LiveRecordings::findRecent (const juce::String& id) const
{
    for (const auto& [recentId, sound] : recent)
        if (recentId == id)
            return sound;
    return recordings::find (id); // another Sampler has it: copied, or in another Gallium
}

void LiveRecordings::give (SamplerNode& sampler, const juce::String& id, std::shared_ptr<const resample::Audio> sound)
{
    if (std::none_of (recent.begin(), recent.end(), [&id] (const auto& r) { return r.first == id; }))
    {
        recent.emplace_front (id, sound);
        size_t frames = 0, n = 0;
        while (n < recent.size() && n < maxRecent && (frames += (size_t) recent[n].second->numFrames) <= maxRecentFrames)
            ++n;
        recent.resize (juce::jmax ((size_t) 1, n));
    }
    recordings::lend (id, sound);
    sampler.setRecording (std::move (sound), {});
    sampler.madeFrom = id;
    sampler.recordingState = SamplerNode::RecordingState::ready;
}

void LiveRecordings::keepUnplugged (SamplerNode& sampler)
{
    // What it was made from is gone, so from now on the patch holds it.
    if (const auto sound = sampler.getCurrentSample(); sound != nullptr && sound->recording && sampler.getRecordingId().isEmpty())
    {
        recordings::Kept kept;
        if (const auto id = recordings::keep (*sound, kept); id.isNotEmpty())
            sampler.setRecording (recordings::find (id), id);
    }
    sampler.madeFrom = {};
    sampler.recordingState = SamplerNode::RecordingState::ready;
}

bool LiveRecordings::look (bool now)
{
    auto linked = resample::findLinked (root);
    if (linked.empty())
        return true;

    const double tempo = tempoToUse (now);
    bool allReady = true, gaveAny = false;
    std::vector<const SamplerNode*> ready; // up to date, so whatever's made from them can be made

    // Each pass does those whose own sources are settled; what's left after
    // a pass that settles none goes round in a circle.
    for (bool progress = true; progress && ! linked.empty();)
    {
        progress = false;
        for (auto it = linked.begin(); it != linked.end();)
        {
            auto& sampler = *it->sampler;
            if (! sampler.isLinked())
            {
                keepUnplugged (sampler);
                gaveAny = progress = true;
                it = linked.erase (it);
                continue;
            }

            const auto recipe = resample::describe (project, it->path, sampler, tempo, sampleRate);
            sampler.recordingIsRandom = recipe.isRandom;
            sampler.recordingHearsNotes = recipe.hearsNotes;
            const bool settled = std::all_of (recipe.madeFrom.begin(), recipe.madeFrom.end(), [&ready] (const auto* s)
            {
                return std::find (ready.begin(), ready.end(), s) != ready.end();
            });
            if (recipe.goesRound || ! settled)
            {
                ++it;
                continue;
            }

            const auto id = recipe.id();
            if (job != nullptr && job->samplerId == sampler.id && job->path == it->path && job->id != id
                && juce::Time::getMillisecondCounter() - job->startedAt > 250)
                job->stop = true; // a long one, already out of date

            if (sampler.madeFrom != id)
            {
                auto sound = findRecent (id);
                if (sound == nullptr && now)
                    sound = resample::play (recipe);

                if (sound != nullptr)
                {
                    give (sampler, id, std::move (sound));
                    gaveAny = true;
                }
                else if (now)
                {
                    sampler.madeFrom = id; // it can't be made, until something changes
                    sampler.recordingState = SamplerNode::RecordingState::failed;
                }
                else
                {
                    allReady = false;
                    sampler.recordingState = SamplerNode::RecordingState::making;
                    if (job == nullptr)
                    {
                        job = std::make_shared<Job>();
                        job->recipe = recipe;
                        job->id = id;
                        job->path = it->path;
                        job->samplerId = sampler.id;
                        job->startedAt = juce::Time::getMillisecondCounter();
                        worker->addJob ([j = job]
                        {
                            j->sound = resample::play (j->recipe, &j->stop);
                            j->done = true;
                        });
                    }
                    ++it; // and whatever's made from it waits
                    continue;
                }
            }
            if (sampler.recordingState != SamplerNode::RecordingState::failed)
                sampler.recordingState = recipe.hearsInput ? SamplerNode::RecordingState::hearsInput : SamplerNode::RecordingState::ready;
            ready.push_back (&sampler);
            progress = true;
            it = linked.erase (it);
        }
    }

    // What's left is waiting for one being made, or, once none is, made from
    // itself (or from one that is).
    for (auto& l : linked)
        l.sampler->recordingState = allReady ? SamplerNode::RecordingState::goesRound : SamplerNode::RecordingState::making;

    if (gaveAny)
        engine.shareRecordings();
    return allReady;
}

} // namespace gallium
