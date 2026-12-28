#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Nodes/OscillatorNode.h"

#include <functional>
#include <memory>

namespace gallium::editor
{

/**
    The small picture of an Oscillator's waveform, shown on the node in
    the empty space beside its sockets (so it doesn't make the node any
    bigger). Click it to open the waveform editor (WaveEditorPanel).
*/
class WavePreview : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit WavePreview (gallium::OscillatorNode& node);
    ~WavePreview() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { pressed = true; }
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { setLit (true); }
    void mouseExit (const juce::MouseEvent&) override { setLit (false); }

    std::function<void()> onClick;

    /** The shape it's showing: the custom one, or the built-in waveform's. */
    static gallium::CustomWave::Shape shapeFor (const gallium::OscillatorNode& node);

private:
    void timerCallback() override;
    void setLit (bool shouldBeLit);

    gallium::OscillatorNode& osc;
    int shownWaveform = -1;
    int shownVersion = -1;
    bool lit = false; // under the mouse
    bool pressed = false; // here: a press that only closed the editor lets go here too
};

/**
    The waveform editor: one custom shape, seen and edited two ways --
      - **Draw**: drag across the big display to draw the shape;
      - **Harmonics**: additive, like Serum's harmonic editor -- drag
        across the bars to set each harmonic's level (top) and phase
        (bottom); right-drag clears.
    Buttons start it from a basic shape, and Smooth softens a drawing.
    Every change plays at once: the Oscillator switches to Custom.

    It edits the Oscillator through a weak pointer, so closing it, or
    deleting the node while it's open, is always safe.
*/
class WaveEditorPanel : public juce::Component, private juce::Timer
{
public:
    WaveEditorPanel (std::weak_ptr<gallium::Node> oscillator, std::function<void()> onChanged);
    ~WaveEditorPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    gallium::CustomWave::Shape shape {};
    gallium::CustomWave::Harmonics harmonics; // the Harmonics view's levels (the largest 1) and phases

    /** The shape changed (from either view): play it. */
    void shapeEdited();

    /** Recomputes the harmonics from the shape (after drawing). */
    void harmonicsFromShape();

    class DrawView;
    class HarmonicsView;

private:
    void timerCallback() override;
    void showView (bool harmonicsView);
    void startFrom (int waveform);
    void smooth();

    std::weak_ptr<gallium::Node> oscillator;
    std::function<void()> onChanged;
    bool dirty = false;

    juce::TextButton drawTab { "Draw" }, harmonicsTab { "Harmonics" };
    juce::Label startLabel { {}, "Start from" };
    juce::TextButton sineButton { "Sine" }, sawButton { "Saw" }, squareButton { "Square" }, triangleButton { "Triangle" };
    juce::TextButton smoothButton { "Smooth" };
    juce::Label hint;
    std::unique_ptr<DrawView> drawView;
    std::unique_ptr<HarmonicsView> harmonicsView;
};

} // namespace gallium::editor
