#pragma once

#include <JuceHeader.h>
#include "Settings.h"

namespace gallium::editor
{

/** A line along the top of the window: a newer Gallium is out (UpdateChecker.h). */
class UpdateNotice : public juce::Component
{
public:
    UpdateNotice();

    /** Shows itself if there's a version to mention, as a window opens. */
    void showIfNewer();

    /** Goes away if what it says isn't so any more, such as after "Not now" in another window. */
    void hideIfOld();

    /** Once it has gone, so there's room to make up. */
    std::function<void()> onHidden;

    void paint (juce::Graphics& g) override;
    void resized() override;

    static constexpr int height = 36;

private:
    void hide();

    juce::SharedResourcePointer<settings::SettingsManager> settings;
    juce::String version;
    juce::TextButton whatsNew { "See what's new" }, notNow { "Not now" };
};

} // namespace gallium::editor
