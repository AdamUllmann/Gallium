#pragma once

#include <JuceHeader.h>
#include <functional>

namespace gallium::editor
{

/**
    A simple in-app confirmation prompt: dims and covers its parent with a
    message and Confirm/Cancel buttons.

    Built as a plain Component rather than juce::AlertWindow specifically so
    this depends only on Label/TextButton/Graphics APIs already used
    throughout the rest of this codebase, rather than introducing a
    system-dialog API surface for the first time on a feature where getting
    it wrong would block the whole thing.

    Usage: add as the *last* child of whatever it should cover (so it's on
    top in z-order -- show() also calls toFront() defensively), size it to
    match that parent's full bounds, call show() with a message and a
    result callback. It hides itself as soon as the user responds.
*/
class ConfirmationOverlay : public juce::Component
{
public:
    ConfirmationOverlay();

    void show (const juce::String& title, const juce::String& message,
               const juce::String& confirmButtonText, std::function<void (bool confirmed)> onResult,
               const juce::String& cancelButtonText = "Cancel");

    /** Same internals as show(), but with only one button (no Cancel) --
        for a pure informational message (a load/save failure, say)
        rather than an actual yes/no choice. onDismissed is called once
        the user dismisses it; there's no bool, since there's only ever
        one outcome. */
    void showMessage (const juce::String& title, const juce::String& message,
                       const juce::String& buttonText, std::function<void()> onDismissed);

    /** Same card, with a one-line text field (pre-filled with initialText, selected, focused) above the buttons -- for naming things. Return confirms, Escape cancels. onResult receives the trimmed text. */
    void showTextPrompt (const juce::String& title, const juce::String& message, const juce::String& initialText,
                          const juce::String& confirmButtonText, std::function<void (bool confirmed, const juce::String& text)> onResult);

    void paint (juce::Graphics& g) override;
    bool keyPressed (const juce::KeyPress& key) override;
    void resized() override;

private:
    juce::Label titleLabel, messageLabel;
    juce::TextButton confirmButton, cancelButton { "Cancel" };
    juce::TextEditor textField;
    std::function<void (bool)> callback;

    void finish (bool confirmed);
};

} // namespace gallium::editor
