#include "StartingPatch.h"
#include "Settings.h"
#include "../Graph/DefaultPatch.h"

namespace gallium::editor
{

namespace
{
    // Gallium FX's empty patch passes its input through, and so does its
    // starter: the starter synth is an instrument, which has no place in
    // an effect slot.
   #if defined (JucePlugin_IsSynth) && JucePlugin_IsSynth
    constexpr bool isEffect = false;
   #else
    constexpr bool isEffect = true;
   #endif
}

std::optional<Project::LoadResult> buildStartingPatch (NodeGraph& graph, juce::String& problem)
{
    // Read here, not from settings::get(): the processor starts before any
    // editor has loaded the settings.
    const juce::SharedResourcePointer<settings::SettingsManager> manager;
    const auto& s = manager->get();

    if (s.startWith == settings::StartWith::empty || (isEffect && s.startWith == settings::StartWith::starter))
    {
        resetGraphToEmptyPatch (graph, isEffect);
        return std::nullopt;
    }

    if (s.startWith == settings::StartWith::patchFile)
    {
        const juce::File file (juce::File::isAbsolutePath (s.startPatchFile) ? s.startPatchFile : juce::String());

        if (! file.existsAsFile())
        {
            problem = "The patch new patches start with, \"" + file.getFileName() + "\", isn't there any more "
                      "(Settings > Editing).";
        }
        else
        {
            auto loaded = Project::loadFile (file);
            if (loaded.success)
                return loaded;

            problem = "The patch new patches start with, \"" + file.getFileName() + "\", couldn't be loaded:\n"
                      + loaded.error;
        }
    }

    if (isEffect)
        resetGraphToEmptyPatch (graph, true);
    else
        resetGraphToDefaultPatch (graph);
    return std::nullopt;
}

juce::String describeStartingPatch()
{
    const juce::SharedResourcePointer<settings::SettingsManager> manager;
    const auto& s = manager->get();

    if (isEffect && s.startWith != settings::StartWith::patchFile)
        return "Audio In wired straight to Audio Out";

    switch (s.startWith)
    {
        case settings::StartWith::empty:     return "an empty patch";
        case settings::StartWith::patchFile:
            if (juce::File::isAbsolutePath (s.startPatchFile))
                return "\"" + juce::File (s.startPatchFile).getFileNameWithoutExtension() + "\"";
            break;
        case settings::StartWith::starter:   break;
    }
    return isEffect ? "Audio In wired straight to Audio Out" : "the starter synth";
}

} // namespace gallium::editor
