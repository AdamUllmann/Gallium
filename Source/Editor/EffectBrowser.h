#pragma once

#include <JuceHeader.h>

#include <functional>

namespace gallium::editor
{

/**
    The effect browser: the built-in effects (Graph/EffectLibrary.h) by
    kind, each with a line about it, on a card over the editor like the
    patch browser. Opened by the board's + buttons; clicking an effect
    adds it and closes the browser.
*/
class EffectBrowser : public juce::Component
{
public:
    EffectBrowser();
    ~EffectBrowser() override;

    /** Shows the browser; `whereText` says where the effect will go ("Goes just before Audio Out"). */
    void show (const juce::String& whereText);
    void hide();

    /** An effect was clicked: its index in effects::builtIn(). */
    std::function<void (int effectIndex)> onChoose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class List;

    juce::Rectangle<int> cardBounds() const;

    juce::Label titleLabel, whereLabel;
    juce::TextButton cancelButton { "Cancel" };
    juce::Viewport viewport;
    std::unique_ptr<List> list;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectBrowser)
};

} // namespace gallium::editor
