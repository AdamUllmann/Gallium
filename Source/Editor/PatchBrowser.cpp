#include "PatchBrowser.h"
#include "Skin.h"

namespace gallium::editor
{

namespace
{
    constexpr int rowHeight = 50;
    constexpr int sectionHeight = 30;
    constexpr int sidebarWidth = 150;

   #if JUCE_MAC
    const juce::String undoKey = "Cmd+Z";
   #else
    const juce::String undoKey = "Ctrl+Z";
   #endif
}

// -- The list of patches --------------------------------------------------------------

class PatchBrowser::List : public juce::Component
{
public:
    explicit List (PatchBrowser& b) : browser (b) {}

    void update()
    {
        setSize (getWidth(), juce::jmax (1, (int) browser.visible().size() * rowHeight));
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& s = skin::get();
        const auto& patches = browser.visible();
        const float corner = juce::jmin (s.shape.controlCorner, 8.0f);

        for (int i = 0; i < (int) patches.size(); ++i)
        {
            const auto& p = patches[(size_t) i];
            auto row = juce::Rectangle<int> (0, i * rowHeight, getWidth(), rowHeight).reduced (0, 2);
            const bool loaded = p.key() == browser.loadedKey;

            if (loaded || i == hovered)
            {
                g.setColour (loaded ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
                g.fillRoundedRectangle (row.toFloat(), corner);
            }

            auto text = row.reduced (12, 6);
            g.setColour (s.colours.text);
            g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
            auto nameRow = text.removeFromTop (20);
            if (loaded)
            {
                g.setColour (s.colours.accent);
                g.setFont (juce::Font (juce::FontOptions (11.5f)));
                g.drawText ("Loaded", nameRow.removeFromRight (60), juce::Justification::centredRight);
                g.setColour (s.colours.text);
                g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
            }
            if (browser.isSearching() && ! loaded)
            {
                // Which list a result is from.
                g.setColour (s.colours.textDim);
                g.setFont (juce::Font (juce::FontOptions (11.5f)));
                g.drawText (p.category, nameRow.removeFromRight (100), juce::Justification::centredRight);
                g.setColour (s.colours.text);
                g.setFont (juce::Font (juce::FontOptions (14.5f, juce::Font::bold)));
            }
            g.drawText (p.name, nameRow, juce::Justification::centredLeft, true);

            g.setColour (s.colours.textDim);
            g.setFont (juce::Font (juce::FontOptions (12.5f)));
            g.drawText (p.description, text, juce::Justification::centredLeft, true);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override  { setHovered (rowAt (e.y)); }
    void mouseExit (const juce::MouseEvent&) override    { setHovered (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (const int row = rowAt (e.y); row >= 0)
            browser.load (row);
    }

private:
    int rowAt (int y) const
    {
        const int row = y / rowHeight;
        return row >= 0 && row < (int) browser.visible().size() ? row : -1;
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

    PatchBrowser& browser;
    int hovered = -1;
};

// -- The search box ----------------------------------------------------------------

// Up and Down still step through the list while typing here, and Escape
// clears the search before it closes the browser.
class PatchBrowser::SearchField : public juce::TextEditor
{
public:
    explicit SearchField (PatchBrowser& b) : browser (b)
    {
        setTextToShowWhenEmpty ("Search patches", skin::get().colours.textDim);
        setFont (juce::Font (juce::FontOptions (13.5f)));
        setIndents (8, 5);
        onTextChange = [this] { browser.updateSearch(); };
        onReturnKey = [this] { if (! browser.visible().empty()) browser.load (0); };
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
            browser.stepThroughList (key == juce::KeyPress::downKey);
            return true;
        }
        return juce::TextEditor::keyPressed (key);
    }

private:
    PatchBrowser& browser;
};

// -- The browser ------------------------------------------------------------------

PatchBrowser::PatchBrowser()
{
    setWantsKeyboardFocus (true);

    titleLabel.setText ("Patches", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    addAndMakeVisible (titleLabel);

    hintLabel.setText ("Click a patch to load it, or use the arrow keys. Type to search. " + undoKey + " brings back what you had.",
                       juce::dontSendNotification);
    hintLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    hintLabel.getProperties().set ("skinColour", "textDim");
    hintLabel.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (hintLabel);

    emptyLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    emptyLabel.getProperties().set ("skinColour", "textDim");
    emptyLabel.setJustificationType (juce::Justification::centredTop);
    addChildComponent (emptyLabel);

    openFolderButton.setTooltip ("Show your patches folder, " + gallium::patches::userFolder().getFullPathName());
    openFolderButton.onClick = [] { gallium::patches::userFolder().startAsProcess(); };
    addChildComponent (openFolderButton);

    doneButton.getProperties().set ("skinRole", "primary");
    doneButton.onClick = [this] { hide(); };
    addAndMakeVisible (doneButton);

    searchField = std::make_unique<SearchField> (*this);
    addAndMakeVisible (*searchField);

    list = std::make_unique<List> (*this);
    viewport.setViewedComponent (list.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    sectionPatches[0].clear();
    for (auto& p : gallium::patches::demos())
        sectionPatches[p.category == "Effects" ? 1 : p.category == "Tutorials" ? 2 : 0].push_back (p);
}

PatchBrowser::~PatchBrowser() = default;

void PatchBrowser::show()
{
    refreshPatches();
    setVisible (true);
    toFront (true);
    grabKeyboardFocus();
}

void PatchBrowser::hide()
{
    setVisible (false);
}

void PatchBrowser::setLoadedKey (const juce::String& key)
{
    loadedKey = key;
    list->repaint();
}

void PatchBrowser::refreshPatches()
{
    // Your patches can change between visits (a new save, a file dropped in).
    sectionPatches[yoursSection] = gallium::patches::userPatches();
    selectSection (section);
}

const std::vector<gallium::patches::Patch>& PatchBrowser::visible() const
{
    return isSearching() ? searchResults : sectionPatches[section];
}

bool PatchBrowser::isSearching() const
{
    return searchField != nullptr && searchField->getText().trim().isNotEmpty();
}

void PatchBrowser::updateSearch()
{
    // Every word typed has to appear in the patch's name, description or list.
    const auto words = juce::StringArray::fromTokens (searchField->getText().toLowerCase(), " ", "");
    searchResults.clear();

    for (const auto& patches : sectionPatches)
        for (const auto& p : patches)
        {
            const auto haystack = (p.name + " " + p.description + " " + p.category).toLowerCase();
            bool matches = true;
            for (const auto& w : words)
                if (w.isNotEmpty() && ! haystack.contains (w))
                    matches = false;
            if (matches)
                searchResults.push_back (p);
        }

    emptyLabel.setVisible (visible().empty());
    if (isSearching())
        emptyLabel.setText ("No patches match \"" + searchField->getText().trim() + "\".", juce::dontSendNotification);
    else
        selectSection (section); // puts back the list's own empty text

    list->update();
    viewport.setViewPosition (0, 0);
    repaint();
}

void PatchBrowser::selectSection (int index)
{
    section = juce::jlimit (0, numSections - 1, index);

    // Picking a list ends a search.
    if (isSearching())
    {
        searchField->clear();
        searchResults.clear();
    }

    const bool yours = section == yoursSection;
    openFolderButton.setVisible (yours);
    emptyLabel.setVisible (visible().empty());
    emptyLabel.setText (yours ? "No patches here yet. Save a project into\n" + gallium::patches::userFolder().getFullPathName()
                                    + "\n(where Save starts) and it appears here."
                              : "No patches.",
                        juce::dontSendNotification);

    list->update();
    viewport.setViewPosition (0, 0);
    repaint();
}

void PatchBrowser::load (int row)
{
    const auto& patches = visible();
    if (row < 0 || row >= (int) patches.size())
        return;

    const auto patch = patches[(size_t) row]; // a copy: loading may refresh the lists
    setLoadedKey (patch.key());

    // Keep the row in view (the arrow keys can step off the bottom).
    const int top = row * rowHeight, bottom = top + rowHeight;
    auto pos = viewport.getViewPosition();
    if (top < pos.y) pos.y = top;
    else if (bottom > pos.y + viewport.getMaximumVisibleHeight()) pos.y = bottom - viewport.getMaximumVisibleHeight();
    viewport.setViewPosition (pos);

    if (onLoad)
        onLoad (patch);
}

juce::Rectangle<int> PatchBrowser::cardBounds() const
{
    const int width = juce::jmin (680, getWidth() - 48);
    const int height = juce::jmin (520, getHeight() - 48);
    return getLocalBounds().withSizeKeepingCentre (width, height);
}

juce::Rectangle<int> PatchBrowser::sectionBounds (int index) const
{
    auto area = cardBounds().reduced (22, 16);
    area.removeFromTop (32 + 22 + 14); // title, hint, gap
    return { area.getX(), area.getY() + index * (sectionHeight + 4), sidebarWidth, sectionHeight };
}

void PatchBrowser::resized()
{
    auto area = cardBounds().reduced (22, 16);

    auto titleRow = area.removeFromTop (32);
    searchField->setBounds (titleRow.removeFromRight (220).withSizeKeepingCentre (220, 28));
    titleLabel.setBounds (titleRow);
    hintLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (14);

    auto footer = area.removeFromBottom (28);
    doneButton.setBounds (footer.removeFromRight (90));
    openFolderButton.setBounds (footer.removeFromLeft (120));
    area.removeFromBottom (14);

    area.removeFromLeft (sidebarWidth + 16);
    viewport.setBounds (area);
    list->setSize (area.getWidth() - viewport.getScrollBarThickness() - 2, list->getHeight());
    list->update();
    emptyLabel.setBounds (area.reduced (8, 24));
}

void PatchBrowser::paint (juce::Graphics& g)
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

    // The three lists, down the left, each with how many patches it has.
    const float rowCorner = juce::jmin (s.shape.controlCorner, 8.0f);
    for (int i = 0; i < numSections; ++i)
    {
        const auto r = sectionBounds (i);
        const bool chosen = i == section && ! isSearching();
        if (chosen || i == hoveredSection)
        {
            g.setColour (chosen ? s.colours.highlight : s.colours.menuHighlight.withMultipliedAlpha (0.6f));
            g.fillRoundedRectangle (r.toFloat(), rowCorner);
        }

        auto text = r.reduced (10, 0);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.setColour (s.colours.textDim);
        g.drawText (juce::String ((int) sectionPatches[i].size()), text.removeFromRight (28), juce::Justification::centredRight);
        g.setFont (juce::Font (juce::FontOptions (13.5f, chosen ? juce::Font::bold : juce::Font::plain)));
        g.setColour (chosen ? s.colours.text : s.colours.textSecondary);
        g.drawText (sectionNames[i], text, juce::Justification::centredLeft);
    }

    // What comes with Gallium, then your own patches set apart below.
    const auto divider = sectionBounds (yoursSection).getY() - 2;
    g.setColour (s.colours.menuBorder.withMultipliedAlpha (0.7f));
    g.drawHorizontalLine (divider, (float) sectionBounds (0).getX() + 6.0f, (float) sectionBounds (0).getRight() - 6.0f);
}

void PatchBrowser::mouseMove (const juce::MouseEvent& e)
{
    int over = -1;
    for (int i = 0; i < numSections; ++i)
        if (sectionBounds (i).contains (e.getPosition()))
            over = i;

    if (over != hoveredSection)
    {
        hoveredSection = over;
        setMouseCursor (over >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void PatchBrowser::mouseExit (const juce::MouseEvent&)
{
    hoveredSection = -1;
    repaint();
}

void PatchBrowser::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < numSections; ++i)
        if (sectionBounds (i).contains (e.getPosition()))
        {
            selectSection (i);
            return;
        }

    // A click on the dimmed area around the card closes it.
    if (! cardBounds().contains (e.getPosition()))
        hide();
}

bool PatchBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        hide();
        return true;
    }

    // Up and down step through the list, loading each patch.
    if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
    {
        stepThroughList (key == juce::KeyPress::downKey);
        return true;
    }

    // Left and right switch lists.
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        selectSection (section + (key == juce::KeyPress::rightKey ? 1 : -1));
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

void PatchBrowser::stepThroughList (bool down)
{
    const auto& patches = visible();
    if (patches.empty())
        return;

    int current = -1;
    for (int i = 0; i < (int) patches.size(); ++i)
        if (patches[(size_t) i].key() == loadedKey)
            current = i;

    const int next = current < 0 ? 0 : juce::jlimit (0, (int) patches.size() - 1, current + (down ? 1 : -1));
    if (next != current)
        load (next);
}

} // namespace gallium::editor
