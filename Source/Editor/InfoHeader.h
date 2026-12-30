#pragma once

#include <JuceHeader.h>

namespace gallium::editor
{

/**
    What a pack of patches or a folder of wavetables is, at the top of its list:
    its name and who made it, a description, and a link to where there's more,
    such as the shop it's from.
*/
class InfoHeader : public juce::Component
{
public:
    InfoHeader();

    /** `website` is shown as it is, so it's clear where it goes: it has to be safe to (packs::safeWebsite()). */
    void set (const juce::String& title, const juce::String& description, const juce::String& website, const juce::String& note = {});

    /** Makes it this wide, and as high as that takes. */
    void setWidth (int width);

    void paint (juce::Graphics& g) override;
    void lookAndFeelChanged() override { setWidth (getWidth()); } // the words keep their colours

private:
    juce::String title, description, note;
    juce::TextLayout words;
    juce::HyperlinkButton link;
};

} // namespace gallium::editor
