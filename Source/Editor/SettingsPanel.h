#pragma once

#include <JuceHeader.h>
#include "Settings.h"
#include "SkinManager.h"

namespace gallium::editor
{

/**
    The Settings window: a card over the editor (like ConfirmationOverlay)
    with every global setting (Settings.h), including the skin. Changes
    apply and save immediately; Done or Escape closes it.

    Skin actions that need a dialog of the editor's own -- naming a new
    skin, picking a file to install -- are passed back to the owner through
    the callbacks below.
*/
class SettingsPanel : public juce::Component,
                      private juce::ChangeListener
{
public:
    SettingsPanel();
    ~SettingsPanel() override;

    std::function<void()> onNewSkin;      // "Duplicate..." -- save the current skin as a new file
    std::function<void()> onInstallSkin;  // "Install..." -- copy a skin file into the skins folder

    void show();
    void hide();

    /** Re-reads every control from the current settings and skin list. */
    void refresh();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void mouseDown (const juce::MouseEvent& e) override;

private:
    class Content;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    juce::Rectangle<int> cardBounds() const;

    juce::SharedResourcePointer<settings::SettingsManager> settings;
    juce::SharedResourcePointer<skin::SkinManager> skins;

    juce::Label titleLabel, fileLabel;
    juce::TextButton resetButton { "Reset to defaults" }, doneButton { "Done" };
    juce::Viewport viewport;
    std::unique_ptr<Content> content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
};

} // namespace gallium::editor
