#pragma once

#include <JuceHeader.h>

namespace gallium
{

/**
    When someone last did something that could have edited a patch.

    Nothing announces every edit: knobs, menus and tick boxes write straight
    to the nodes. So whatever has to notice one compares the whole patch with
    how it was, a few times a second: undo, and GraphEngine handing changed
    settings to the voices. On a big patch that was a tenth of a core with
    nobody touching anything, and a hitch several times a second while
    zooming. They ask this first. Just after a click, a drag or some typing
    they look as often as they always did; otherwise about once a second, for
    a change that came from anywhere else.

    Message thread only, and shared by every Gallium in the process: at worst
    an edit in one makes the others look too.
*/
class RecentEdits
{
public:
    static void note() noexcept      { last() = juce::Time::getMillisecondCounter(); }
    static bool any() noexcept       { return juce::Time::getMillisecondCounter() - last() < 1500u; }

private:
    static juce::uint32& last() noexcept
    {
        static juce::uint32 ms = 0;
        return ms;
    }
};

} // namespace gallium
