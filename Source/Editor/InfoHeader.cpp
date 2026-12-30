#include "InfoHeader.h"
#include "Skin.h"

namespace gallium::editor
{

InfoHeader::InfoHeader()
{
    setInterceptsMouseClicks (false, true);
    link.setFont (juce::Font (juce::FontOptions (12.5f)), false, juce::Justification::centredLeft);
    link.setMouseClickGrabsKeyboardFocus (false); // the arrow keys stay with the list
    addChildComponent (link);
}

void InfoHeader::set (const juce::String& newTitle, const juce::String& newDescription, const juce::String& website, const juce::String& newNote)
{
    title = newTitle;
    description = newDescription;
    note = newNote;
    link.setVisible (website.isNotEmpty());
    if (website.isNotEmpty())
    {
        const auto address = website.fromFirstOccurrenceOf ("://", false, false);
        link.setButtonText ("More at " + (address.startsWith ("www.") ? address.substring (4) : address).trimCharactersAtEnd ("/"));
        link.setURL (juce::URL (website));
        link.setTooltip (website);
    }
}

void InfoHeader::setWidth (int width)
{
    const auto& c = skin::get().colours;
    juce::AttributedString text;
    text.setWordWrap (juce::AttributedString::byWord);
    text.append (title, juce::Font (juce::FontOptions (14.5f, juce::Font::bold)), c.text);
    if (description.isNotEmpty())
        text.append ("\n" + description, juce::Font (juce::FontOptions (12.5f)), c.textSecondary);
    if (note.isNotEmpty())
        text.append ("\n" + note, juce::Font (juce::FontOptions (12.5f)), c.textDim);
    const int inside = juce::jmax (50, width - 24);
    words.createLayout (text, (float) inside);

    const int height = juce::roundToInt (words.getHeight());
    link.setColour (juce::HyperlinkButton::textColourId, c.accent);
    link.setBounds (11, height + 5, inside, 20);
    link.changeWidthToFitText();
    link.setSize (juce::jmin (inside, link.getWidth()), 20);
    setSize (width, height + 14 + (link.isVisible() ? 20 : 0));
    repaint();
}

void InfoHeader::paint (juce::Graphics& g)
{
    words.draw (g, getLocalBounds().reduced (12, 2).toFloat());
}

} // namespace gallium::editor
