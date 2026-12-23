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

    The search box (or just typing) filters by name, description and kind,
    as in the patch browser. Up and Down move the highlight, Return adds
    the highlighted effect, and Escape clears the search, then closes.
*/
class EffectBrowser : public juce::Component
{
public:
    EffectBrowser();
    ~EffectBrowser() override;

    /** Shows the browser; `whereText` says where the effect will go ("Goes just before Audio Out"). */
    void show (const juce::String& whereText);
    void hide();

    /** An effect was chosen: its index in effects::builtIn(). */
    std::function<void (int effectIndex)> onChoose;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    class List;
    class SearchField;

    juce::Rectangle<int> cardBounds() const;
    void updateSearch();
    void choose (int effectIndex);

    juce::Label titleLabel, whereLabel, emptyLabel;
    juce::TextButton cancelButton { "Cancel" };
    juce::Viewport viewport;
    std::unique_ptr<List> list;
    std::unique_ptr<SearchField> searchField;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectBrowser)
};

} // namespace gallium::editor
