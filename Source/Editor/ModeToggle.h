#pragma once

#include <JuceHeader.h>
#include <functional>

namespace gallium::editor
{

/**
    The "Text | Graph" switch atop the graph editor panel -- the Text side
    (text/code view) on the left, "Graph" on the right, with a sliding
    highlight pill that eases between the two (same Timer-based lerp
    pattern as NodeGraphEditor's zoom animation).

    Deliberately a "dumb" toggle: clicking it never changes state on its
    own, it only reports what the user is requesting via onToggle.
    GraphEditorPanel decides whether to actually accept that (e.g. after a
    confirmation) and calls setTextMode() to reflect the outcome -- which
    also covers snapping back to the old state if the user cancels.
*/
class ModeToggle : public juce::Component,
                    private juce::Timer
{
public:
    ModeToggle();

    void paint (juce::Graphics& g) override;
    void mouseUp (const juce::MouseEvent& e) override;

    bool isTextMode() const noexcept { return textModeActive; }

    /** Moves the toggle's state, optionally animated. Does not fire onToggle -- this is how the owner syncs it after deciding the outcome. */
    void setTextMode (bool shouldBeTextMode, bool animate);

    /** Fired when the user clicks the toggle, with the state they're requesting. */
    std::function<void (bool wantsTextMode)> onToggle;

private:
    void timerCallback() override;

    static constexpr float easing = 0.3f;

    bool textModeActive = false;
    float currentSlide = 1.0f; // 0 = fully on the "{;}" side, 1 = fully on "Graph" -- kept consistent with textModeActive's default above
    float targetSlide = 1.0f;
};

} // namespace gallium::editor
