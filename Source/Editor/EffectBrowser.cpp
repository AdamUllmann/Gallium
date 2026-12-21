#include "EffectBrowser.h"
#include "Skin.h"
#include "../Graph/EffectLibrary.h"

namespace gallium::editor
{

namespace
{
    constexpr int rowHeight = 46;
    constexpr int headerHeight = 30;
}

// -- The list: a heading for each kind, then its effects -----------------------------------

class EffectBrowser::List : public juce::Component
{
public:
    explicit List (EffectBrowser& b) : browser (b)
    {
        const auto& all = effects::builtIn();
        for (auto& category : effects::categories())
        {
            rows.push_back ({ -1, category });
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i].category == category)
                    rows.push_back ({ (int) i, {} });
        }
    }

    int totalHeight() const
    {
        int h = 0;
        for (auto& r : rows)
            h += r.effect < 0 ? headerHeight : rowHeight;
        return h;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto& all = effects::builtIn();
        const float corner = juce::jmin (s.shape.controlCorner, 8.0f);

        int y = 0;
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const auto& r = rows[(size_t) i];
            if (r.effect < 0)
            {
                auto area = juce::Rectangle<int> (0, y, getWidth(), headerHeight).reduced (12, 0);
                g.setColour (s.colours.menuHeader);
                g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)).withExtraKerningFactor (0.08f));
                g.drawText (r.category.toUpperCase(), area.withTrimmedTop (10), juce::Justification::centredLeft);
                y += headerHeight;
                continue;
            }

            auto area = juce::Rectangle<int> (0, y, getWidth(), rowHeight).reduced (0, 2);
            if (i == hovered)
            {
                g.setColour (s.colours.menuHighlight);
                g.fillRoundedRectangle (area.toFloat(), corner);
            }

            const auto& fx = all[(size_t) r.effect];
            auto text = area.reduced (12, 4);
            g.setColour (s.colours.text);
            g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
            g.drawText (fx.name, text.removeFromTop (19), juce::Justification::centredLeft, true);
            g.setColour (s.colours.textDim);
            g.setFont (juce::Font (juce::FontOptions (12.5f)));
            g.drawText (fx.description, text, juce::Justification::centredLeft, true);
            y += rowHeight;
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { setHovered (rowAt (e.y)); }
    void mouseExit (const juce::MouseEvent&) override   { setHovered (-1); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int row = rowAt (e.y);
        if (row >= 0 && getLocalBounds().contains (e.getPosition()))
        {
            const int effect = rows[(size_t) row].effect;
            browser.hide();
            if (browser.onChoose)
                browser.onChoose (effect);
        }
    }

private:
    struct Row { int effect; juce::String category; };

    int rowAt (int y) const
    {
        int top = 0;
        for (int i = 0; i < (int) rows.size(); ++i)
        {
            const int h = rows[(size_t) i].effect < 0 ? headerHeight : rowHeight;
            if (y >= top && y < top + h)
                return rows[(size_t) i].effect < 0 ? -1 : i;
            top += h;
        }
        return -1;
    }

    void setHovered (int row)
    {
        if (row != hovered)
        {
            hovered = row;
            setMouseCursor (row >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    EffectBrowser& browser;
    std::vector<Row> rows;
    int hovered = -1;
};

// -- The card ------------------------------------------------------------------------------

EffectBrowser::EffectBrowser()
{
    setWantsKeyboardFocus (true);

    titleLabel.setText ("Add effect", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    addAndMakeVisible (titleLabel);

    whereLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    whereLabel.getProperties().set ("skinColour", "textDim");
    whereLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (whereLabel);

    cancelButton.onClick = [this] { hide(); };
    addAndMakeVisible (cancelButton);

    list = std::make_unique<List> (*this);
    viewport.setViewedComponent (list.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

EffectBrowser::~EffectBrowser() = default;

void EffectBrowser::show (const juce::String& whereText)
{
    whereLabel.setText (whereText, juce::dontSendNotification);
    viewport.setViewPosition (0, 0);
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
}

void EffectBrowser::hide()
{
    setVisible (false);
}

juce::Rectangle<int> EffectBrowser::cardBounds() const
{
    const int width = juce::jmin (520, getWidth() - 48);
    const int height = juce::jmin (list->totalHeight() + 32 + 22 + 14 + 14 + 28 + 32 + 8, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
}

void EffectBrowser::resized()
{
    auto area = cardBounds().reduced (22, 16);
    titleLabel.setBounds (area.removeFromTop (32));
    whereLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    auto footer = area.removeFromBottom (28);
    cancelButton.setBounds (footer.removeFromRight (90));
    area.removeFromBottom (12);

    viewport.setBounds (area);
    list->setSize (area.getWidth() - viewport.getScrollBarThickness() - 2, list->totalHeight());
}

void EffectBrowser::paint (juce::Graphics& g)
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

void EffectBrowser::mouseDown (const juce::MouseEvent& e)
{
    // A click on the dimmed area around the card closes it.
    if (! cardBounds().contains (e.getPosition()))
        hide();
}

bool EffectBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        hide();
        return true;
    }
    return false;
}

} // namespace gallium::editor
