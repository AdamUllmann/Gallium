#include "PluginEditor.h"

GalliumAudioProcessorEditor::GalliumAudioProcessorEditor (GalliumAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      graphEditorPanel (p.project, [&p] { p.notifyGraphChanged(); }, p.macroParameterPool)
{
    addAndMakeVisible (graphEditorPanel);

    setResizable (true, true);
    setResizeLimits (640, 460, 2400, 1600);
    setSize (1140, 720); // wider than before: room for the graph explorer on the left

    skins->addChangeListener (this);
    settings->addChangeListener (this);
    graphEditorPanel.skinChanged();
    updateTooltipWindow();
}

GalliumAudioProcessorEditor::~GalliumAudioProcessorEditor()
{
    settings->removeChangeListener (this);
    skins->removeChangeListener (this);
}

void GalliumAudioProcessorEditor::updateTooltipWindow()
{
    if (! settings->get().showTooltips)
        tooltipWindow.reset();
    else if (tooltipWindow == nullptr)
        tooltipWindow = std::make_unique<juce::TooltipWindow> (this, 700);
}

namespace
{
    /** Labels and text editors keep the Font they were given, and a Font
        remembers the typeface it first resolved to -- so after the skin's
        font changes, give each one a fresh copy of its font. Fonts that
        name a specific family (the text view's) are left alone. */
    void refreshFonts (juce::Component& component)
    {
        auto fresh = [] (const juce::Font& f) -> std::optional<juce::Font>
        {
            if (f.getTypefaceName() != juce::Font::getDefaultSansSerifFontName())
                return std::nullopt;

            return juce::Font (juce::FontOptions (f.getHeight(), f.getStyleFlags()))
                       .withHorizontalScale (f.getHorizontalScale())
                       .withExtraKerningFactor (f.getExtraKerningFactor());
        };

        if (auto* label = dynamic_cast<juce::Label*> (&component))
        {
            if (const auto f = fresh (label->getFont()))
            {
                // Label ignores a font equal to its current one, cached typeface and all.
                label->setFont (f->withHeight (f->getHeight() + 1.0f));
                label->setFont (*f);
            }
        }
        else if (auto* editor = dynamic_cast<juce::TextEditor*> (&component))
        {
            // Also re-applies the text colour, which the skin may have changed.
            editor->applyFontToAllText (fresh (editor->getFont()).value_or (editor->getFont()));
        }

        for (auto* child : component.getChildren())
            refreshFonts (*child);
    }
}

void GalliumAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &settings.get())
    {
        updateTooltipWindow();
        return;
    }

    juce::Typeface::clearTypefaceCache();
    refreshFonts (*this);
    graphEditorPanel.skinChanged();
    sendLookAndFeelChange();
    repaint();
}

void GalliumAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (gallium::skin::get().colours.window);
}

void GalliumAudioProcessorEditor::resized()
{
    graphEditorPanel.setBounds (getLocalBounds().reduced (16));
}
