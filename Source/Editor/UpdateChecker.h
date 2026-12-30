#pragma once

#include <JuceHeader.h>
#include "Settings.h"

namespace gallium::updates
{

/*
    Whether there's a newer Gallium than this one.

    At most once a week, a few seconds after a window opens, GitHub is asked
    for its latest release. The version in the answer is kept in the settings,
    and the next window to open mentions it (Editor/UpdateNotice.h). Nothing
    about the user goes with the question, nothing's downloaded or installed,
    and without an answer nothing happens. Settings > About turns it off.

    Every Gallium from 0.1.5 on asks at the same address for as long as it's
    installed, and reads the answer the same way: see docs/dev/RELEASING.md.
*/

/** The version in GitHub's answer about a release: "0.1.6" for a tag of "v0.1.6". Empty for anything but numbers. */
juce::String versionIn (const juce::String& answer);

/** Whether version `a` is after `b`: 0.1.10 is after 0.1.9, and 0.2 after 0.1.9. */
bool isNewer (const juce::String& a, const juce::String& b);

/** Whether it's time to ask again. */
bool isDue (const settings::Settings&, juce::Time now);

/** The newest version known, if it's newer than this one, or else empty. */
juce::String newerVersion (const settings::Settings&);

/** The same, for the notice: empty once the user has said "Not now" to that version. */
juce::String versionToMention (const settings::Settings&);

//==============================================================================
/** Asks. One is shared by every instance in the process (hold it with SharedResourcePointer), on the message thread. */
class Checker : private juce::Thread,
                private juce::Timer,
                private juce::AsyncUpdater
{
public:
    Checker();
    ~Checker() override;

    /** A window has opened. */
    void windowOpened();

private:
    void timerCallback() override;
    void run() override;
    void handleAsyncUpdate() override;

    juce::SharedResourcePointer<settings::SettingsManager> settings;
    juce::Time lastTry; // so that a computer that's offline isn't asked over and over

    juce::CriticalSection lock; // for the two below
    juce::WebInputStream* asking = nullptr;
    juce::String found;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Checker)
};

} // namespace gallium::updates
