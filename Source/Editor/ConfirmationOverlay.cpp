#include "ConfirmationOverlay.h"
#include "Skin.h"
#include "Skin.h"

namespace gallium::editor
{

ConfirmationOverlay::ConfirmationOverlay()
{
    titleLabel.setFont (juce::Font (16.0f, juce::Font::bold));
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);

    messageLabel.setFont (juce::Font (13.5f));
    messageLabel.setJustificationType (juce::Justification::topLeft);
    messageLabel.getProperties().set ("skinColour", "textSecondary");
    addAndMakeVisible (messageLabel);

    confirmButton.getProperties().set ("skinRole", "primary");
    confirmButton.onClick = [this] { finish (true); };
    addAndMakeVisible (confirmButton);

    cancelButton.onClick = [this] { finish (false); };
    addAndMakeVisible (cancelButton);

    textField.setFont (juce::Font (15.0f));
    textField.onReturnKey = [this] { finish (true); };
    textField.onEscapeKey = [this] { finish (false); };
    addChildComponent (textField);

    setWantsKeyboardFocus (true);

    setVisible (false);
}

void ConfirmationOverlay::show (const juce::String& title, const juce::String& message,
                                 const juce::String& confirmButtonText, std::function<void (bool)> onResult,
                                 const juce::String& cancelButtonText)
{
    titleLabel.setText (title, juce::dontSendNotification);
    messageLabel.setText (message, juce::dontSendNotification);
    confirmButton.setButtonText (confirmButtonText);
    cancelButton.setButtonText (cancelButtonText);
    callback = std::move (onResult);

    // Explicit, not assumed -- this same overlay instance might have
    // just been used for showMessage() below, which hides this.
    cancelButton.setVisible (true);
    textField.setVisible (false);

    setVisible (true);
    toFront (true);
}

void ConfirmationOverlay::showMessage (const juce::String& title, const juce::String& message,
                                        const juce::String& buttonText, std::function<void()> onDismissed)
{
    titleLabel.setText (title, juce::dontSendNotification);
    messageLabel.setText (message, juce::dontSendNotification);
    confirmButton.setButtonText (buttonText);

    // Reuses confirmButton's own onClick (always calls cb(true)) --
    // wrapped so the bool this class's own show() cares about just gets
    // discarded, since a pure information message only ever has the one
    // outcome.
    callback = [onDismissed] (bool) { if (onDismissed) onDismissed(); };

    cancelButton.setVisible (false);
    textField.setVisible (false);

    setVisible (true);
    toFront (true);
}

void ConfirmationOverlay::showTextPrompt (const juce::String& title, const juce::String& message, const juce::String& initialText,
                                           const juce::String& confirmButtonText, std::function<void (bool, const juce::String&)> onResult)
{
    titleLabel.setText (title, juce::dontSendNotification);
    messageLabel.setText (message, juce::dontSendNotification);
    confirmButton.setButtonText (confirmButtonText);
    cancelButton.setButtonText ("Cancel");
    cancelButton.setVisible (true);

    textField.setText (initialText, juce::dontSendNotification);
    textField.setVisible (true);

    callback = [this, onResult] (bool confirmed)
    {
        if (onResult)
            onResult (confirmed, textField.getText().trim());
    };

    setVisible (true);
    toFront (true);
    resized();
    textField.grabKeyboardFocus();
    textField.selectAll();
}

void ConfirmationOverlay::finish (bool confirmed)
{
    setVisible (false);
    auto cb = callback;
    callback = nullptr;
    if (cb)
        cb (confirmed);
}

bool ConfirmationOverlay::keyPressed (const juce::KeyPress& key)
{
    if (! isVisible())
        return false;

    if (key == juce::KeyPress::escapeKey)
    {
        finish (false);
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        finish (true);
        return true;
    }

    return false;
}

void ConfirmationOverlay::paint (juce::Graphics& g)
{
    const auto& skin = gallium::skin::get();
    g.fillAll (skin.colours.overlay);

    auto card = getLocalBounds().reduced (juce::jmax (24, getWidth() / 6), juce::jmax (24, getHeight() / 3)).toFloat();
    const float corner = juce::jmax (skin.shape.controlCorner, skin.shape.nodeCorner);
    gallium::skin::drawShadow (g, card, corner, 28.0f, 1.5f);
    g.setColour (skin.colours.dialog);
    g.fillRoundedRectangle (card, corner);
    g.setColour (skin.colours.menuBorder);
    g.drawRoundedRectangle (card.reduced (0.5f), corner, 1.0f);
}

void ConfirmationOverlay::resized()
{
    auto card = getLocalBounds().reduced (juce::jmax (24, getWidth() / 6), juce::jmax (24, getHeight() / 3)).reduced (20);

    titleLabel.setBounds (card.removeFromTop (28));
    card.removeFromTop (8);

    auto buttonRow = card.removeFromBottom (32);
    card.removeFromBottom (12);

    if (textField.isVisible())
    {
        textField.setBounds (card.removeFromBottom (30));
        card.removeFromBottom (8);
    }

    messageLabel.setBounds (card);

    confirmButton.setBounds (buttonRow.removeFromRight (150));
    buttonRow.removeFromRight (10);
    cancelButton.setBounds (buttonRow.removeFromRight (100));
}

} // namespace gallium::editor
