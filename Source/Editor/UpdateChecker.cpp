#include "UpdateChecker.h"
#include "AppInfo.h"

namespace gallium::updates
{

namespace
{
    /** "0.1.6" as { 0, 1, 6 }, and nothing for what isn't a version. */
    std::vector<int> numbersIn (const juce::String& version)
    {
        std::vector<int> numbers;
        for (const auto& part : juce::StringArray::fromTokens (version, ".", ""))
        {
            if (part.isEmpty() || part.length() > 5 || ! part.containsOnly ("0123456789") || numbers.size() >= 4)
                return {};
            numbers.push_back (part.getIntValue());
        }
        return numbers;
    }
}

juce::String versionIn (const juce::String& answer)
{
    const auto tag = juce::JSON::parse (answer).getProperty ("tag_name", juce::var()).toString().trim();
    const auto version = tag.startsWithIgnoreCase ("v") ? tag.substring (1) : tag;
    return numbersIn (version).size() >= 2 ? version : juce::String();
}

bool isNewer (const juce::String& a, const juce::String& b)
{
    auto x = numbersIn (a), y = numbersIn (b);
    if (x.empty() || y.empty())
        return false;
    x.resize (4);
    y.resize (4);
    return x > y;
}

bool isDue (const settings::Settings& s, juce::Time now)
{
    const auto since = now - juce::Time (s.lastLooked);
    return s.lookForUpdates && (since >= juce::RelativeTime::days (7) || since < juce::RelativeTime()); // or the clock has been put back
}

juce::String newerVersion (const settings::Settings& s)
{
    return isNewer (s.latestVersion, app::version()) ? s.latestVersion : juce::String();
}

juce::String versionToMention (const settings::Settings& s)
{
    return s.lookForUpdates && s.latestVersion != s.skippedVersion ? newerVersion (s) : juce::String();
}

//==============================================================================
Checker::Checker() : juce::Thread ("Gallium update check") {}

Checker::~Checker()
{
    stopTimer();
    signalThreadShouldExit();
    {
        const juce::ScopedLock sl (lock);
        if (asking != nullptr)
            asking->cancel();
    }
    stopThread (15000); // longer than any of it can take
    cancelPendingUpdate();
}

void Checker::windowOpened()
{
    // Not straight away: some hosts open a window just to look at a plugin,
    // and there's enough to do as one opens.
    if (isDue (settings->get(), juce::Time::getCurrentTime()) && ! isThreadRunning())
        startTimer (5000);
}

void Checker::timerCallback()
{
    stopTimer();
    const auto now = juce::Time::getCurrentTime();
    if (! isDue (settings->get(), now) || isThreadRunning() || now - lastTry < juce::RelativeTime::hours (1))
        return;
    lastTry = now;
    startThread (juce::Thread::Priority::low);
}

void Checker::run()
{
    juce::WebInputStream stream (app::latestVersion(), false);
    stream.withConnectionTimeout (8000).withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: Gallium");
    {
        const juce::ScopedLock sl (lock);
        if (threadShouldExit())
            return;
        asking = &stream;
    }

    juce::MemoryOutputStream answer;
    if (stream.connect (nullptr) && stream.getStatusCode() == 200)
        answer.writeFromInputStream (stream, 1 << 20);

    {
        const juce::ScopedLock sl (lock);
        asking = nullptr;
        found = versionIn (answer.toUTF8());
        if (threadShouldExit() || found.isEmpty())
            return;
    }
    triggerAsyncUpdate();
}

void Checker::handleAsyncUpdate()
{
    juce::String version;
    {
        const juce::ScopedLock sl (lock);
        version = found;
    }
    settings->update ([&version] (settings::Settings& s)
    {
        s.latestVersion = version;
        s.lastLooked = juce::Time::currentTimeMillis();
    });
}

} // namespace gallium::updates
