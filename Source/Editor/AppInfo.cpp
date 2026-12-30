#include "AppInfo.h"

#ifndef GALLIUM_VERSION
 #define GALLIUM_VERSION "unknown"
#endif

namespace gallium::app
{

juce::String version() { return GALLIUM_VERSION; }

juce::String runningAs()
{
    const auto type = juce::PluginHostType::getPluginLoadedAs();
    if (type == juce::AudioProcessor::wrapperType_Standalone)
        return "Standalone app";

    const auto format = type == juce::AudioProcessor::wrapperType_Undefined
                            ? juce::String ("Plugin")
                            : juce::String (juce::AudioProcessor::getWrapperTypeDescription (type));
    const auto host = juce::String (juce::PluginHostType().getHostDescription());
    return host.isEmpty() || host == "Unknown" ? format : format + " in " + host;
}

juce::String system()
{
   #if JUCE_ARM
    const juce::String arch = juce::SystemStats::isOperatingSystem64Bit() ? "arm64" : "arm";
   #else
    const juce::String arch = juce::SystemStats::isOperatingSystem64Bit() ? "x64" : "x86";
   #endif
    return juce::SystemStats::getOperatingSystemName() + ", " + arch;
}

juce::String versionInfo()
{
    return "Gallium " + version() + "\n"
         + "Running as: " + runningAs() + "\n"
         + "System: " + system();
}

namespace
{
    juce::URL atThisVersion (const juce::String& path)
    {
        return juce::URL (repository + "/blob/v" + version() + "/" + path);
    }
}

juce::URL manual()        { return atThisVersion ("docs/manual/USAGE.md"); }
juce::URL licence()       { return atThisVersion ("LICENSE"); }
juce::URL changelog()     { return juce::URL (repository + "/blob/main/CHANGELOG.md"); }
juce::URL latestRelease() { return juce::URL (repository + "/releases/latest"); }
juce::URL latestVersion() { return juce::URL ("https://api.github.com/repos/AdamUllmann/Gallium/releases/latest"); }

juce::URL newIssue()
{
    return juce::URL (repository + "/issues/new")
        .withParameter ("body", "**What happened:**\n\n\n"
                                "**What you expected:**\n\n\n"
                                "**How to make it happen:**\n\n\n"
                                "---\n" + versionInfo());
}

} // namespace gallium::app
