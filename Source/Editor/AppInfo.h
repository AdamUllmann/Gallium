#pragma once

#include <JuceHeader.h>

namespace gallium::app
{

/*
    Facts about this copy of Gallium -- its version, and what it's running
    in -- and where its pages are online. The About tab shows them, and bug
    reports carry them.

    Links that describe a particular version (the manual, the licence)
    point at that version's tag, so they keep matching it after newer
    versions change the docs (docs/dev/COMPATIBILITY.md).
*/

/** "0.1.1": the version in CMakeLists.txt. */
juce::String version();

/** How it's running: "VST3 in Ableton Live 12", "AU in Logic Pro", "Standalone app"... */
juce::String runningAs();

/** "Windows 11, x64", "Mac OSX 14.5.0, arm64"... */
juce::String system();

/** Everything above, a line each, for pasting into a bug report. */
juce::String versionInfo();

inline const juce::String repository = "https://github.com/AdamUllmann/Gallium";
inline const juce::String koFi       = "https://ko-fi.com/adamullmann";

juce::URL manual();            // this version's manual
juce::URL changelog();         // the latest changelog, which lists newer versions too
juce::URL latestRelease();     // where a newer version would be
juce::URL latestVersion();     // the same for UpdateChecker to read. Every released Gallium keeps asking there: never change it
juce::URL newIssue();          // a new bug report, with versionInfo() filled in
juce::URL licence();           // this version's LICENSE

} // namespace gallium::app
