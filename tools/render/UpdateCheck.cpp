#include <JuceHeader.h>

#include "UpdateCheck.h"
#include "Editor/AppInfo.h"
#include "Editor/UpdateChecker.h"

#include <iostream>

using namespace gallium;

bool checkUpdates()
{
    bool ok = true;
    const auto expect = [&ok] (bool condition, const juce::String& what)
    {
        if (! condition)
            std::cerr << "update check: " << what << "\n";
        ok = ok && condition;
    };

    // The answers: GitHub's, and what else could come instead of one.
    const std::pair<const char*, const char*> answers[]
    {
        { R"({ "url": "https://api.github.com/x", "tag_name": "v0.1.6", "name": "Gallium 0.1.6", "draft": false })", "0.1.6" },
        { R"({ "tag_name": "1.0" })", "1.0" },
        { R"({ "tag_name": "v0.2.0-beta" })", "" },
        { R"({ "tag_name": "v0.2.0 <b>click here</b>" })", "" },
        { R"({ "tag_name": "v" })", "" },
        { R"({ "tag_name": "v3" })", "" },
        { R"({ "tag_name": "v1..2" })", "" },
        { R"({ "tag_name": "v1.99999999999" })", "" },
        { R"({ "tag_name": 7 })", "" },
        { R"({ "message": "Not Found", "status": "404" })", "" },
        { R"([ { "tag_name": "v0.1.6" } ])", "" },
        { "<!DOCTYPE html><title>Sign in to the airport's wifi</title>", "" },
        { "", "" },
    };
    for (const auto& [answer, version] : answers)
        expect (updates::versionIn (answer) == version, "\"" + updates::versionIn (answer) + "\" is read from " + juce::String (answer));

    const std::pair<const char*, const char*> inOrder[] { { "0.1.4", "0.1.5" }, { "0.1.9", "0.1.10" }, { "0.1.10", "0.2" }, { "0.9.9", "1.0" }, { "1.0", "1.0.1" } };
    for (const auto& [before, after] : inOrder)
        expect (updates::isNewer (after, before) && ! updates::isNewer (before, after), juce::String (after) + " isn't after " + before);
    expect (! updates::isNewer ("1.0", "1.0.0") && ! updates::isNewer ("1.0.0", "1.0"), "1.0 and 1.0.0 aren't the same");
    expect (! updates::isNewer ({}, "0.1.4") && ! updates::isNewer ("9.9", "unknown"), "something's after what isn't a version");

    // When it asks.
    const auto now = juce::Time::getCurrentTime();
    const auto due = [&now] (juce::RelativeTime ago, bool on = true)
    {
        settings::Settings s;
        s.lookForUpdates = on;
        s.lastLooked = (now - ago).toMilliseconds();
        return updates::isDue (s, now);
    };
    expect (updates::isDue ({}, now) && due (juce::RelativeTime::days (8)) && due (juce::RelativeTime::days (-300)), "it doesn't ask when it's time to");
    expect (! due (juce::RelativeTime::days (6)) && ! due (juce::RelativeTime()), "it asks more than once a week");
    expect (! due (juce::RelativeTime::days (8), false), "it asks though it's turned off");

    // When it says so.
    settings::Settings s;
    expect (updates::newerVersion (s).isEmpty() && updates::versionToMention (s).isEmpty(), "there's a newer version before it has asked");
    s.latestVersion = app::version();
    expect (updates::newerVersion (s).isEmpty(), "this version is newer than itself");
    s.latestVersion = "999.0";
    expect (updates::newerVersion (s) == "999.0" && updates::versionToMention (s) == "999.0", "a newer version isn't mentioned");
    s.skippedVersion = "999.0";
    expect (updates::newerVersion (s) == "999.0" && updates::versionToMention (s).isEmpty(), "a version is mentioned after \"Not now\"");
    s.latestVersion = "999.1";
    expect (updates::versionToMention (s) == "999.1", "the one after a skipped version isn't mentioned");
    s.lookForUpdates = false;
    expect (updates::versionToMention (s).isEmpty(), "a version is mentioned though it's turned off");
    return ok;
}
