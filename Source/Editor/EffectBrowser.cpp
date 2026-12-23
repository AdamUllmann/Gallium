#include "EffectBrowser.h"
#include "Skin.h"
#include "../Graph/EffectLibrary.h"

namespace gallium::editor
{

namespace
{
    constexpr int rowHeight = 46;
    constexpr int headerHeight = 30;

    /** Every word typed has to appear in the effect's name, description or kind. */
    bool matches (const effects::Effect& fx, const juce::StringArray& words)
    {
        const auto haystack = (fx.name + " " + fx.description + " " + fx.category).toLowerCase();
        for (const auto& w : words)
            if (w.isNotEmpty() && ! haystack.contains (w))
                return false;
        return true;
    }
}

// -- The list: a heading for each kind, then its effects -----------------------------------

class EffectBrowser::List : public juce::Component
{
public:
    explicit List (EffectBrowser& b) : browser (b) { setFilter ({}); }

    /** Shows the effects matching `search` (all of them when it's empty), under their kinds' headings. */
    void setFilter (const juce::String& search)
    {
        const auto words = juce::StringArray::fromTokens (search.toLowerCase(), " ", "");
        const auto& all = effects::builtIn();

        rows.clear();
        for (auto& category : effects::categories())
        {
            bool headed = false;
            for (size_t i = 0; i < all.size(); ++i)
            {
                if (all[i].category != category || ! matches (all[i], words))
                    continue;
                if (! headed)
                    rows.push_back ({ -1, category });
                headed = true;
                rows.push_back ({ (int) i, {} });
            }
        }

        highlighted = search.trim().isNotEmpty() ? nextEffectRow (-1, true) : -1; // while searching, Return adds the first match
        setSize (getWidth(), juce::jmax (1, totalHeight()));
        repaint();
    }

    bool isEmpty() const noexcept { return rows.empty(); }

    /** The whole list's height, every effect shown: the card is sized for this, so it doesn't jump about while searching. */
    static int fullHeight()
    {
        return (int) effects::categories().size() * headerHeight + (int) effects::builtIn().size() * rowHeight;
    }

    int totalHeight() const
    {
        int h = 0;
        for (auto& r : rows)
            h += r.effect < 0 ? headerHeight : rowHeight;
        return h;
    }

    /** Up and Down: the next effect row (skipping headings), kept in view. */
    void step (bool down)
    {
        const int next = nextEffectRow (highlighted, down);
        if (next >= 0)
        {
            highlighted = next;
            repaint();
            const int top = topOf (next);
            if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            {
                auto pos = viewport->getViewPosition();
                if (top < pos.y)
                    pos.y = top - (next > 0 && rows[(size_t) next - 1].effect < 0 ? headerHeight : 0);
                else if (top + rowHeight > pos.y + viewport->getMaximumVisibleHeight())
                    pos.y = top + rowHeight - viewport->getMaximumVisibleHeight();
                viewport->setViewPosition (pos);
            }
        }
    }

    /** The highlighted effect, or -1. */
    int highlightedEffect() const
    {
        return juce::isPositiveAndBelow (highlighted, (int) rows.size()) ? rows[(size_t) highlighted].effect : -1;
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
            if (i == highlighted)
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

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int row = rowAt (e.y);
        setMouseCursor (row >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (row >= 0 && row != highlighted)
        {
            highlighted = row;
            repaint();
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int row = rowAt (e.y);
        if (row >= 0 && getLocalBounds().contains (e.getPosition()))
            browser.choose (rows[(size_t) row].effect);
    }

private:
    struct Row { int effect; juce::String category; };

    int topOf (int row) const
    {
        int top = 0;
        for (int i = 0; i < row; ++i)
            top += rows[(size_t) i].effect < 0 ? headerHeight : rowHeight;
        return top;
    }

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

    int nextEffectRow (int from, bool down) const
    {
        const int n = (int) rows.size();
        if (from < 0)
            from = down ? -1 : n;
        for (int i = from + (down ? 1 : -1); i >= 0 && i < n; i += down ? 1 : -1)
            if (rows[(size_t) i].effect >= 0)
                return i;
        return -1;
    }

    EffectBrowser& browser;
    std::vector<Row> rows;
    int highlighted = -1;
};

// -- The search box ----------------------------------------------------------------------

// Up and Down still move through the list while typing here, Return adds the
// highlighted effect, and Escape clears the search before it closes the browser.
class EffectBrowser::SearchField : public juce::TextEditor
{
public:
    explicit SearchField (EffectBrowser& b) : browser (b)
    {
        setTextToShowWhenEmpty ("Search effects", skin::get().colours.textDim);
        setFont (juce::Font (juce::FontOptions (13.5f)));
        setIndents (8, 5);
        onTextChange = [this] { browser.updateSearch(); };
        onReturnKey = [this] { browser.choose (browser.list->highlightedEffect()); };
        onEscapeKey = [this]
        {
            if (getText().isNotEmpty())
                clear(), browser.updateSearch();
            else
                browser.hide();
        };
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        {
            browser.list->step (key == juce::KeyPress::downKey);
            return true;
        }
        return juce::TextEditor::keyPressed (key);
    }

private:
    EffectBrowser& browser;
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

    emptyLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    emptyLabel.getProperties().set ("skinColour", "textDim");
    emptyLabel.setJustificationType (juce::Justification::centredTop);
    addChildComponent (emptyLabel);

    cancelButton.onClick = [this] { hide(); };
    addAndMakeVisible (cancelButton);

    searchField = std::make_unique<SearchField> (*this);
    addAndMakeVisible (*searchField);

    list = std::make_unique<List> (*this);
    viewport.setViewedComponent (list.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

EffectBrowser::~EffectBrowser() = default;

void EffectBrowser::show (const juce::String& whereText)
{
    whereLabel.setText (whereText, juce::dontSendNotification);
    searchField->clear();
    updateSearch();
    setVisible (true);
    toFront (true);
    searchField->grabKeyboardFocus(); // type straight away
}

void EffectBrowser::hide()
{
    setVisible (false);
}

void EffectBrowser::choose (int effectIndex)
{
    if (effectIndex < 0)
        return;

    hide();
    if (onChoose)
        onChoose (effectIndex);
}

void EffectBrowser::updateSearch()
{
    const auto text = searchField->getText().trim();
    list->setFilter (text);
    emptyLabel.setText ("No effects match \"" + text + "\".", juce::dontSendNotification);
    emptyLabel.setVisible (list->isEmpty());
    viewport.setViewPosition (0, 0);
}

juce::Rectangle<int> EffectBrowser::cardBounds() const
{
    const int width = juce::jmin (520, getWidth() - 48);
    const int height = juce::jmin (List::fullHeight() + 32 + 22 + 6 + 12 + 28 + 32, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
}

void EffectBrowser::resized()
{
    auto area = cardBounds().reduced (22, 16);
    auto titleRow = area.removeFromTop (32);
    searchField->setBounds (titleRow.removeFromRight (220).withSizeKeepingCentre (220, 28));
    titleLabel.setBounds (titleRow);
    whereLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    auto footer = area.removeFromBottom (28);
    cancelButton.setBounds (footer.removeFromRight (90));
    area.removeFromBottom (12);

    viewport.setBounds (area);
    list->setSize (area.getWidth() - viewport.getScrollBarThickness() - 2, juce::jmax (1, list->totalHeight()));
    emptyLabel.setBounds (area.reduced (8, 24));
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

    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        list->step (key == juce::KeyPress::downKey);
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        choose (list->highlightedEffect());
        return true;
    }

    // Typing anything else starts a search.
    if (const auto c = key.getTextCharacter(); c > ' ' && ! key.getModifiers().isCommandDown() && ! key.getModifiers().isCtrlDown())
    {
        searchField->grabKeyboardFocus();
        searchField->insertTextAtCaret (juce::String::charToString (c));
        return true;
    }

    return false;
}

} // namespace gallium::editor
