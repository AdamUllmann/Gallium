#include "SettingsPanel.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    constexpr int labelWidth = 170;
    constexpr int rowGap = 8;
    constexpr int sectionHeight = 30;

    juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
    double fromPercent (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue() / 100.0; }
}

//==============================================================================
class SettingsPanel::Content : public juce::Component
{
public:
    explicit Content (SettingsPanel& ownerPanel) : owner (ownerPanel)
    {
        for (auto* l : { &skinLabel, &scrollLabel, &speedLabel, &smoothLabel, &curveLabel, &cableLabel, &thicknessLabel })
        {
            l->setFont (juce::Font (juce::FontOptions (13.5f)));
            addAndMakeVisible (*l);
        }

        // -- Appearance --------------------------------------------------------
        skinBox.onChange = [this]
        {
            const int index = skinBox.getSelectedId() - 1;
            if (! refreshing && juce::isPositiveAndBelow (index, skinIds.size()))
                owner.skins->select (skinIds[index]);
        };
        addAndMakeVisible (skinBox);

        duplicateButton.setTooltip ("Save the current skin as a new skin file you can edit");
        duplicateButton.onClick = [this] { if (owner.onNewSkin) owner.onNewSkin(); };
        editButton.setTooltip ("Open this skin's file in your text editor. Gallium updates whenever you save it");
        editButton.onClick = [this] { owner.skins->getActiveFile().startAsProcess(); };
        installButton.setTooltip ("Add a skin file someone sent you");
        installButton.onClick = [this] { if (owner.onInstallSkin) owner.onInstallSkin(); };
        folderButton.setTooltip ("Open the folder your skins are kept in");
        folderButton.onClick = [this] { owner.skins->getSkinsFolder().startAsProcess(); };
        for (auto* b : { &duplicateButton, &editButton, &installButton, &folderButton })
            addAndMakeVisible (*b);

        tooltipsToggle.onClick = [this] { set ([v = tooltipsToggle.getToggleState()] (auto& s) { s.showTooltips = v; }); };

        // -- Canvas ------------------------------------------------------------
        scrollBox.addItemList (settings::scrollActionNames(), 1);
        scrollBox.onChange = [this]
        {
            set ([v = scrollBox.getSelectedId() - 1] (auto& s) { s.scrollAction = (settings::ScrollAction) v; });
        };
        addAndMakeVisible (scrollBox);

        speedSlider.setRange (settings::minZoomSpeed, settings::maxZoomSpeed, 0.05);
        speedSlider.setSkewFactorFromMidPoint (1.0);
        speedSlider.onValueChange = [this] { set ([v = speedSlider.getValue()] (auto& s) { s.zoomSpeed = v; }); };
        speedSlider.setTooltip ("How far each scroll step zooms. 100% is the original speed");

        smoothSlider.setRange (0.0, 1.0, 0.01);
        smoothSlider.onValueChange = [this] { set ([v = smoothSlider.getValue()] (auto& s) { s.zoomSmoothness = v; }); };
        smoothSlider.setTooltip ("0% jumps straight to the new zoom; 100% glides there over 0.6 seconds");

        thicknessSlider.setRange (settings::minCableThickness, settings::maxCableThickness, 0.05);
        thicknessSlider.setSkewFactorFromMidPoint (1.0);
        thicknessSlider.onValueChange = [this] { set ([v = thicknessSlider.getValue()] (auto& s) { s.cableThickness = v; }); };
        thicknessSlider.setTooltip ("How thick cables are drawn. 100% is the skin's own width");

        for (auto* slider : { &speedSlider, &smoothSlider, &thicknessSlider })
        {
            slider->setSliderStyle (juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 20);
            slider->textFromValueFunction = [] (double v) { return percent (v); };
            slider->valueFromTextFunction = [] (const juce::String& t) { return fromPercent (t); };
            addAndMakeVisible (*slider);
        }

        curveBox.addItemList (settings::zoomCurveNames(), 1);
        curveBox.setTooltip ("How the zoom moves toward where you've scrolled (when smoothness is above 0%)");
        curveBox.onChange = [this]
        {
            set ([v = curveBox.getSelectedId() - 1] (auto& s) { s.zoomCurve = (settings::ZoomCurve) v; });
        };
        addAndMakeVisible (curveBox);

        cableBox.addItemList (settings::cableActivityNames(), 1);
        cableBox.setTooltip ("What a cable does while a signal is flowing through it");
        cableBox.onChange = [this]
        {
            set ([v = cableBox.getSelectedId() - 1] (auto& s) { s.cableActivity = (settings::CableActivity) v; });
        };
        addAndMakeVisible (cableBox);

        invertToggle.onClick = [this] { set ([v = invertToggle.getToggleState()] (auto& s) { s.invertZoom = v; }); };
        snapToggle.onClick = [this] { set ([v = snapToggle.getToggleState()] (auto& s) { s.snapToGrid = v; }); };

        // -- Editing -----------------------------------------------------------
        confirmToggle.onClick = [this] { set ([v = confirmToggle.getToggleState()] (auto& s) { s.confirmDeletes = v; }); };
        explorerToggle.onClick = [this] { set ([v = explorerToggle.getToggleState()] (auto& s) { s.showExplorer = v; }); };

        for (auto* t : { &tooltipsToggle, &invertToggle, &snapToggle, &confirmToggle, &explorerToggle })
            addAndMakeVisible (*t);
    }

    void refresh()
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto& s = owner.settings->get();

        skinBox.clear (juce::dontSendNotification);
        skinIds.clear();
        // Built-in skins, with all but the main ones in a "More skins" sub-menu, then the user's.
        const auto entries = owner.skins->getSkins();
        juce::PopupMenu more;
        skinBox.addSectionHeading ("Built-in skins");
        for (const auto& e : entries)
        {
            if (! e.builtIn)
                continue;
            skinIds.add (e.id);
            if (e.more)
                more.addItem (skinIds.size(), e.name);
            else
                skinBox.addItem (e.name, skinIds.size());
        }
        if (more.getNumItems() > 0)
            skinBox.getRootMenu()->addSubMenu ("More skins", more);

        bool userHeadingAdded = false;
        for (const auto& e : entries)
        {
            if (e.builtIn)
                continue;
            if (! userHeadingAdded)
            {
                skinBox.addSectionHeading ("Your skins");
                userHeadingAdded = true;
            }
            skinIds.add (e.id);
            skinBox.addItem (e.name, skinIds.size());
        }
        skinBox.setSelectedId (skinIds.indexOf (owner.skins->getActiveId()) + 1, juce::dontSendNotification);
        editButton.setEnabled (! owner.skins->isActiveBuiltIn());

        tooltipsToggle.setToggleState (s.showTooltips, juce::dontSendNotification);
        scrollBox.setSelectedId ((int) s.scrollAction + 1, juce::dontSendNotification);
        speedSlider.setValue (s.zoomSpeed, juce::dontSendNotification);
        smoothSlider.setValue (s.zoomSmoothness, juce::dontSendNotification);
        curveBox.setSelectedId ((int) s.zoomCurve + 1, juce::dontSendNotification);
        curveBox.setEnabled (s.zoomSmoothness > 0.0);
        cableBox.setSelectedId ((int) s.cableActivity + 1, juce::dontSendNotification);
        thicknessSlider.setValue (s.cableThickness, juce::dontSendNotification);
        invertToggle.setToggleState (s.invertZoom, juce::dontSendNotification);
        snapToggle.setToggleState (s.snapToGrid, juce::dontSendNotification);
        confirmToggle.setToggleState (s.confirmDeletes, juce::dontSendNotification);
        explorerToggle.setToggleState (s.showExplorer, juce::dontSendNotification);
    }

    int layout (bool apply)
    {
        int y = 0;
        sections.clear();

        auto section = [&] (const juce::String& name)
        {
            sections.push_back ({ name, y });
            y += sectionHeight;
        };
        auto row = [&] (int height)
        {
            juce::Rectangle<int> r (0, y, getWidth(), height);
            y += height + rowGap;
            return r;
        };
        auto labelled = [&] (juce::Label& label, juce::Component& control, int controlWidth, int height = 24)
        {
            auto r = row (height);
            if (apply)
            {
                label.setBounds (r.removeFromLeft (labelWidth));
                control.setBounds (controlWidth > 0 ? r.removeFromLeft (juce::jmin (controlWidth, r.getWidth())) : r);
            }
        };
        auto toggle = [&] (juce::ToggleButton& t)
        {
            const auto r = row (22);
            if (apply)
                t.setBounds (r);
        };

        section ("Appearance");
        labelled (skinLabel, skinBox, 220);
        {
            auto r = row (24);
            if (apply)
            {
                r.removeFromLeft (labelWidth);
                const int w = (r.getWidth() - 3 * 6) / 4;
                for (auto* b : { &duplicateButton, &editButton, &installButton, &folderButton })
                {
                    b->setBounds (r.removeFromLeft (w));
                    r.removeFromLeft (6);
                }
            }
        }
        toggle (tooltipsToggle);

        y += 6;
        section ("Canvas");
        labelled (scrollLabel, scrollBox, 260);
        labelled (speedLabel, speedSlider, 0);
        labelled (smoothLabel, smoothSlider, 0);
        labelled (curveLabel, curveBox, 220);
        labelled (cableLabel, cableBox, 260);
        labelled (thicknessLabel, thicknessSlider, 0);
        toggle (invertToggle);
        toggle (snapToggle);

        y += 6;
        section ("Editing");
        toggle (confirmToggle);
        toggle (explorerToggle);

        return y;
    }

    int getIdealHeight() { return layout (false); }
    void resized() override { layout (true); }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)).withExtraKerningFactor (0.08f));

        for (const auto& sec : sections)
        {
            const auto r = juce::Rectangle<int> (0, sec.y + 6, getWidth(), sectionHeight - 12);
            g.setColour (s.colours.textDim);
            g.drawText (sec.name.toUpperCase(), r, juce::Justification::centredLeft);
            g.setColour (s.colours.menuBorder);
            g.fillRect (juce::Rectangle<int> (0, r.getBottom() + 2, getWidth(), 1));
        }
    }

private:
    void set (const std::function<void (settings::Settings&)>& edit)
    {
        if (! refreshing)
            owner.settings->update (edit);
    }

    SettingsPanel& owner;
    bool refreshing = false;

    juce::Label skinLabel { {}, "Skin" }, scrollLabel { {}, "Scroll wheel" }, speedLabel { {}, "Zoom speed" },
                smoothLabel { {}, "Zoom smoothness" }, curveLabel { {}, "Zoom curve" },
                cableLabel { {}, "Cables with a signal" }, thicknessLabel { {}, "Cable thickness" };
    juce::ComboBox skinBox, scrollBox, curveBox, cableBox;
    juce::StringArray skinIds; // skinBox item id - 1 -> skin id
    juce::TextButton duplicateButton { "Duplicate..." }, editButton { "Edit file" },
                     installButton { "Install..." }, folderButton { "Open folder" };
    juce::Slider speedSlider, smoothSlider, thicknessSlider;
    juce::ToggleButton tooltipsToggle { "Show tooltips" },
                       invertToggle { "Invert zoom direction" },
                       snapToggle { "Snap nodes to the grid when dragging" },
                       confirmToggle { "Ask before deleting nodes and macros" },
                       explorerToggle { "Show the graph explorer when Gallium opens" };

    struct Section { juce::String name; int y; };
    std::vector<Section> sections;
};

//==============================================================================
SettingsPanel::SettingsPanel()
{
    setWantsKeyboardFocus (true);

    titleLabel.setText ("Settings", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    addAndMakeVisible (titleLabel);

    fileLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    fileLabel.getProperties().set ("skinColour", "textDim");
    fileLabel.setText ("Saved for every project, in " + settings->getFile().getFullPathName(), juce::dontSendNotification);
    fileLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (fileLabel);

    resetButton.setTooltip ("Put every setting except the skin back to its default");
    resetButton.onClick = [this] { settings->resetToDefaults(); };
    addAndMakeVisible (resetButton);

    doneButton.getProperties().set ("skinRole", "primary");
    doneButton.onClick = [this] { hide(); };
    addAndMakeVisible (doneButton);

    content = std::make_unique<Content> (*this);
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    settings->addChangeListener (this);
    skins->addChangeListener (this);
}

SettingsPanel::~SettingsPanel()
{
    skins->removeChangeListener (this);
    settings->removeChangeListener (this);
}

void SettingsPanel::show()
{
    refresh();
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
}

void SettingsPanel::hide()
{
    setVisible (false);
}

void SettingsPanel::refresh()
{
    content->refresh();
}

void SettingsPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (isVisible())
        refresh();
}

juce::Rectangle<int> SettingsPanel::cardBounds() const
{
    const int width = juce::jmin (580, getWidth() - 48);
    const int wanted = content->getIdealHeight() + 48 + 64; // content + title + footer
    const int height = juce::jmin (wanted, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
}

void SettingsPanel::resized()
{
    auto area = cardBounds().reduced (22, 16);

    titleLabel.setBounds (area.removeFromTop (32));
    area.removeFromTop (4);

    auto footer = area.removeFromBottom (28);
    doneButton.setBounds (footer.removeFromRight (90));
    footer.removeFromRight (8);
    resetButton.setBounds (footer.removeFromRight (140));
    footer.removeFromRight (12);
    fileLabel.setBounds (footer);
    area.removeFromBottom (16);

    viewport.setBounds (area);
    content->setSize (area.getWidth() - viewport.getScrollBarThickness() - 4, content->getIdealHeight());
}

void SettingsPanel::paint (juce::Graphics& g)
{
    const auto& s = skin::get();
    g.fillAll (s.colours.overlay);

    const auto card = cardBounds().toFloat();
    const float corner = juce::jmax (s.shape.controlCorner, s.shape.nodeCorner);
    skin::drawShadow (g, card, corner, 28.0f, 1.5f);
    g.setColour (s.colours.dialog);
    g.fillRoundedRectangle (card, corner);
    g.setColour (s.colours.menuBorder);
    g.drawRoundedRectangle (card.reduced (0.5f), corner, 1.0f);
}

bool SettingsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        hide();
        return true;
    }
    return false;
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    // A click on the dimmed area around the card closes it.
    if (! cardBounds().contains (e.getPosition()))
        hide();
}

} // namespace gallium::editor
