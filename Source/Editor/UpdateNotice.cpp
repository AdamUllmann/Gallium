#include "UpdateNotice.h"
#include "AppInfo.h"
#include "Skin.h"
#include "UpdateChecker.h"

namespace gallium::editor
{

UpdateNotice::UpdateNotice()
{
    whatsNew.getProperties().set ("skinRole", "primary");
    whatsNew.setTooltip ("Opens the download page in your web browser");
    whatsNew.onClick = [this]
    {
        app::latestRelease().launchInDefaultBrowser();
        hide(); // until the next window
    };
    notNow.setTooltip ("Don't mention this version again");
    notNow.onClick = [this]
    {
        settings->update ([this] (settings::Settings& s) { s.skippedVersion = version; });
        hide();
    };
    for (auto* b : { &whatsNew, &notNow })
        addAndMakeVisible (*b);
    setVisible (false);
}

void UpdateNotice::showIfNewer()
{
    version = updates::versionToMention (settings->get());
    setVisible (version.isNotEmpty());
}

void UpdateNotice::hideIfOld()
{
    if (isVisible() && updates::versionToMention (settings->get()) != version)
        hide();
}

void UpdateNotice::hide()
{
    if (! isVisible())
        return;
    setVisible (false);
    if (onHidden)
        onHidden();
}

void UpdateNotice::paint (juce::Graphics& g)
{
    const auto& c = skin::get().colours;
    g.fillAll (c.panel);
    g.setColour (c.panelBorder);
    g.fillRect (getLocalBounds().removeFromBottom (1));

    g.setFont (juce::Font (juce::FontOptions (13.5f)));
    g.setColour (c.text);
    g.drawText ("Gallium " + version + " is out. You have " + app::version() + ".",
                getLocalBounds().withTrimmedLeft (14).withRight (whatsNew.getX() - 10), juce::Justification::centredLeft, true);
}

void UpdateNotice::resized()
{
    auto area = getLocalBounds().withTrimmedRight (10).withTrimmedBottom (1).reduced (0, 6);
    notNow.setBounds (area.removeFromRight (76));
    area.removeFromRight (6);
    whatsNew.setBounds (area.removeFromRight (120));
}

} // namespace gallium::editor
