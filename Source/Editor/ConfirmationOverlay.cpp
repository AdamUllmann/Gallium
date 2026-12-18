#include "ConfirmationOverlay.h"
#include "Skin.h"

namespace gallium::editor
{

ConfirmationOverlay::ConfirmationOverlay()
{
    titleLabel.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    titleLabel.setBorderSize ({});
    addAndMakeVisible (titleLabel);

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

void ConfirmationOverlay::show (const juce::String& title, const juce::String& messageText,
                                 const juce::String& confirmButtonText, std::function<void (bool)> onResult,
                                 const juce::String& cancelButtonText)
{
    titleLabel.setText (title, juce::dontSendNotification);
    message = messageText;
    confirmButton.setButtonText (confirmButtonText);
    cancelButton.setButtonText (cancelButtonText);
    callback = std::move (onResult);

    // Explicit, not assumed -- this same overlay instance might have
    // just been used for showMessage() below, which hides this.
    cancelButton.setVisible (true);
    textField.setVisible (false);

    appear();
}

void ConfirmationOverlay::showMessage (const juce::String& title, const juce::String& messageText,
                                        const juce::String& buttonText, std::function<void()> onDismissed)
{
    titleLabel.setText (title, juce::dontSendNotification);
    message = messageText;
    confirmButton.setButtonText (buttonText);

    // Reuses confirmButton's own onClick (always calls cb(true)) --
    // wrapped so the bool this class's own show() cares about just gets
    // discarded, since a pure information message only ever has the one
    // outcome.
    callback = [onDismissed] (bool) { if (onDismissed) onDismissed(); };

    cancelButton.setVisible (false);
    textField.setVisible (false);

    appear();
}

void ConfirmationOverlay::showTextPrompt (const juce::String& title, const juce::String& messageText, const juce::String& initialText,
                                           const juce::String& confirmButtonText, std::function<void (bool, const juce::String&)> onResult)
{
    titleLabel.setText (title, juce::dontSendNotification);
    message = messageText;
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

    appear();
    textField.grabKeyboardFocus();
    textField.selectAll();
}

void ConfirmationOverlay::appear()
{
    // The card's size depends on what it says, so lay it out afresh each time.
    for (auto* button : { &confirmButton, &cancelButton })
        button->setSize (juce::jmax (96, button->getBestWidthForHeight (buttonHeight) + 24), buttonHeight);

    setVisible (true);
    toFront (true);
    resized();
    repaint();
}

juce::TextLayout ConfirmationOverlay::messageLayout (int width) const
{
    juce::AttributedString text;
    text.append (message, juce::Font (juce::FontOptions (13.5f)), gallium::skin::get().colours.textSecondary);
    text.setWordWrap (juce::AttributedString::byWord);
    text.setLineSpacing (2.0f);

    juce::TextLayout layout;
    layout.createLayout (text, (float) width);
    return layout;
}

juce::Rectangle<int> ConfirmationOverlay::cardBounds() const
{
    const int width = juce::jmin (cardWidth, getWidth() - 48);
    const int textWidth = width - 2 * padding;

    int height = padding + 24;                                   // title
    if (message.isNotEmpty())
        height += 10 + (int) std::ceil (messageLayout (textWidth).getHeight());
    if (textField.isVisible())
        height += 14 + 30;
    height += 22 + buttonHeight + padding;

    height = juce::jmin (height, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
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

    const auto cardArea = cardBounds();
    const auto card = cardArea.toFloat();
    const float corner = juce::jmax (skin.shape.controlCorner, skin.shape.nodeCorner);
    gallium::skin::drawShadow (g, card, corner, 28.0f, 1.5f);
    g.setColour (skin.colours.dialog);
    g.fillRoundedRectangle (card, corner);
    g.setColour (skin.colours.menuBorder);
    g.drawRoundedRectangle (card.reduced (0.5f), corner, 1.0f);

    if (message.isNotEmpty())
    {
        auto text = cardArea.reduced (padding).withTrimmedTop (24 + 10).toFloat();
        const auto layout = messageLayout ((int) text.getWidth());
        g.saveState();
        g.reduceClipRegion (text.toNearestInt());
        layout.draw (g, text.withHeight (juce::jmax (text.getHeight(), layout.getHeight())));
        g.restoreState();
    }
}

void ConfirmationOverlay::resized()
{
    auto card = cardBounds().reduced (padding);

    titleLabel.setBounds (card.removeFromTop (24));

    auto buttonRow = card.removeFromBottom (buttonHeight);

    if (textField.isVisible())
    {
        card.removeFromBottom (22);
        textField.setBounds (card.removeFromBottom (30));
    }

    confirmButton.setBounds (buttonRow.removeFromRight (confirmButton.getWidth()));
    buttonRow.removeFromRight (10);
    cancelButton.setBounds (buttonRow.removeFromRight (cancelButton.getWidth()));
}

} // namespace gallium::editor
