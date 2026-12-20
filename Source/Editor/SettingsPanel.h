#pragma once

#include <JuceHeader.h>
#include "Settings.h"
#include "SkinManager.h"
#include "ConfirmationOverlay.h"

namespace gallium::editor
{

/**
    The Settings window: a card over the editor (like ConfirmationOverlay)
    with every global setting (Settings.h), including the skin. Changes
    apply and save immediately; Done or Escape closes it.

    The settings are split into tabs, listed down the left like the patch
    browser's lists: Appearance, Navigation, Editing and Files. Each tab is
    a Page (SettingsPanel.cpp). A tab with settings of its own has a Reset
    button for just those. The tab last shown opens again next time (for as
    long as the host keeps Gallium loaded).

    To add a setting: add it to Settings (Settings.h), load and save it
    (Settings.cpp), and give it a control on the Page whose tab it belongs
    to -- including in that page's reset. A new kind of setting gets a new
    tab only if it doesn't fit any of them; docs/manual/USAGE.md lists every
    tab's settings.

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

    /** Opens on the About tab, whichever tab was open last. */
    void showAbout();

    /** Re-reads every control from the current settings and skin list. */
    void refresh();

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

    class Page;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    juce::Rectangle<int> cardBounds() const;
    juce::Rectangle<int> tabBounds (int index) const;
    int tabAt (juce::Point<int> position) const;
    void showTab (int index);
    void layoutPage();

    juce::SharedResourcePointer<settings::SettingsManager> settings;
    juce::SharedResourcePointer<skin::SkinManager> skins;

    juce::Label titleLabel, savedLabel;
    juce::TextButton resetButton, doneButton { "Done" };
    juce::Viewport viewport;
    std::vector<std::unique_ptr<Page>> pages;
    int currentTab = 0, hoveredTab = -1;

    // Questions a tab asks (moving files to a new folder), over the panel.
    ConfirmationOverlay confirm;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
};

} // namespace gallium::editor
