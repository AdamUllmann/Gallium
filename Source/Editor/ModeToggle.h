#pragma once

#include <JuceHeader.h>

#include <functional>

namespace gallium::editor
{

/**
    The "Board | Graph | Text" switch atop the graph editor panel, with a
    sliding highlight pill that eases between the three (same Timer-based
    lerp pattern as NodeGraphEditor's zoom animation).

    Deliberately a "dumb" toggle: clicking it never changes state on its
    own, it only reports what the user is requesting via onRequest.
    GraphEditorPanel decides whether to actually accept that (e.g. after a
    confirmation) and calls setView() to reflect the outcome -- which
    also covers snapping back to the old state if the user cancels.
*/
class ModeToggle : public juce::Component,
                    private juce::Timer
{
public:
    enum class View { board = 0, graph = 1, text = 2 };

    ModeToggle();

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    View getView() const noexcept { return view; }

    /** Moves the toggle's state, optionally animated. Does not fire onRequest -- this is how the owner syncs it after deciding the outcome. */
    void setView (View newView, bool animate);

    /** Fired when the user clicks a segment other than the current one, with the view they're asking for. */
    std::function<void (View requested)> onRequest;

private:
    void timerCallback() override;

    static constexpr float easing = 0.3f;
    static constexpr int numSegments = 3;

    View view = View::graph;
    bool pressed = false;
    float currentSlide = 1.0f; // the pill's position, in segments: 0 = Board, 1 = Graph, 2 = Text
    float targetSlide = 1.0f;
};

} // namespace gallium::editor
